// allocsurv.c — LD_PRELOAD tool for bdwgc programs (AMM step 0).
//
// Measures, per HTTP request, which GC allocations are dead once the
// request is over, broken down by allocation site (3-frame call chain).
//
// Two modes (ALLOCSURV_MODE):
//   survive (default)  request-boundary survival tracking (see below)
//   time               no tracking: count allocations and time every GC
//                      cycle (GC_set_on_collection_event), for the cost side
//
// Survive mode, how a request is delimited (server with ONE worker, client
// sending requests strictly one at a time on one keep-alive connection):
//   - recv()/send() are interposed. A socket whose local port is
//     ALLOCSURV_PORT is an HTTP connection; any other socket (libpq) is ignored.
//   - The first recv() returning data on an HTTP socket after a send() (or the
//     very first one) starts request k+1. Before it starts, request k is closed:
//     the boundary.
//   - Allocations between the first send() of request k and that boundary are
//     tagged phase "post" (after the response started: keep-alive loop, prep of
//     the next read); the others phase "handler".
// At each boundary (we run on the connection fiber, inside recv, so request k's
// handler frames are gone):
//   GC #1  GC_gcollect()                         -> dead_raw
//   wipe   the unused part of the fiber stack (the fiber stack is a 64 KiB
//          GC_MALLOC block scanned in full, so popped frames of request k still
//          hold pointers to its objects; this is conservative noise, not liveness)
//   GC #2  GC_gcollect()                         -> + dead_wiped
//   GC #3  GC_gcollect()                         -> + dead_gc3 (stability check)
// Objects of request k still alive after GC #3 are "survivors". They are
// re-checked at every later boundary (the same collections) to see when they
// die: at the next boundary (k+1), within AGE boundaries, or never (still alive
// after AGE boundaries: long-lived = caches, pools, connection state, leaks).
//
// Liveness is observed with GC_general_register_disappearing_link on a slot in
// mmap'd memory (not a GC root, not scanned): the GC clears the slot when the
// object becomes unreachable. The side table never holds a raw object pointer
// (pointers are kept complemented, for the holder analysis below).
//
// Holder analysis (every ALLOCSURV_ANALYZE-th measured request): see the comment
// above struct SV. It tells whether a survivor is kept by connection/pool state,
// by stale words on the fiber stack, or only by other survivors.
//
// Build: gcc -O2 -g -shared -fPIC -o allocsurv.so allocsurv.c -ldl -lgc
// Env:   ALLOCSURV_PORT (server port, required), ALLOCSURV_OUT (output file),
//        ALLOCSURV_SKIP (warm-up requests, 200), ALLOCSURV_MEASURE (2000),
//        ALLOCSURV_AGE (16), ALLOCSURV_MODE (survive|time), ALLOCSURV_ANALYZE (10),
//        ALLOCSURV_DEBUG (print the unwound frames once)
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <signal.h>
#include <x86intrin.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/resource.h>
#include <netinet/in.h>
#define GC_THREADS
#include <gc.h>
#include <gc/gc_mark.h>
#include <link.h>
#include <unwind.h>

#define FRAMES 3
#define SITES 8192
#define MAXREC (8u << 20)

typedef struct {
    void* fr[FRAMES]; int phase;
    unsigned long n, bytes;                      // allocations in measured requests
    unsigned long d_raw, d_wiped, d_gc3;          // dead at the request's own boundary
    unsigned long d_next, d_age, d_never;         // survivors: die at k+1, by k+AGE, never
    unsigned long b_raw, b_wiped, b_gc3, b_next, b_age, b_never;
    unsigned long true_esc;                       // holder analysis: survivors reachable from heap/static holders
    unsigned long held;                           // holder analysis: survivors this site's objects hold
} Site;

typedef struct {
    void* link;          // set to 1, cleared to 0 by the GC when the object dies
    uintptr_t hp;        // ~pointer (hidden from the conservative scan), for the holder analysis
    uint32_t site, size;
    uint32_t req;
} Rec;

