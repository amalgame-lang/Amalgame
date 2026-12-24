/*
 * amc_region.h — AMM regions for the hosted runtime (phase 1).
 *
 * Status: runtime only. Nothing includes this header yet: `_runtime.h`
 * and the code generator are unchanged, so existing programs and the
 * generated C do not change. Phase 4 of docs/memory-management/
 * amm-roadmap.md wires it in for `@amm` files. API and GC cohabitation:
 * docs/memory-management/amm-runtime.md.
 *
 * A region is a chain of blocks (16 KiB by default: amm-measure.md §7
 * measured less RSS than 64 KiB at the same throughput) with bump
 * allocation (16-byte aligned).
 * Releasing a region zeroes the bytes it used and returns its blocks to
 * a per-thread pool, so steady state makes no system call and no GC
 * allocation. The pool keeps only what recent peaks needed; extra blocks
 * go back to the GC (GC_FREE), so the heap can shrink.
 *
 * GC cohabitation (spec §7.2):
 *   - Blocks are GC_MALLOC_UNCOLLECTABLE: the collector scans them, so a
 *     GC object referenced only from a region stays alive.
 *   - Blocks are zeroed on release, before they go back to the pool, so
 *     an old pointer in a pooled block never keeps a GC object alive.
 *   - A GC object must not point into a region (the compiler's escape
 *     check, spec §6, enforces it; the runtime does not).
 *
 * Threads: every thread has its own pool and its own "current region"
 * (thread-local). A region belongs to the thread that acquired it and
 * must be released on that thread.
 *
 * Fibers: a region belongs to a request, not to a thread. A fiber
 * scheduler saves the current region of the fiber it leaves and
 * restores the one of the fiber it resumes, with amc_region_current_get
 * / amc_region_current_set.
 *
 * Build options:
 *   -DAMC_REGION_DEBUG          poison released memory with 0xDD, check
 *                               enter/leave pairing, count allocations
 *   -DAMC_REGION_BLOCK_SIZE=n   standard block size (default 16 KiB)
 *   AddressSanitizer builds     poison unused and released region bytes
 *                               (detected through __SANITIZE_ADDRESS__ or
 *                               __has_feature(address_sanitizer))
 */
#ifndef AMC_REGION_H
#define AMC_REGION_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(_WIN32) && !defined(GC_NOT_DLL)
  #define GC_NOT_DLL
#endif
#include <gc.h>
#if !defined(_WIN32)
  #include <pthread.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ─── Configuration ───────────────────────────────── */

#ifndef AMC_REGION_BLOCK_SIZE
#define AMC_REGION_BLOCK_SIZE ((size_t) 16 * 1024)   /* bytes, header included */
#endif
#define AMC_REGION_ALIGN ((size_t) 16)
/* Allocations above this size get a dedicated block, freed on release. */
#ifndef AMC_REGION_LARGE_THRESHOLD
#define AMC_REGION_LARGE_THRESHOLD (AMC_REGION_BLOCK_SIZE / 4)
#endif
/* High-water policy: the pool always keeps up to MIN free blocks, at most
 * MAX, and in between whatever the busiest moment of the last window
 * (TRIM_PERIOD releases) needed. */
#ifndef AMC_REGION_MIN_FREE_BLOCKS
#define AMC_REGION_MIN_FREE_BLOCKS 4
#endif
#ifndef AMC_REGION_MAX_FREE_BLOCKS
#define AMC_REGION_MAX_FREE_BLOCKS 256
#endif
#ifndef AMC_REGION_TRIM_PERIOD
#define AMC_REGION_TRIM_PERIOD 1024
#endif
#define AMC_REGION_POISON 0xDD

#if defined(__SANITIZE_ADDRESS__)
  #define AMC_REGION_ASAN 1
#elif defined(__has_feature)
  #if __has_feature(address_sanitizer)
    #define AMC_REGION_ASAN 1
  #endif
#endif
#ifdef AMC_REGION_ASAN
  #include <sanitizer/asan_interface.h>
  #define AMC_REGION_ASAN_POISON(p, n)   ASAN_POISON_MEMORY_REGION((p), (n))
  #define AMC_REGION_ASAN_UNPOISON(p, n) ASAN_UNPOISON_MEMORY_REGION((p), (n))
  #define AMC_REGION_REDZONE AMC_REGION_ALIGN   /* gap after each allocation */
