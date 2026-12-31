/*
 * amm_proto.h — AMM phase 2 prototype: one region per HTTP request.
 *
 * Force-included into every C translation unit of an AMM build of the
 * reference server (gcc -include, see build.sh / gcc-wrapper.sh): the
 * generated C, amc's stdlib archive and every package. Nothing here is
 * part of a release; the GC build of the same sources does not see it.
 *
 * What it does:
 *   - GC_MALLOC / GC_MALLOC_ATOMIC (and code_alloc, which maps to
 *     GC_MALLOC) go to the current region when one is active, to the GC
 *     otherwise (amc_region.h's amc_alloc). GC_REALLOC / GC_FREE /
 *     GC_STRDUP / GC_register_finalizer learn to recognise a region
 *     pointer.
 *   - swapcontext saves and restores the current region around every
 *     fiber switch (amalgame-async), so a request region follows its
 *     fiber and the other fibers never allocate in it.
 *   - AMM_REQUEST_BEGIN / AMM_REQUEST_END: the hooks a server loop calls
 *     around one request (net-http feature/amm-proto branch). The region
 *     is only used when the environment variable AMM_REGIONS=1 is set;
 *     otherwise the AMM build behaves like the GC build (plus the cost
 *     of the indirection).
 *   - AMM_PERSIST_BEGIN / AMM_PERSIST_END: persist(...) by hand, for the
 *     objects a request creates that outlive it (pool connections).
 *
 * Build options:
 *   -DAMM_PROTO_QUARANTINE  escape finder: every request region gets its
 *                           own pages from a reserved arena, registered
 *                           as GC roots while the request runs; at the
 *                           end they are unmapped (PROT_NONE) and never
 *                           reused. Any later access to request memory
 *                           faults; the SIGSEGV handler prints the
 *                           address and a backtrace. Slow, debug only.
 *   -DAMC_REGION_DEBUG      regions poison released memory with 0xDD.
 */
#ifndef AMM_PROTO_H
#define AMM_PROTO_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include "../../runtime/amc_region.h"
#ifdef AMM_PROTO_QUARANTINE
  #include <signal.h>
  #include <unistd.h>
  #include <sys/mman.h>
  #include <execinfo.h>
#endif

#define AMM_PROTO_WEAK __attribute__((weak))
#define AMM_PROTO_UNUSED __attribute__((unused))

/* Counters (one process, one thread in the reference server). */
typedef struct AmmProtoStats {
    unsigned long requests;          /* request regions opened */
    unsigned long region_allocs;     /* allocations served by a region */
    unsigned long region_bytes;
    unsigned long gc_allocs;         /* allocations that went to the GC (counted builds) */
    unsigned long finalizers_skipped;/* GC_register_finalizer on a region object */
    unsigned long frees_skipped;     /* GC_FREE on a region object */
    unsigned long reallocs_moved;    /* GC_REALLOC of a region object */
} AmmProtoStats;
AMM_PROTO_WEAK AmmProtoStats amm_proto_stats;
AMM_PROTO_WEAK int amm_proto_mode = -1;   /* -1 unknown, 0 off, 1 regions */

static inline AMM_PROTO_UNUSED void amm_proto_report(void);
static inline AMM_PROTO_UNUSED int amm_proto_enabled(void) {
    if (__builtin_expect(amm_proto_mode < 0, 0)) {
        const char* e = getenv("AMM_REGIONS");
        amm_proto_mode = (e && e[0] == '1') ? 1 : 0;
        if (amm_proto_mode && getenv("AMM_REPORT")) atexit(amm_proto_report);
    }
    return amm_proto_mode;
}

#ifndef AMM_PROTO_QUARANTINE
/* ─── Normal mode: amc_region.h regions ──────────────────────────── */

typedef AmcRegion AmmProtoRegion;
#define amm_proto_current()      amc_region_current_get()
#define amm_proto_current_set(r) amc_region_current_set(r)

/* A region object is inside an uncollectable 64 KiB block, past its
 * header: GC_base gives the block, not the object. A GC object is its
 * own base; static data has no base. */