// Holder analysis (every ALLOCSURV_ANALYZE-th measured request): for each object
// of request k still alive after GC #3, find what references it:
//   heap     a reachable object that is not one of request k's survivors
//            (connection state, caches, pools...): its allocation site is reported
//   stack    the live frames of the connection fiber (loop variables of the conn loop)
//   static   a writable data segment of a loaded module (globals)
//   internal only other survivors of request k (follows their fate)
//   none     no reference found in heap/stack/data (registers, main stack, GC roots)
// Allocation sites of all objects (warm-up included) are kept in amap (pointer -> site).
#define AMAP (1u << 22)
typedef struct { uintptr_t hk; int32_t site; } AEnt;
static AEnt* amap;
typedef struct { uintptr_t lo, hi; uint32_t rec; uint8_t flags; int32_t holder; } SV;
#define F_HEAP 1
#define F_STACK 2
#define F_STATIC 4
#define F_INTERNAL 8
static SV* sv; static uint32_t nsv; static uintptr_t sv_min, sv_max;
typedef struct { int32_t surv_site, cat, holder; unsigned long n, bytes; } Edge;
#define EDGES 8192
static Edge* edges;
static long analyze_every = 10; static unsigned long analyzed_reqs;
static uint32_t *ie_src, *ie_tgt; static uint32_t nie;          // survivor -> survivor references
static uint8_t* reach;                                           // 1 heap/static-rooted, 2 stack-rooted
static unsigned long cl_heap_n, cl_heap_b, cl_stack_n, cl_stack_b, cl_none_n, cl_none_b;
static char* cur_stack_base;

static uintptr_t amap_h(uintptr_t p) { p ^= p >> 21; p *= 0x9E3779B97F4A7C15ull; return (p >> 20) & (AMAP - 1); }
static void amap_put(void* p, int site) {
    uintptr_t k = ~(uintptr_t) p, h = amap_h((uintptr_t) p);
    for (int i = 0; i < 32; i++) {
        AEnt* e = &amap[(h + i) & (AMAP - 1)];
        if (e->hk == k || e->hk == 0) { e->hk = k; e->site = site; return; }
    }
    amap[h].hk = k; amap[h].site = site;   // table crowded with dead addresses: evict
}
static int amap_get(const void* p) {
    uintptr_t k = ~(uintptr_t) p, h = amap_h((uintptr_t) p);
    for (int i = 0; i < 32; i++) {
        AEnt* e = &amap[(h + i) & (AMAP - 1)];
        if (e->hk == k) return e->site;
        if (e->hk == 0) return -1;
    }
    return -1;
}

static Site* sites; static int nsites;
static Rec* recs; static uint32_t nrec;
static uint32_t* surv; static uint32_t nsurv;   // indices of surviving recs
static uint32_t req_first_rec;                  // first rec of the current request

static void* (*r_malloc)(size_t), *(*r_atomic)(size_t), *(*r_uncoll)(size_t);
static void* (*r_realloc)(void*, size_t);
static ssize_t (*r_recv)(int, void*, size_t, int);
static ssize_t (*r_send)(int, const void*, size_t, int);

static int mode_time, port, inited;
static long skip = 200, measure = 2000, age = 16;
static long req = -1;          // current request index (-1: none yet)
static int phase;              // 0 handler, 1 post (after first send)
static int in_hook;
static const char* outpath;
static unsigned long tot_allocs, tot_bytes;     // all allocations, whole run
static unsigned long m_allocs, m_bytes;         // allocations of measured requests
static unsigned long wipe_ok, wipe_miss, wiped_bytes;
static double gc_boundary_ms;
static int dumped;
static volatile sig_atomic_t snap_req; static int snap_no;   // time mode: SIGUSR1 -> snapshot to OUT.<n>
static void on_usr1(int s) { (void) s; snap_req = 1; }

// time mode
static struct timespec gc_t0; static double gc_ms_total; static unsigned long gc_cycles;
static double wall0;
// time mode: TSC cycles spent inside GC_malloc/GC_malloc_atomic (allocation fast path,
// lazy sweeping, and the collections triggered from inside the allocator)
static unsigned long long alloc_tsc; static double tsc0, tsc_ms0;

static double now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void* mapz(size_t n) {
    void* p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("allocsurv mmap"); _exit(97); }
    return p;
}

static int is_http(int fd) {
    struct sockaddr_storage ss; socklen_t l = sizeof ss;
    if (getsockname(fd, (struct sockaddr*) &ss, &l) != 0) return 0;
    int p = 0;
    if (ss.ss_family == AF_INET) p = ntohs(((struct sockaddr_in*) &ss)->sin_port);
    else if (ss.ss_family == AF_INET6) p = ntohs(((struct sockaddr_in6*) &ss)->sin6_port);
    else return 0;
    return p == port;
}