#else
  #define AMC_REGION_ASAN_POISON(p, n)   ((void) 0)
  #define AMC_REGION_ASAN_UNPOISON(p, n) ((void) 0)
  #define AMC_REGION_REDZONE ((size_t) 0)
#endif

/* Thread-local state. `weak` merges the copies emitted by every
 * translation unit that includes this header into one symbol per
 * program (same technique as amalgame-async's scheduler). In a PIE or
 * non-PIE executable, which is how amc links programs and packages, gcc
 * reaches it with the initial-exec model: one %fs-relative load. Forcing
 * tls_model("initial-exec") on a weak symbol is not used: UBSan builds
 * then compute a null address. Define AMC_REGION_TLS to override. */
#if defined(AMC_REGION_TLS)
  /* set by the build */
#elif defined(_WIN32)
  /* PE/COFF has no weak TLS definition: `selectany` (COMDAT, which needs
   * an initializer: AMC_REGION_TLS_INIT) merges the copies of every
   * translation unit into one, as `weak` does on ELF and Mach-O. Without
   * it, two units that include this header (an @amm program and an @amm
   * package, or a package header that includes it) fail to link with a
   * duplicate `amc_region_tls`. */
  #define AMC_REGION_TLS __attribute__((selectany)) __thread
  #ifndef AMC_REGION_TLS_INIT
    #define AMC_REGION_TLS_INIT = { 0 }
  #endif
#else
  #define AMC_REGION_TLS __attribute__((weak)) __thread
#endif
#ifndef AMC_REGION_TLS_INIT
  #define AMC_REGION_TLS_INIT
#endif

#if defined(__GNUC__)
  #define AMC_REGION_LIKELY(x)   __builtin_expect(!!(x), 1)
  #define AMC_REGION_UNLIKELY(x) __builtin_expect(!!(x), 0)
  #define AMC_REGION_NOINLINE    __attribute__((noinline, unused))
#else
  #define AMC_REGION_LIKELY(x)   (x)
  #define AMC_REGION_UNLIKELY(x) (x)
  #define AMC_REGION_NOINLINE
#endif

/* ─── Types ───────────────────────────────────────── */

typedef struct AmcRegionBlock {
    struct AmcRegionBlock* next;
    size_t size;                /* data bytes after the header */
    size_t used;                /* bytes handed out (valid once the block is not the head) */
    size_t pad_;                /* keeps the data 16-byte aligned */
} AmcRegionBlock;

#define AMC_REGION_BLOCK_DATA(b) ((char*) (b) + sizeof(AmcRegionBlock))
#define AMC_REGION_BLOCK_DATA_SIZE (AMC_REGION_BLOCK_SIZE - sizeof(AmcRegionBlock))

typedef struct AmcRegion {
    char*            cur;       /* next free byte in `head` */
    char*            end;       /* end of `head`'s data */
    AmcRegionBlock*  head;      /* standard blocks, newest first */
    AmcRegionBlock*  large;     /* dedicated blocks for large allocations */
    struct AmcRegion* parent;   /* current region when this one was entered */
    struct AmcRegion* next_free;
    size_t           nblocks;   /* standard blocks owned (head chain) */
    int              entered;
    int              acquired;
#ifdef AMC_REGION_DEBUG
    void*            owner;     /* &amc_region_tls of the acquiring thread */
#endif
} AmcRegion;

typedef struct AmcRegionStats {
    size_t regions_acquired;    /* amc_region_acquire calls */
    size_t regions_released;
    size_t blocks_live;         /* standard blocks owned by regions now */
    size_t blocks_free;         /* standard blocks waiting in the pool */
    size_t blocks_high_water;   /* max of blocks_live + blocks_free */
    size_t blocks_from_gc;      /* standard blocks ever allocated from the GC */
    size_t blocks_trimmed;      /* standard blocks given back to the GC */
    size_t large_blocks;        /* dedicated blocks ever allocated */
    size_t large_live;          /* dedicated blocks owned by regions now */
    /* The two below are counted only with AMC_REGION_DEBUG (fast path). */
    size_t allocs;              /* allocations served by a region */
    size_t bytes;               /* bytes requested from a region */
} AmcRegionStats;