static inline AMM_PROTO_UNUSED int amm_proto_is_region_ptr(const void* p) {
    if (!p || !amm_proto_stats.requests) return 0;   /* no region ever opened */
    void* b = GC_base((void*) p);
    return b != NULL && b != p;
}
/* Bytes readable from p to the end of its block. */
static inline AMM_PROTO_UNUSED size_t amm_proto_region_room(const void* p) {
    char* b = (char*) GC_base((void*) p);
    return (size_t) (b + GC_size(b) - (const char*) p);
}

static inline AMM_PROTO_UNUSED void* amm_proto_malloc(size_t n) {
    AmcRegion* r = amc_region_tls.current;
    if (r) {
#ifdef AMM_PROTO_COUNT
        amm_proto_stats.region_allocs++; amm_proto_stats.region_bytes += n;
#endif
        return amc_region_alloc(r, n);
    }
#ifdef AMM_PROTO_COUNT
    amm_proto_stats.gc_allocs++;
#endif
    return GC_malloc(n);
}
static inline AMM_PROTO_UNUSED void* amm_proto_malloc_atomic(size_t n) {
    AmcRegion* r = amc_region_tls.current;
    if (r) {
#ifdef AMM_PROTO_COUNT
        amm_proto_stats.region_allocs++; amm_proto_stats.region_bytes += n;
#endif
        return amc_region_alloc(r, n);
    }
#ifdef AMM_PROTO_COUNT
    amm_proto_stats.gc_allocs++;
#endif
    return GC_malloc_atomic(n);
}

static inline AMM_PROTO_UNUSED void* amm_proto_req_begin(void) {
    if (!amm_proto_enabled()) return NULL;
    AmcRegion* r = amc_region_acquire();
    amc_region_enter(r);
    amm_proto_stats.requests++;
    return r;
}
static inline AMM_PROTO_UNUSED void amm_proto_req_end(void* rv) {
    AmcRegion* r = (AmcRegion*) rv;
    if (!r) return;
    if (amc_region_tls.current == r) amc_region_leave(r);
    amc_region_release(r);
}

#else
/* ─── Quarantine mode: escape finder ─────────────────────────────── */

#define AMM_Q_ARENA   ((size_t) 64 << 30)      /* reserved address space */
#define AMM_Q_CHUNK   ((size_t) 64 << 10)      /* bytes per chunk */
#define AMM_Q_PAGE    ((size_t) 4096)

typedef struct AmmQChunk { char* base; size_t size; size_t used; struct AmmQChunk* next; } AmmQChunk;
typedef struct AmmQRegion { AmmQChunk* chunks; unsigned long id; struct AmmQRegion* parent; } AmmQRegion;
typedef AmmQRegion AmmProtoRegion;

AMM_PROTO_WEAK char* amm_q_arena;
AMM_PROTO_WEAK size_t amm_q_next;
AMM_PROTO_WEAK AmmQRegion* amm_q_current;
AMM_PROTO_WEAK unsigned long amm_q_released;
AMM_PROTO_WEAK unsigned long amm_q_chunks_live;
#define amm_proto_current()      amm_q_current
#define amm_proto_current_set(r) (amm_q_current = (r))

static void amm_q_segv(int sig, siginfo_t* si, void* uc) {
    (void) uc;
    char msg[256];
    char* a = (char*) si->si_addr;
    int in = amm_q_arena && a >= amm_q_arena && a < amm_q_arena + AMM_Q_ARENA;
    int n = snprintf(msg, sizeof msg,
        "\n[amm-q] signal %d at %p (%s), requests=%lu released=%lu\n",
        sig, (void*) a, in ? "RELEASED REQUEST MEMORY: escape" : "not region memory",
        amm_proto_stats.requests, amm_q_released);
    if (n > 0) { ssize_t w = write(2, msg, (size_t) n); (void) w; }
    void* bt[64];
    int k = backtrace(bt, 64);
    backtrace_symbols_fd(bt, k, 2);
    _exit(97);
}