static int site_of(void** fr, int ph) {
    uintptr_t h = ph;
    for (int i = 0; i < FRAMES; i++) h = h * 1000003u ^ (uintptr_t) fr[i];
    h ^= h >> 17;
    for (int i = 0; i < SITES; i++) {
        Site* s = &sites[(h + i) & (SITES - 1)];
        if (!s->fr[0] && !s->fr[1]) { memcpy(s->fr, fr, sizeof s->fr); s->phase = ph; nsites++; return (int) ((h + i) & (SITES - 1)); }
        if (s->phase == ph && !memcmp(s->fr, fr, sizeof s->fr)) return (int) ((h + i) & (SITES - 1));
    }
    return 0;
}

static int measuring(void) { return req >= skip && req < skip + measure; }

static void track(void* p, size_t n) {
    tot_allocs++; tot_bytes += n;
    if (mode_time || !p || in_hook) return;
    void* bt[FRAMES + 2]; int k = backtrace(bt, FRAMES + 2);
    void* fr[FRAMES] = {0};
    for (int i = 0; i < FRAMES && i + 2 < k; i++) fr[i] = bt[i + 2]; // [0]=track [1]=GC_malloc hook
    int si = site_of(fr, phase);
    amap_put(p, si);
    if (!measuring() || nrec >= MAXREC) return;
    Site* s = &sites[si]; s->n++; s->bytes += n;
    m_allocs++; m_bytes += n;
    Rec* r = &recs[nrec];
    r->link = (void*) 1; r->hp = ~(uintptr_t) p; r->site = (uint32_t) si; r->size = (uint32_t) n; r->req = (uint32_t) req;
    if (GC_general_register_disappearing_link(&r->link, p) != GC_SUCCESS) { r->link = (void*) 1; }
    nrec++;
}

static void dump(void);

// The fiber stack is a GC_MALLOC block: wipe its unused part (below our frame).
// Plain volatile stores, no calls, so nothing of ours lives below the cutoff.
__attribute__((noinline)) static void wipe_stack(void) {
    volatile char here = 0;
    char* sp = (char*) &here;
    char* base = (char*) GC_base(sp);
    if (!base) { wipe_miss++; return; }
    char* end = sp - 512;
    end = (char*) ((uintptr_t) end & ~(uintptr_t) 7);
    for (volatile uintptr_t* w = (volatile uintptr_t*) base; (char*) w < end; w++) *w = 0;
    wipe_ok++; wiped_bytes += (unsigned long) (end - base);
}

static void count_req(uint32_t from, uint32_t to, int stage) {
    for (uint32_t i = from; i < to; i++) {
        Rec* r = &recs[i];
        if (r->link == (void*) 1 || r->size == UINT32_MAX) continue;  // alive or already counted
        if (r->link != NULL) continue;
        Site* s = &sites[r->site];
        if (stage == 0) { s->d_raw++; s->b_raw += r->size; }
        else if (stage == 1) { s->d_wiped++; s->b_wiped += r->size; }
        else { s->d_gc3++; s->b_gc3 += r->size; }
        r->size = UINT32_MAX;  // mark counted (size no longer needed)
    }
}