typedef struct AmcRegionThread {
    AmcRegion*      current;        /* allocation target of AMC_ALLOC, or NULL */
    AmcRegion*      free_regions;   /* recycled descriptors */
    AmcRegionBlock* free_blocks;    /* zeroed standard blocks */
    size_t          peak_window;    /* max blocks in use in this window */
    size_t          peak_prev;      /* same, previous window */
    size_t          window_releases;
    int             registered;     /* thread-exit destructor installed */
    AmcRegionStats  stats;
} AmcRegionThread;

AMC_REGION_TLS AmcRegionThread amc_region_tls AMC_REGION_TLS_INIT;

/* ─── Internals ───────────────────────────────────── */

static inline size_t amc_region_round_(size_t n) {
    size_t s = (n + AMC_REGION_ALIGN - 1) & ~(AMC_REGION_ALIGN - 1);
    return s ? s : AMC_REGION_ALIGN;   /* n == 0: a distinct 16-byte slot */
}

/* Fill released bytes: zero (no stale pointer keeps a GC object alive),
 * or 0xDD in debug mode (0xDDDD... is not a valid heap address either). */
static inline void amc_region_scrub_(char* p, size_t n) {
    AMC_REGION_ASAN_UNPOISON(p, n);
#ifdef AMC_REGION_DEBUG
    memset(p, AMC_REGION_POISON, n);
#else
    memset(p, 0, n);
#endif
    AMC_REGION_ASAN_POISON(p, n);
}

#if !defined(_WIN32)
static inline void amc_region_thread_shutdown(void);
__attribute__((weak)) pthread_key_t  amc_region_key_;
__attribute__((weak)) pthread_once_t amc_region_key_once_ = PTHREAD_ONCE_INIT;
static inline void amc_region_key_dtor_(void* unused) { (void) unused; amc_region_thread_shutdown(); }
static inline void amc_region_key_init_(void) { pthread_key_create(&amc_region_key_, amc_region_key_dtor_); }
#endif

static inline void amc_region_register_thread_(AmcRegionThread* t) {
    if (t->registered) return;
    t->registered = 1;
#if !defined(_WIN32)
    /* Free the pool when the thread exits (pthread key destructor). */
    pthread_once(&amc_region_key_once_, amc_region_key_init_);
    pthread_setspecific(amc_region_key_, (void*) t);
#endif
}

static inline void amc_region_note_use_(AmcRegionThread* t) {
    size_t total = t->stats.blocks_live + t->stats.blocks_free;
    if (total > t->stats.blocks_high_water) t->stats.blocks_high_water = total;
    if (t->stats.blocks_live > t->peak_window) t->peak_window = t->stats.blocks_live;
}

static AMC_REGION_NOINLINE AmcRegionBlock* amc_region_block_get_(AmcRegionThread* t) {
    AmcRegionBlock* b = t->free_blocks;
    if (b) {
        t->free_blocks = b->next;
        t->stats.blocks_free--;
    } else {
        b = (AmcRegionBlock*) GC_MALLOC_UNCOLLECTABLE(AMC_REGION_BLOCK_SIZE);
        if (!b) return NULL;
        b->size = AMC_REGION_BLOCK_DATA_SIZE;
        t->stats.blocks_from_gc++;
#ifdef AMC_REGION_DEBUG
        memset(AMC_REGION_BLOCK_DATA(b), AMC_REGION_POISON, b->size);
#endif
        AMC_REGION_ASAN_POISON(AMC_REGION_BLOCK_DATA(b), b->size);
        amc_region_register_thread_(t);
    }
    b->next = NULL;
    b->used = 0;
    t->stats.blocks_live++;
    amc_region_note_use_(t);
    return b;
}

/* Return a scrubbed standard block to the pool, then give the GC back
 * whatever the pool holds beyond the high-water policy: enough free
 * blocks to cover the busiest moment of the current and previous
 * windows (blocks in use + free), clamped to [MIN, MAX]. */