static inline AMM_PROTO_UNUSED void amm_q_init(void) {
    if (amm_q_arena) return;
    amm_q_arena = (char*) mmap(NULL, AMM_Q_ARENA, PROT_NONE,
                               MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (amm_q_arena == MAP_FAILED) { perror("amm-q mmap"); abort(); }
    static char altstack[64 * 1024];
    stack_t ss; ss.ss_sp = altstack; ss.ss_size = sizeof altstack; ss.ss_flags = 0;
    sigaltstack(&ss, NULL);
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = amm_q_segv; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    fprintf(stderr, "[amm-q] quarantine arena at %p\n", (void*) amm_q_arena);
}

static inline AMM_PROTO_UNUSED int amm_proto_is_region_ptr(const void* p) {
    const char* c = (const char*) p;
    return amm_q_arena && c >= amm_q_arena && c < amm_q_arena + AMM_Q_ARENA;
}
static inline AMM_PROTO_UNUSED size_t amm_proto_region_room(const void* p) {
    for (AmmQChunk* k = amm_q_current ? amm_q_current->chunks : NULL; k; k = k->next)
        if ((const char*) p >= k->base && (const char*) p < k->base + k->size)
            return (size_t) (k->base + k->size - (const char*) p);
    return 0;   /* not in the current region: realloc copies nothing (reported) */
}

static inline AMM_PROTO_UNUSED void* amm_q_alloc(AmmQRegion* r, size_t n) {
    size_t sz = (n + 15) & ~(size_t) 15;
    if (!sz) sz = 16;
    AmmQChunk* k = r->chunks;
    if (!k || k->used + sz > k->size) {
        size_t csz = sz > AMM_Q_CHUNK ? (sz + AMM_Q_PAGE - 1) & ~(AMM_Q_PAGE - 1) : AMM_Q_CHUNK;
        if (amm_q_next + csz + AMM_Q_PAGE > AMM_Q_ARENA) { fputs("[amm-q] arena exhausted\n", stderr); abort(); }
        char* base = amm_q_arena + amm_q_next;
        amm_q_next += csz + AMM_Q_PAGE;            /* guard page between chunks */
        if (mprotect(base, csz, PROT_READ | PROT_WRITE) != 0) { perror("amm-q mprotect"); abort(); }
        GC_add_roots(base, base + csz);
        k = (AmmQChunk*) malloc(sizeof *k);
        k->base = base; k->size = csz; k->used = 0; k->next = r->chunks;
        r->chunks = k;
        amm_q_chunks_live++;
    }
    void* p = k->base + k->used;
    k->used += sz;
    amm_proto_stats.region_allocs++; amm_proto_stats.region_bytes += n;
    return p;   /* fresh pages: already zero */
}

static inline AMM_PROTO_UNUSED void* amm_proto_malloc(size_t n) {
    if (amm_q_current) return amm_q_alloc(amm_q_current, n);
    amm_proto_stats.gc_allocs++;
    return GC_malloc(n);
}
static inline AMM_PROTO_UNUSED void* amm_proto_malloc_atomic(size_t n) {
    if (amm_q_current) return amm_q_alloc(amm_q_current, n);
    amm_proto_stats.gc_allocs++;
    return GC_malloc_atomic(n);
}

static inline AMM_PROTO_UNUSED void* amm_proto_req_begin(void) {
    if (!amm_proto_enabled()) return NULL;
    amm_q_init();
    AmmQRegion* r = (AmmQRegion*) calloc(1, sizeof *r);
    r->id = ++amm_proto_stats.requests;
    r->parent = amm_q_current;
    amm_q_current = r;
    return r;
}
static inline AMM_PROTO_UNUSED void amm_proto_req_end(void* rv) {
    AmmQRegion* r = (AmmQRegion*) rv;
    if (!r) return;
    if (amm_q_current == r) amm_q_current = r->parent;
    for (AmmQChunk* k = r->chunks; k; ) {
        AmmQChunk* nx = k->next;
        GC_remove_roots(k->base, k->base + k->size);
        madvise(k->base, k->size, MADV_DONTNEED);
        mprotect(k->base, k->size, PROT_NONE);
        free(k);
        amm_q_chunks_live--;
        k = nx;
    }
    amm_q_released++;
    free(r);
}
#endif /* AMM_PROTO_QUARANTINE */

/* ─── Common: the GC entry points that see region pointers ───────── */

static inline AMM_PROTO_UNUSED void* amm_proto_realloc(void* p, size_t n) {
    if (p && amm_proto_is_region_ptr(p)) {
        amm_proto_stats.reallocs_moved++;
        void* q = amm_proto_malloc(n);
        size_t room = amm_proto_region_room(p);
        if (q) memcpy(q, p, room < n ? room : n);
        return q;
    }
    /* A GC object stays in the GC, even when it grows during a request:
     * a persistent buffer must not move into the region. */
    return GC_realloc(p, n);
}
static inline AMM_PROTO_UNUSED void amm_proto_free(void* p) {
    if (p && amm_proto_is_region_ptr(p)) { amm_proto_stats.frees_skipped++; return; }
    GC_free(p);
}
static inline AMM_PROTO_UNUSED char* amm_proto_strdup(const char* s) {
    if (!s) return NULL;
    size_t n = strlen(s);
    char* d = (char*) amm_proto_malloc_atomic(n + 1);
    if (d) memcpy(d, s, n + 1);
    return d;
}
static inline AMM_PROTO_UNUSED char* amm_proto_strndup(const char* s, size_t m) {
    if (!s) return NULL;
    size_t n = strnlen(s, m);
    char* d = (char*) amm_proto_malloc_atomic(n + 1);
    if (d) { memcpy(d, s, n); d[n] = 0; }
    return d;
}
/* A finalizer on a request object (Threading.MutexNew in a Session):
 * the region frees the memory, the finalizer would never run on it
 * anyway. Skipped and counted. */
static inline AMM_PROTO_UNUSED void amm_proto_register_finalizer(void* obj, GC_finalization_proc fn,
        void* cd, GC_finalization_proc* ofn, void** ocd) {
    if (obj && amm_proto_is_region_ptr(obj)) {
        amm_proto_stats.finalizers_skipped++;
        if (ofn) *ofn = 0;
        if (ocd) *ocd = 0;
        return;
    }
    GC_register_finalizer(obj, fn, cd, ofn, ocd);
}

/* Fiber switch: the region current in the context being left is saved
 * on that context's stack and restored when it is resumed. A context
 * resumed for the first time (a new fiber) starts with no region. */
static inline AMM_PROTO_UNUSED int amm_proto_swapcontext(ucontext_t* from, const ucontext_t* to) {
    AmmProtoRegion* mine = amm_proto_current();
    amm_proto_current_set(NULL);
    int rc = swapcontext(from, to);
    amm_proto_current_set(mine);
    return rc;
}

static inline AMM_PROTO_UNUSED void amm_proto_report(void) {
    fprintf(stderr, "[amm] requests=%lu region_allocs=%lu region_bytes=%lu finalizers_skipped=%lu frees_skipped=%lu reallocs_moved=%lu gc_allocs=%lu\n",
            amm_proto_stats.requests, amm_proto_stats.region_allocs, amm_proto_stats.region_bytes,
            amm_proto_stats.finalizers_skipped, amm_proto_stats.frees_skipped, amm_proto_stats.reallocs_moved, amm_proto_stats.gc_allocs);
    fprintf(stderr, "[amm] gc: collections=%lu heap=%lu KiB\n", (unsigned long) GC_get_gc_no(), (unsigned long) (GC_get_heap_size() >> 10));
#ifndef AMM_PROTO_QUARANTINE
    AmcRegionStats s; amc_region_stats_get(&s);
    fprintf(stderr, "[amm] regions: acquired=%zu released=%zu blocks_from_gc=%zu high_water=%zu trimmed=%zu large=%zu\n",
            s.regions_acquired, s.regions_released, s.blocks_from_gc, s.blocks_high_water, s.blocks_trimmed, s.large_blocks);
#endif
}

/* ─── Redirections (after every header above is parsed) ─────────── */

#undef GC_MALLOC
#undef GC_MALLOC_ATOMIC
#undef GC_REALLOC
#undef GC_FREE
#undef GC_STRDUP
#undef GC_STRNDUP
#define GC_MALLOC(n)          amm_proto_malloc((size_t) (n))
#define GC_MALLOC_ATOMIC(n)   amm_proto_malloc_atomic((size_t) (n))
#define GC_REALLOC(p, n)      amm_proto_realloc((p), (size_t) (n))
#define GC_FREE(p)            amm_proto_free(p)
#define GC_STRDUP(s)          amm_proto_strdup(s)
#define GC_STRNDUP(s, n)      amm_proto_strndup((s), (n))
#define GC_malloc(n)          amm_proto_malloc((size_t) (n))
#define GC_malloc_atomic(n)   amm_proto_malloc_atomic((size_t) (n))
#define GC_realloc(p, n)      amm_proto_realloc((p), (size_t) (n))
#define GC_free(p)            amm_proto_free(p)
#define GC_strdup(s)          amm_proto_strdup(s)
#define GC_strndup(s, n)      amm_proto_strndup((s), (n))
#define GC_register_finalizer(o, f, c, of, oc) amm_proto_register_finalizer((o), (f), (c), (of), (oc))
#define swapcontext(f, t)     amm_proto_swapcontext((f), (t))

/* Always the GC: for lazily built process-wide caches (build.sh rewrites
 * the amc runtime's single-character string table to use it). */
#define AMM_GC_ONLY_MALLOC_ATOMIC(n) amm_proto_gc_only_atomic_((size_t) (n))
static inline AMM_PROTO_UNUSED void* amm_proto_gc_only_atomic_(size_t n) {
#undef GC_malloc_atomic
    return GC_malloc_atomic(n);
#define GC_malloc_atomic(n)   amm_proto_malloc_atomic((size_t) (n))
}

#define AMM_REQUEST_BEGIN()   amm_proto_req_begin()
#define AMM_REQUEST_END(r)    amm_proto_req_end(r)
#define AMM_PERSIST_BEGIN()   ((void*) amm_proto_persist_begin_())
#define AMM_PERSIST_END(s)    amm_proto_persist_end_(s)
static inline AMM_PROTO_UNUSED void* amm_proto_persist_begin_(void) {
    void* s = (void*) amm_proto_current();
    amm_proto_current_set(NULL);
    return s;
}
static inline AMM_PROTO_UNUSED void amm_proto_persist_end_(void* s) {
    amm_proto_current_set((AmmProtoRegion*) s);
}

/* AMM phase 7b prototype: the request-lifetime contract (amm-phase7b.md).
 * The framework (amalgame-web feature/amm-proto) suspends the request
 * region around the code that may keep a value beyond the request and
 * around the route handler; outside those spans its allocations go to the
 * request region. AMM_FW_IN evaluates, in the request region, a call the
 * application makes on a request-scoped object (hand-edited app C: what
 * the compiler would do for HttpResponse.New().Json(j)). */
#define AMM_FW_SUSPEND()      amm_proto_persist_begin_()
#define AMM_FW_RESUME(s)      amm_proto_persist_end_(s)
#ifndef AMM_PROTO_QUARANTINE
#define AMM_FW_IN(e) ({ \
    AmmProtoRegion* amm_fw_s_ = amm_proto_current(); \
    amm_proto_current_set((AmmProtoRegion*) amc_region_request()); \
    __typeof__(e) amm_fw_v_ = (e); \
    amm_proto_current_set(amm_fw_s_); \
    amm_fw_v_; })
/* AMM phase 9 prototype (amm-phase9.md): AMM_IN(r, e) evaluates e with
 * region r as the allocation target (NULL: the GC). Hand-edited app C uses
 * it for what amc would emit as a region variant `<fn>__amm(r, ...)` of a
 * stdlib method whose whole call graph was audited (json parse path,
 * Result.Ok / Err): everything the call allocates goes to r. */
#define AMM_IN(r, e) ({ \
    AmmProtoRegion* amm_in_s_ = amm_proto_current(); \
    amm_proto_current_set((AmmProtoRegion*) (r)); \
    __typeof__(e) amm_in_v_ = (e); \
    amm_proto_current_set(amm_in_s_); \
    amm_in_v_; })
#endif

#endif /* AMM_PROTO_H */