// Stack hits are attributed to the frame that contains them, from the unwinder's
// CFA of each frame.
#define NFR 48
static uintptr_t fr_ip[NFR], fr_cfa[NFR]; static int nfr;
typedef struct { void* ip; unsigned long n; } KHit;
#define KHITS 256
static KHit khits[KHITS];
static _Unwind_Reason_Code unw_cb(struct _Unwind_Context* ctx, void* cd) {
    (void) cd;
    if (nfr >= NFR) return _URC_END_OF_STACK;
    fr_ip[nfr] = _Unwind_GetIP(ctx); fr_cfa[nfr] = _Unwind_GetCFA(ctx); nfr++;
    return _URC_NO_REASON;
}
static void stack_hit(uintptr_t addr) {
    void* ip = NULL;
    // _Unwind_GetCFA in the backtrace callback returns the CFA of the frame below
    // (the callee), so frame i spans [fr_cfa[i], fr_cfa[i+1]).
    for (int i = 1; i < nfr; i++) if (addr < fr_cfa[i]) { ip = (void*) fr_ip[i - 1]; break; }
    for (int i = 0; i < KHITS; i++) {
        if (khits[i].ip == ip || !khits[i].n) { khits[i].ip = ip; khits[i].n++; return; }
    }
}
static int sv_find(uintptr_t w) {
    if (w < sv_min || w >= sv_max) return -1;
    uint32_t lo = 0, hi = nsv;               // last sv with sv.lo <= w
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (sv[m].lo <= w) lo = m + 1; else hi = m; }
    if (lo == 0) return -1;
    return w < sv[lo - 1].hi ? (int) (lo - 1) : -1;
}
static void scan_words(const void* a, const void* b, int flag, int holder, int self) {
    for (const uintptr_t* w = (const uintptr_t*) (((uintptr_t) a + 7) & ~(uintptr_t) 7); (const void*) (w + 1) <= b; w++) {
        int i = sv_find(*w);
        if (i < 0 || i == self) continue;
        sv[i].flags |= (uint8_t) flag;
        if (flag == F_STACK) stack_hit((uintptr_t) w);
        if (flag == F_INTERNAL && nie < (1u << 20)) { ie_src[nie] = (uint32_t) self; ie_tgt[nie] = (uint32_t) i; nie++; }
        if (flag == F_HEAP && sv[i].holder < 0) sv[i].holder = holder;
    }
}
static void enum_cb(void* obj, size_t bytes, void* cd) {
    (void) cd;
    if ((char*) obj == cur_stack_base) return;            // live part scanned separately, rest wiped
    size_t sz = 0;
    if (GC_get_kind_and_size(obj, &sz) == 0 /* GC_I_PTRFREE */) return;
    int self = sv_find((uintptr_t) obj);
    if (self >= 0 && sv[self].lo == (uintptr_t) obj) scan_words(obj, (char*) obj + bytes, F_INTERNAL, -1, self);
    else scan_words(obj, (char*) obj + bytes, F_HEAP, amap_get(obj), -1);
}
static void* enum_locked(void* cd) { GC_enumerate_reachable_objects_inner(enum_cb, cd); return NULL; }
static int phdr_cb(struct dl_phdr_info* info, size_t sz, void* cd) {
    (void) sz; (void) cd;
    if (info->dlpi_name && strstr(info->dlpi_name, "allocsurv")) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)* ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        char* a = (char*) (info->dlpi_addr + ph->p_vaddr);
        scan_words(a, a + ph->p_memsz, F_STATIC, -1, -1);
    }
    return 0;
}
static int sv_cmp(const void* a, const void* b) {
    uintptr_t x = ((const SV*) a)->lo, y = ((const SV*) b)->lo;
    return x < y ? -1 : x > y;
}
static void add_edge(int ssite, int cat, int holder, unsigned long bytes) {
    unsigned h = ((unsigned) ssite * 31u + (unsigned) cat * 7u + (unsigned) holder) & (EDGES - 1);
    for (int i = 0; i < EDGES; i++) {
        Edge* e = &edges[(h + i) & (EDGES - 1)];
        if (e->n && e->surv_site == ssite && e->cat == cat && e->holder == holder) { e->n++; e->bytes += bytes; return; }
        if (!e->n) { e->surv_site = ssite; e->cat = cat; e->holder = holder; e->n = 1; e->bytes = bytes; return; }
    }
}
__attribute__((noinline)) static void analyze(uint32_t from, uint32_t to) {
    volatile char here = 0;
    nsv = 0;
    for (uint32_t i = from; i < to; i++) {
        Rec* r = &recs[i];
        if (r->size == UINT32_MAX || r->link == NULL) continue;
        uintptr_t p = ~r->hp;
        size_t gs = GC_size((void*) p);
        sv[nsv].lo = p; sv[nsv].hi = p + (gs ? gs : r->size); sv[nsv].rec = i; sv[nsv].flags = 0; sv[nsv].holder = -1;
        nsv++;
    }
    if (!nsv) { analyzed_reqs++; return; }
    qsort(sv, nsv, sizeof *sv, sv_cmp);
    sv_min = sv[0].lo; sv_max = 0;
    for (uint32_t i = 0; i < nsv; i++) if (sv[i].hi > sv_max) sv_max = sv[i].hi;
    cur_stack_base = (char*) GC_base((void*) &here);
    nfr = 0; _Unwind_Backtrace(unw_cb, NULL);
    if (getenv("ALLOCSURV_DEBUG") && analyzed_reqs == 0) for (int i = 0; i < nfr; i++) { Dl_info di; memset(&di, 0, sizeof di); dladdr((void*) fr_ip[i], &di); fprintf(stderr, "frame %d cfa=%#lx ip=%s+%#lx sp_here=%p\n", i, (unsigned long) fr_cfa[i], di.dli_fname ? di.dli_fname : "?", (unsigned long) (fr_ip[i] - (uintptr_t) di.dli_fbase), (void*) &here); }
    if (cur_stack_base) scan_words((const void*) &here, cur_stack_base + GC_size(cur_stack_base), F_STACK, -1, -1);
    dl_iterate_phdr(phdr_cb, NULL);
    GC_call_with_alloc_lock(enum_locked, NULL);
    // transitive closure: which survivors are reachable from a heap/static holder
    // (true escape), which only from stack words, which from nothing we scanned
    for (uint32_t i = 0; i < nsv; i++)
        reach[i] = (sv[i].flags & (F_HEAP | F_STATIC)) ? 1 : (sv[i].flags & F_STACK) ? 2 : 0;
    for (int changed = 1; changed; ) {
        changed = 0;
        for (uint32_t e = 0; e < nie; e++) {
            uint8_t s = reach[ie_src[e]], t = reach[ie_tgt[e]];
            if (s && (!t || s < t)) { reach[ie_tgt[e]] = s; changed = 1; }
        }
    }
    for (uint32_t i = 0; i < nsv; i++) {
        Rec* r = &recs[sv[i].rec];
        if (reach[i] == 1) { cl_heap_n++; cl_heap_b += r->size; sites[r->site].true_esc++; }
        else if (reach[i] == 2) { cl_stack_n++; cl_stack_b += r->size; }
        else { cl_none_n++; cl_none_b += r->size; }
    }
    nie = 0;
    for (uint32_t i = 0; i < nsv; i++) {
        Rec* r = &recs[sv[i].rec];
        int f = sv[i].flags, cat = (f & F_HEAP) ? 0 : (f & F_STACK) ? 1 : (f & F_STATIC) ? 2 : (f & F_INTERNAL) ? 3 : 4;
        add_edge((int) r->site, cat, cat == 0 ? sv[i].holder : -1, r->size);
        if (cat == 0 && sv[i].holder >= 0) sites[sv[i].holder].held++;
    }
    sv_min = sv_max = 0; nsv = 0;
    analyzed_reqs++;
}