static inline void amc_region_block_put_(AmcRegionThread* t, AmcRegionBlock* b) {
    t->stats.blocks_live--;
    b->next = t->free_blocks;
    t->free_blocks = b;
    t->stats.blocks_free++;
    size_t peak = t->peak_prev > t->peak_window ? t->peak_prev : t->peak_window;
    size_t keep = peak > t->stats.blocks_live ? peak - t->stats.blocks_live : 0;
    if (keep < AMC_REGION_MIN_FREE_BLOCKS) keep = AMC_REGION_MIN_FREE_BLOCKS;
    if (keep > AMC_REGION_MAX_FREE_BLOCKS) keep = AMC_REGION_MAX_FREE_BLOCKS;
    while (t->stats.blocks_free > keep) {
        AmcRegionBlock* x = t->free_blocks;
        t->free_blocks = x->next;
        t->stats.blocks_free--;
        AMC_REGION_ASAN_UNPOISON(AMC_REGION_BLOCK_DATA(x), x->size);
        GC_FREE(x);
        t->stats.blocks_trimmed++;
    }
}

/* ─── Public API ──────────────────────────────────── */

/* A fresh, empty region from the calling thread's pool. Its first block
 * is taken on the first allocation. Returns NULL only if the descriptor
 * cannot be allocated. */
static inline AmcRegion* amc_region_acquire(void) {
    AmcRegionThread* t = &amc_region_tls;
    AmcRegion* r = t->free_regions;
    if (r) {
        t->free_regions = r->next_free;
    } else {
        r = (AmcRegion*) GC_MALLOC_UNCOLLECTABLE(sizeof(AmcRegion));
        if (!r) return NULL;
        amc_region_register_thread_(t);
    }
    memset(r, 0, sizeof(*r));
    r->acquired = 1;
#ifdef AMC_REGION_DEBUG
    r->owner = (void*) t;
#endif
    t->stats.regions_acquired++;
    return r;
}

/* Make `r` the allocation target of AMC_ALLOC on this thread. Regions
 * nest: leave restores the region that was current at enter. */
static inline void amc_region_enter(AmcRegion* r) {
    AmcRegionThread* t = &amc_region_tls;
#ifdef AMC_REGION_DEBUG
    if (!r->acquired || r->entered || r->owner != (void*) t) __builtin_trap();
#endif
    r->parent = t->current;
    r->entered = 1;
    t->current = r;
}

static inline void amc_region_leave(AmcRegion* r) {
    AmcRegionThread* t = &amc_region_tls;
#ifdef AMC_REGION_DEBUG
    if (t->current != r || !r->entered) __builtin_trap();   /* unbalanced leave */
#endif
    t->current = r->parent;
    r->parent = NULL;
    r->entered = 0;
}

static AMC_REGION_NOINLINE void* amc_region_alloc_slow_(AmcRegion* r, size_t n);

/* Allocate `n` zeroed bytes in `r`, 16-byte aligned. NULL on overflow
 * or when the GC cannot provide a block. */
static inline void* amc_region_alloc(AmcRegion* r, size_t n) {
    size_t sz = amc_region_round_(n) + AMC_REGION_REDZONE;
    char* p = r->cur;
#ifdef AMC_REGION_DEBUG
    amc_region_tls.stats.allocs++;
    amc_region_tls.stats.bytes += n;
#endif
    if (AMC_REGION_LIKELY(sz >= n && sz <= (size_t) (r->end - p))) {
        r->cur = p + sz;
        AMC_REGION_ASAN_UNPOISON(p, n);
#ifdef AMC_REGION_DEBUG
        memset(p, 0, n);   /* pooled bytes are poisoned, not zero */
#endif
        return p;
    }
    return amc_region_alloc_slow_(r, n);
}

static AMC_REGION_NOINLINE void* amc_region_alloc_slow_(AmcRegion* r, size_t n) {
    AmcRegionThread* t = &amc_region_tls;
    size_t sz = amc_region_round_(n) + AMC_REGION_REDZONE;
    if (sz < n || n > ((size_t) -1) / 2) return NULL;   /* overflow */
    if (sz > AMC_REGION_LARGE_THRESHOLD) {
        size_t total = sizeof(AmcRegionBlock) + sz;
        AmcRegionBlock* b = (AmcRegionBlock*) GC_MALLOC_UNCOLLECTABLE(total);
        if (!b) return NULL;   /* zeroed by the GC */
        b->size = sz;
        b->used = sz;
        b->next = r->large;
        r->large = b;
        t->stats.large_blocks++;
        t->stats.large_live++;
        amc_region_register_thread_(t);
        AMC_REGION_ASAN_POISON(AMC_REGION_BLOCK_DATA(b) + n, sz - n);
        return AMC_REGION_BLOCK_DATA(b);
    }
    AmcRegionBlock* b = amc_region_block_get_(t);
    if (!b) return NULL;
    if (r->head) r->head->used = (size_t) (r->cur - AMC_REGION_BLOCK_DATA(r->head));
    b->next = r->head;
    r->head = b;
    r->nblocks++;
    char* p = AMC_REGION_BLOCK_DATA(b);
    r->cur = p + sz;
    r->end = p + b->size;
    AMC_REGION_ASAN_UNPOISON(p, n);
#ifdef AMC_REGION_DEBUG
    memset(p, 0, n);
#endif
    return p;
}