static void boundary(void) {
    // close request `req`; called before request req+1 starts
    if (req < 0) return;
    long last = skip + measure + age;
    if (req < skip) { req_first_rec = nrec; return; }
    if (req >= last) return;
    in_hook = 1;
    double t0 = now_ms();
    uint32_t from = req_first_rec, to = nrec;
    GC_gcollect();                 count_req(from, to, 0);
    wipe_stack(); GC_gcollect();   count_req(from, to, 1);
    GC_gcollect();                 count_req(from, to, 2);
    if (req < skip + measure && (req - skip) % analyze_every == 0) analyze(from, to);
    // older survivors
    uint32_t keep = 0;
    for (uint32_t j = 0; j < nsurv; j++) {
        Rec* r = &recs[surv[j]];
        Site* s = &sites[r->site];
        long a = req - (long) r->req;
        if (r->link == NULL) {
            if (a == 1) { s->d_next++; s->b_next += r->size; }
            else { s->d_age++; s->b_age += r->size; }
        } else if (a >= age) {
            s->d_never++; s->b_never += r->size;
            GC_unregister_disappearing_link(&r->link);
        } else surv[keep++] = surv[j];
    }
    nsurv = keep;
    if (req < skip + measure)
        for (uint32_t i = from; i < to; i++) if (recs[i].size != UINT32_MAX) surv[nsurv++] = i;
    req_first_rec = nrec;
    gc_boundary_ms += now_ms() - t0;
    in_hook = 0;
    if (req == last - 1) dump();
}

static void on_recv(int fd, ssize_t n) {
    if (n <= 0 || mode_time || !is_http(fd)) return;
    if (req >= 0 && phase == 0) return;  // still reading request `req`
    boundary();
    req++; phase = 0;
}
static void on_send(int fd, ssize_t n) {
    if (n <= 0 || mode_time || req < 0 || phase == 1 || !is_http(fd)) return;
    phase = 1;
}