/* Scrub every block of `r` and give them back; keep the oldest standard
 * block when `keep_one` (amc_region_reset). */
static inline void amc_region_free_blocks_(AmcRegionThread* t, AmcRegion* r, int keep_one) {
    if (r->head) r->head->used = (size_t) (r->cur - AMC_REGION_BLOCK_DATA(r->head));
    AmcRegionBlock* b = r->head;
    AmcRegionBlock* kept = NULL;
    while (b) {
        AmcRegionBlock* next = b->next;
        amc_region_scrub_(AMC_REGION_BLOCK_DATA(b), b->used);
        b->used = 0;
        if (keep_one && next == NULL) kept = b;
        else amc_region_block_put_(t, b);
        b = next;
    }
    for (b = r->large; b; ) {
        AmcRegionBlock* next = b->next;
        AMC_REGION_ASAN_UNPOISON(AMC_REGION_BLOCK_DATA(b), b->size);
#ifdef AMC_REGION_DEBUG
        memset(AMC_REGION_BLOCK_DATA(b), AMC_REGION_POISON, b->size);
#endif
        GC_FREE(b);
        t->stats.large_live--;
        b = next;
    }
    r->large = NULL;
    if (kept) {
        kept->next = NULL;
        r->head = kept;
        r->nblocks = 1;
        r->cur = AMC_REGION_BLOCK_DATA(kept);
        r->end = r->cur + kept->size;
    } else {
        r->head = NULL;
        r->nblocks = 0;
        r->cur = r->end = NULL;
    }
}

/* Free everything allocated in `r` but keep the region (and one block)
 * for reuse: the per-iteration region of `@lifetime(.loop)`. */
static inline void amc_region_reset(AmcRegion* r) {
    amc_region_free_blocks_(&amc_region_tls, r, 1);
}

/* Free everything allocated in `r` and return the region to the pool.
 * Leaves it first if it is still the current region (exception path).
 * Must be called on the thread that acquired it. */
static inline void amc_region_release(AmcRegion* r) {
    AmcRegionThread* t = &amc_region_tls;
    if (!r) return;
#ifdef AMC_REGION_DEBUG
    if (!r->acquired || r->owner != (void*) t) __builtin_trap();
#endif
    if (r->entered && t->current == r) amc_region_leave(r);
    amc_region_free_blocks_(t, r, 0);
    r->acquired = 0;
    r->entered = 0;
    r->next_free = t->free_regions;
    t->free_regions = r;
    t->stats.regions_released++;
    /* High-water window: what the busiest moment of the last
     * AMC_REGION_TRIM_PERIOD releases needed stays pooled. */
    if (++t->window_releases >= AMC_REGION_TRIM_PERIOD) {
        t->window_releases = 0;
        t->peak_prev = t->peak_window;
        t->peak_window = t->stats.blocks_live;
    }
}

/* The calling thread's current region (NULL: AMC_ALLOC goes to the GC). */
static inline AmcRegion* amc_region_current_get(void) {
    return amc_region_tls.current;
}

/* Set the current region without enter/leave bookkeeping. For fiber
 * schedulers: save the current region of the fiber being suspended,
 * restore the one of the fiber being resumed. */
static inline void amc_region_current_set(AmcRegion* r) {
    amc_region_tls.current = r;
}

/* `persist(expr)`: allocations between begin and end go to the GC even
 * inside a region. Nests; pass end the value begin returned. */
static inline AmcRegion* amc_region_persist_begin(void) {
    AmcRegion* saved = amc_region_tls.current;
    amc_region_tls.current = NULL;
    return saved;
}

static inline void amc_region_persist_end(AmcRegion* saved) {
    amc_region_tls.current = saved;
}

/* Allocation for generated code: the current region if any, else the GC. */
static inline void* amc_alloc(size_t n) {
    AmcRegion* r = amc_region_tls.current;
    if (r) return amc_region_alloc(r, n);
    return GC_MALLOC(n);
}

/* Same for pointer-free data (strings, numbers). Region blocks are
 * scanned either way; outside a region this is GC_MALLOC_ATOMIC, which
 * does not zero memory. */
static inline void* amc_alloc_atomic(size_t n) {
    AmcRegion* r = amc_region_tls.current;
    if (r) return amc_region_alloc(r, n);
    return GC_MALLOC_ATOMIC(n);
}

#define AMC_ALLOC(n)        amc_alloc((size_t) (n))
#define AMC_ALLOC_ATOMIC(n) amc_alloc_atomic((size_t) (n))

/* True when `p` points into memory owned by `r` (debug and tests; linear
 * in the number of blocks). */
static inline int amc_region_owns(const AmcRegion* r, const void* p) {
    const char* c = (const char*) p;
    for (const AmcRegionBlock* b = r->head; b; b = b->next) {
        const char* d = AMC_REGION_BLOCK_DATA(b);
        if (c >= d && c < d + b->size) return 1;
    }
    for (const AmcRegionBlock* b = r->large; b; b = b->next) {
        const char* d = AMC_REGION_BLOCK_DATA(b);
        if (c >= d && c < d + b->size) return 1;
    }
    return 0;
}

static inline void amc_region_stats_get(AmcRegionStats* out) {
    *out = amc_region_tls.stats;
}

/* Give every pooled block back to the GC (memory pressure, tests). */
static inline void amc_region_trim(void) {
    AmcRegionThread* t = &amc_region_tls;
    AmcRegionBlock* b = t->free_blocks;
    while (b) {
        AmcRegionBlock* next = b->next;
        AMC_REGION_ASAN_UNPOISON(AMC_REGION_BLOCK_DATA(b), b->size);
        GC_FREE(b);
        t->stats.blocks_trimmed++;
        b = next;
    }
    t->free_blocks = NULL;
    t->stats.blocks_free = 0;
    t->peak_prev = t->peak_window = t->stats.blocks_live;
}

/* Free the calling thread's pool: pooled blocks and recycled region
 * descriptors. Regions still acquired are not touched. Runs
 * automatically at thread exit (POSIX); call it by hand on Windows. */
static inline void amc_region_thread_shutdown(void) {
    AmcRegionThread* t = &amc_region_tls;
    amc_region_trim();
    AmcRegion* r = t->free_regions;
    while (r) {
        AmcRegion* next = r->next_free;
        GC_FREE(r);
        r = next;
    }
    t->free_regions = NULL;
}

/* ─── Request region and nullable targets (phase 5) ─ */

/* A server framework that runs requests on fibers installs a provider:
 * a function that returns the region of the request the calling code
 * runs for (the request served by the current fiber, on this thread), or
 * NULL. It opens the region lazily, the first time it is asked, and
 * releases it once the response is fully written, after the handler has
 * returned. Generated code of an `@amm` file reads it once per call
 * (amc_region_request) and allocates there only the values the escape
 * check proved do not outlive that call; everything else stays on the
 * GC. With no provider, or outside a request, it is NULL: everything
 * goes to the GC. Shared by every unit: weak (selectany on Windows). */
typedef void* (*AmcRegionRequestFn)(void);
#if defined(_WIN32)
__attribute__((selectany)) AmcRegionRequestFn amc_region_request_fn = 0;
#else
__attribute__((weak)) AmcRegionRequestFn amc_region_request_fn;
#endif

/* Ready-made provider for a framework that serves one request at a time
 * per thread and marks it with amc_region_enter / amc_region_leave: the
 * request region is the thread's current region. */
static inline void* amc_region_request_current(void) {
    return (void*) amc_region_tls.current;
}

static inline AmcRegion* amc_region_request(void) {
    AmcRegionRequestFn f = amc_region_request_fn;
    return f ? (AmcRegion*) f() : (AmcRegion*) NULL;
}

/* Allocation in `r`, or on the GC when `r` is NULL (no request region,
 * or a region the runtime could not acquire) or the region is out of
 * memory. Zeroed either way. */