static void gc_event(GC_EventType e) {
    if (e == GC_EVENT_START) clock_gettime(CLOCK_MONOTONIC, &gc_t0);
    else if (e == GC_EVENT_END) {
        struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
        gc_ms_total += (t.tv_sec - gc_t0.tv_sec) * 1e3 + (t.tv_nsec - gc_t0.tv_nsec) / 1e6;
        gc_cycles++;
    }
}

static void init(void) {
    if (inited) return;
    inited = 1;
    r_malloc  = dlsym(RTLD_NEXT, "GC_malloc");
    r_atomic  = dlsym(RTLD_NEXT, "GC_malloc_atomic");
    r_uncoll  = dlsym(RTLD_NEXT, "GC_malloc_uncollectable");
    r_realloc = dlsym(RTLD_NEXT, "GC_realloc");
    r_recv = dlsym(RTLD_NEXT, "recv"); r_send = dlsym(RTLD_NEXT, "send");

    const char* e;
    if ((e = getenv("ALLOCSURV_MODE")) && !strcmp(e, "time")) mode_time = 1;
    if ((e = getenv("ALLOCSURV_PORT"))) port = atoi(e);
    if ((e = getenv("ALLOCSURV_SKIP"))) skip = atol(e);
    if ((e = getenv("ALLOCSURV_MEASURE"))) measure = atol(e);
    if ((e = getenv("ALLOCSURV_AGE"))) age = atol(e);
    if ((e = getenv("ALLOCSURV_ANALYZE")) && atol(e) > 0) analyze_every = atol(e);
    outpath = getenv("ALLOCSURV_OUT"); if (!outpath) outpath = "/tmp/allocsurv.txt";
    if (!mode_time) {
        sites = mapz(sizeof(Site) * SITES);
        recs = mapz(sizeof(Rec) * MAXREC);
        surv = mapz(sizeof(uint32_t) * MAXREC);
        amap = mapz(sizeof(AEnt) * AMAP);
        sv = mapz(sizeof(SV) * 65536);
        edges = mapz(sizeof(Edge) * EDGES);
        ie_src = mapz(sizeof(uint32_t) << 20); ie_tgt = mapz(sizeof(uint32_t) << 20); reach = mapz(65536);
        void* bt[4]; backtrace(bt, 4);   // load the unwinder now, not inside an allocation
    }
    wall0 = now_ms(); tsc0 = (double) __rdtsc(); tsc_ms0 = wall0;
}

__attribute__((constructor)) static void ctor(void) { init(); }