static inline void* amc_region_alloc_opt(AmcRegion* r, size_t n) {
    if (r) {
        void* p = amc_region_alloc(r, n);
        if (p) return p;
    }
    return GC_MALLOC(n);
}

#ifdef __cplusplus
}
#endif

#endif /* AMC_REGION_H */

/* ─── Generated-code helpers (phase 4) ────────────── */

/* Used by the C that amc generates for `@amm` files: allocation sites
 * that the escape check placed in a `region { }` call these with the
 * block's region. Same layout and contents as the GC versions in
 * _runtime.h / Amalgame_Collections.h; only the storage differs. A list
 * or map that grows later takes its new storage from the GC (the old
 * one stays in the region until release): GC memory referenced from a
 * region is kept alive by the collector, which scans region blocks.
 * Only compiled when the runtime header came first (generated code);
 * the standalone tests of this header do not need them. */
#if defined(CODE_RUNTIME_H) && !defined(AMC_REGION_RT_HELPERS_)
#define AMC_REGION_RT_HELPERS_
#ifdef __cplusplus
extern "C" {
#endif

static inline code_string amc_region_concat(AmcRegion* r, code_string a, code_string b) {
    if (!a) a = "";
    if (!b) b = "";
    size_t la = strlen(a), lb = strlen(b);
    char*  s  = (char*) amc_region_alloc(r, la + lb + 1);
    if (!s) return code_string_concat(a, b);   /* region out of memory: GC */
    memcpy(s, a, la);
    memcpy(s + la, b, lb + 1);
    return s;
}

static inline AmalgameList* amc_region_list_new(AmcRegion* r) {
    AmalgameList* l = (AmalgameList*) amc_region_alloc(r, sizeof(AmalgameList));
    void** d = (void**) amc_region_alloc(r, sizeof(void*) * 64);
    if (!l || !d) return AmalgameList_new();
    l->capacity = 64;
    l->size     = 0;
    l->data     = d;
    return l;
}

/* Same as the helpers above with a region that may be NULL (request
 * region, @lifetime regions): NULL means the GC (phase 5). */
static inline code_string amc_region_concat_opt(AmcRegion* r, code_string a, code_string b) {
    return r ? amc_region_concat(r, a, b) : code_string_concat(a, b);
}

static inline AmalgameList* amc_region_list_new_opt(AmcRegion* r) {
    return r ? amc_region_list_new(r) : AmalgameList_new();
}

#ifdef __cplusplus
}
#endif
#endif /* CODE_RUNTIME_H */

/* Map / Set helpers: once both the runtime and the collections headers
 * are there (amm_proto.h-style force-included builds include this header
 * first, then again from the generated code). */
#if defined(CODE_RUNTIME_H) && defined(AMALGAME_COLLECTIONS_H) && !defined(AMC_REGION_COLL_HELPERS_)
#define AMC_REGION_COLL_HELPERS_
#ifdef __cplusplus
extern "C" {
#endif
static inline AmalgameMap* amc_region_map_new(AmcRegion* r) {
    AmalgameMap* m = (AmalgameMap*) amc_region_alloc(r, sizeof(AmalgameMap));
    AmalgameMapEntry* e = (AmalgameMapEntry*) amc_region_alloc(r, sizeof(AmalgameMapEntry) * AMMAP_INITIAL_CAP);
    if (!m || !e) return AmalgameMap_new();
    m->capacity   = AMMAP_INITIAL_CAP;
    m->size       = 0;
    m->tombstones = 0;
    m->entries    = e;   /* zeroed by the region: every slot AMMAP_EMPTY */
    return m;
}

static inline AmalgameSet* amc_region_set_new(AmcRegion* r) {
    AmalgameSet* s = (AmalgameSet*) amc_region_alloc(r, sizeof(AmalgameSet));
    if (!s) return AmalgameSet_new();
    s->map = amc_region_map_new(r);
    return s;
}

static inline AmalgameMap* amc_region_map_new_opt(AmcRegion* r) {
    return r ? amc_region_map_new(r) : AmalgameMap_new();
}

static inline AmalgameSet* amc_region_set_new_opt(AmcRegion* r) {
    return r ? amc_region_set_new(r) : AmalgameSet_new();
}
#ifdef __cplusplus
}
#endif
#endif /* AMALGAME_COLLECTIONS_H */