static void dump(void) {
    FILE* f = fopen(outpath, "w");
    if (!f) return;
    struct rusage ru; getrusage(RUSAGE_SELF, &ru);
    double cpu = ru.ru_utime.tv_sec * 1e3 + ru.ru_utime.tv_usec / 1e3 + ru.ru_stime.tv_sec * 1e3 + ru.ru_stime.tv_usec / 1e3;
    fprintf(f, "mode %s\n", mode_time ? "time" : "survive");
    fprintf(f, "total_allocs %lu\ntotal_bytes %lu\n", tot_allocs, tot_bytes);
    fprintf(f, "wall_ms %.1f\ncpu_ms %.1f\n", now_ms() - wall0, cpu);
    fprintf(f, "gc_cycles %lu\ngc_ms %.1f\nparallel_markers %d\n", gc_cycles, gc_ms_total, GC_get_parallel());
    { double ms = now_ms() - tsc_ms0, tps = ms > 0 ? ((double) __rdtsc() - tsc0) / ms : 1;
      fprintf(f, "alloc_ms %.1f\n", mode_time ? alloc_tsc / tps : 0.0); }
    fprintf(f, "gc_count %lu\nheap_size %lu\nfull_gc_total_ms %lu\n", (unsigned long) GC_get_gc_no(),
            (unsigned long) GC_get_heap_size(), (unsigned long) GC_get_full_gc_total_time());
    if (!mode_time) {
        fprintf(f, "requests_seen %ld\nskip %ld\nmeasure %ld\nage %ld\n", req + 1, skip, measure, age);
        fprintf(f, "measured_allocs %lu\nmeasured_bytes %lu\nrecords %u\nsites %d\n", m_allocs, m_bytes, nrec, nsites);
        fprintf(f, "wipe_ok %lu\nwipe_miss %lu\nwiped_bytes_avg %lu\nboundary_ms %.1f\n", wipe_ok, wipe_miss,
                wipe_ok ? wiped_bytes / wipe_ok : 0, gc_boundary_ms);
        fprintf(f, "still_tracked %u\nanalyzed_requests %lu\n", nsurv, analyzed_reqs);
        fprintf(f, "closure_heap_n %lu\nclosure_heap_bytes %lu\nclosure_stack_n %lu\nclosure_stack_bytes %lu\nclosure_none_n %lu\nclosure_none_bytes %lu\n",
                cl_heap_n, cl_heap_b, cl_stack_n, cl_stack_b, cl_none_n, cl_none_b);
        for (int i = 0; i < EDGES; i++) if (edges[i].n)
            fprintf(f, "E %d %d %d %lu %lu\n", edges[i].surv_site, edges[i].cat, edges[i].holder, edges[i].n, edges[i].bytes);
        for (int i = 0; i < KHITS && khits[i].n; i++) {
            Dl_info di; memset(&di, 0, sizeof di);
            if (khits[i].ip && dladdr(khits[i].ip, &di))
                fprintf(f, "K %lu %s+0x%lx\n", khits[i].n, di.dli_fname ? di.dli_fname : "?", (unsigned long) ((char*) khits[i].ip - (char*) di.dli_fbase));
            else fprintf(f, "K %lu ?\n", khits[i].n);
        }
        fprintf(f, "# idx phase n bytes d_raw d_wiped d_gc3 d_next d_age d_never b_raw b_wiped b_gc3 b_next b_age b_never held true_esc | frames(mod+off sym)\n");
        for (int i = 0; i < SITES; i++) {
            Site* s = &sites[i];
            if (!s->n && !s->held) continue;
            fprintf(f, "S %d %d %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu |", i, s->phase, s->n, s->bytes,
                    s->d_raw, s->d_wiped, s->d_gc3, s->d_next, s->d_age, s->d_never,
                    s->b_raw, s->b_wiped, s->b_gc3, s->b_next, s->b_age, s->b_never, s->held, s->true_esc);
            for (int j = 0; j < FRAMES; j++) {
                Dl_info di; memset(&di, 0, sizeof di);
                if (!s->fr[j] || !dladdr(s->fr[j], &di)) { fprintf(f, " ?"); continue; }
                fprintf(f, " %s+0x%lx", di.dli_fname ? di.dli_fname : "?",
                        (unsigned long) ((char*) s->fr[j] - (char*) di.dli_fbase));
            }
            fprintf(f, "\n");
        }
    }
    fclose(f);
    dumped = 1;
}

__attribute__((destructor)) static void dtor(void) { if (mode_time || !dumped) dump(); }

static void snapshot(void) {
    snap_req = 0;
    char path[512]; snprintf(path, sizeof path, "%s.%d", outpath, snap_no++);
    const char* keep = outpath; outpath = path; dump(); outpath = keep; dumped = 0;
}
void* GC_malloc(size_t n) {
    init(); if (snap_req) snapshot();
    if (mode_time) { unsigned long long t = __rdtsc(); void* p = r_malloc(n); alloc_tsc += __rdtsc() - t; tot_allocs++; tot_bytes += n; return p; }
    void* p = r_malloc(n); track(p, n); return p;
}
void* GC_malloc_atomic(size_t n) {
    init();
    if (mode_time) { unsigned long long t = __rdtsc(); void* p = r_atomic(n); alloc_tsc += __rdtsc() - t; tot_allocs++; tot_bytes += n; return p; }
    void* p = r_atomic(n); track(p, n); return p;
}
void* GC_malloc_uncollectable(size_t n) { init(); tot_allocs++; tot_bytes += n; return r_uncoll(n); }
void* GC_realloc(void* q, size_t n)     { init(); void* p = r_realloc(q, n); track(p, n); return p; }

ssize_t recv(int fd, void* b, size_t n, int fl) { init(); ssize_t r = r_recv(fd, b, n, fl); on_recv(fd, r); return r; }
ssize_t send(int fd, const void* b, size_t n, int fl) { init(); ssize_t r = r_send(fd, b, n, fl); on_send(fd, r); return r; }

__attribute__((constructor(65535))) static void ctor_events(void) {
    init();
    if (mode_time) { GC_set_on_collection_event(gc_event); signal(SIGUSR1, on_usr1); }
}
