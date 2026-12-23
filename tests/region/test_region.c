/* Tests for runtime/amc_region.h (AMM phase 1). Run with tests/region/run.sh.
 *
 *   ./test_region          all tests
 *   ./test_region uaf      reads released region memory on purpose
 *   ./test_region overflow writes one byte past a region object on purpose
 *                          (the ASan build must report both; run.sh checks)
 *
 * Built four ways by run.sh: plain (-O2, real bdwgc), debug
 * (-DAMC_REGION_DEBUG + UBSan, real bdwgc), and ASan + UBSan with and
 * without AMC_REGION_DEBUG (calloc shim in tests/region/shim, GC-specific
 * tests skipped). */
#define GC_THREADS 1
#include "amc_region.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>

static int failures = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static int all_zero(const void* p, size_t n) {
    const unsigned char* c = (const unsigned char*) p;
    for (size_t i = 0; i < n; i++) if (c[i]) return 0;
    return 1;
}

/* ─── alignment, zeroing, sizes ─────────────────────── */
static void test_alignment(void) {
    AmcRegion* r = amc_region_acquire();
    CHECK(r != NULL);
    for (size_t n = 0; n < 300; n++) {
        unsigned char* p = (unsigned char*) amc_region_alloc(r, n);
        CHECK(p != NULL);
        CHECK(((uintptr_t) p % 16) == 0);
        CHECK(all_zero(p, n));
        memset(p, 0xAB, n);               /* must not overlap the next one */
        CHECK(amc_region_owns(r, p));
    }
    /* zero-size allocations are distinct */
    void* a = amc_region_alloc(r, 0);
    void* b = amc_region_alloc(r, 0);
    CHECK(a != b);
    /* overflow is refused, not wrapped */
    CHECK(amc_region_alloc(r, (size_t) -1) == NULL);
    CHECK(amc_region_alloc(r, (size_t) -8) == NULL);
    amc_region_release(r);
}

/* ─── big allocations ───────────────────────────────── */
static void test_large(void) {
    AmcRegionStats s0, s1;
    amc_region_stats_get(&s0);
    AmcRegion* r = amc_region_acquire();
    char* small1 = (char*) amc_region_alloc(r, 32);
    char* big = (char*) amc_region_alloc(r, 1 << 20);          /* 1 MiB */
    char* small2 = (char*) amc_region_alloc(r, 32);
    CHECK(big != NULL && ((uintptr_t) big % 16) == 0);
    CHECK(all_zero(big, 1 << 20));
    memset(big, 0x5A, 1 << 20);
    /* a large allocation does not waste the current block */
    CHECK(small2 == small1 + 32 + AMC_REGION_REDZONE);
    char* big2 = (char*) amc_region_alloc(r, AMC_REGION_BLOCK_SIZE * 3 + 5);
    CHECK(big2 != NULL);
    big2[AMC_REGION_BLOCK_SIZE * 3 + 4] = 1;
    CHECK(amc_region_owns(r, big) && amc_region_owns(r, big2 + 100));
    amc_region_stats_get(&s1);
    CHECK(s1.large_blocks - s0.large_blocks == 2);
    CHECK(s1.large_live == 2);
    amc_region_release(r);
    amc_region_stats_get(&s1);
    CHECK(s1.large_live == 0);
}

/* ─── many blocks, release, reuse ───────────────────── */
static void test_many_blocks_and_reuse(void) {
    AmcRegionStats s0, s1, s2;
    amc_region_trim();
    amc_region_stats_get(&s0);
    AmcRegion* r = amc_region_acquire();
    /* ~2 MiB of 100-byte objects: about 33 standard blocks */
    const int N = 20000;
    char** ptrs = (char**) malloc(sizeof(char*) * N);
    for (int i = 0; i < N; i++) {
        ptrs[i] = (char*) amc_region_alloc(r, 100);
        CHECK(ptrs[i] != NULL);
        memset(ptrs[i], (i & 0x7F) + 1, 100);
    }
    int intact = 1;
    for (int i = 0; i < N; i++)
        for (int k = 0; k < 100; k++)
            if (ptrs[i][k] != (char) ((i & 0x7F) + 1)) intact = 0;
    CHECK(intact);
    CHECK(r->nblocks >= 30);
    amc_region_stats_get(&s1);
    CHECK(s1.blocks_live - s0.blocks_live == r->nblocks);
    size_t used_blocks = r->nblocks;
    amc_region_release(r);
    amc_region_stats_get(&s2);
    CHECK(s2.blocks_live == s0.blocks_live);
    /* the busiest moment of this window was used_blocks: all kept */
    CHECK(s2.blocks_free == used_blocks || s2.blocks_free == AMC_REGION_MAX_FREE_BLOCKS);

    /* reuse: the same descriptor and pooled, zeroed blocks; no GC call */
    AmcRegion* r2 = amc_region_acquire();
    CHECK(r2 == r);
    for (int i = 0; i < N; i++) {
        char* p = (char*) amc_region_alloc(r2, 100);
        if (!all_zero(p, 100)) { CHECK(!"reused memory not zeroed"); break; }
    }
    AmcRegionStats s3;
    amc_region_stats_get(&s3);
    CHECK(s3.blocks_from_gc == s2.blocks_from_gc);
    amc_region_release(r2);
    free(ptrs);
}

/* ─── reset (per-iteration region) ──────────────────── */
static void test_reset(void) {
    AmcRegion* r = amc_region_acquire();
    for (int it = 0; it < 50; it++) {
        for (int i = 0; i < 2000; i++) {
            int* p = (int*) amc_region_alloc(r, 64);
            CHECK(p[0] == 0 && p[15] == 0);
            p[0] = it + 1; p[15] = i;
        }
        amc_region_reset(r);
        CHECK(r->nblocks == 1 && r->large == NULL);
    }
    amc_region_release(r);
}

/* ─── high-water trimming ───────────────────────────── */
static void test_high_water(void) {
    AmcRegionStats s;
    amc_region_trim();
    /* one spike of ~200 blocks, then a long quiet phase of 1-block regions */
    AmcRegion* r = amc_region_acquire();
    for (int i = 0; i < 200 * 1024; i++) amc_region_alloc(r, 60);
    amc_region_release(r);
    amc_region_stats_get(&s);
    CHECK(s.blocks_free > 100);                     /* kept right after the spike */
    for (int i = 0; i < 3 * AMC_REGION_TRIM_PERIOD; i++) {
        AmcRegion* q = amc_region_acquire();
        amc_region_alloc(q, 500);
        amc_region_release(q);
    }
    amc_region_stats_get(&s);
    CHECK(s.blocks_free <= AMC_REGION_MIN_FREE_BLOCKS + 1);   /* given back to the GC */
    CHECK(s.blocks_trimmed > 100);
}

/* ─── current region, nesting, AMC_ALLOC, persist ───── */
static void test_nested_and_persist(void) {
    CHECK(amc_region_current_get() == NULL);
    void* g0 = AMC_ALLOC(24);                        /* no region: GC */
    CHECK(g0 != NULL);

    AmcRegion* outer = amc_region_acquire();
    amc_region_enter(outer);
    CHECK(amc_region_current_get() == outer);
    void* a = AMC_ALLOC(40);
    void* a2 = AMC_ALLOC_ATOMIC(40);
    CHECK(amc_region_owns(outer, a) && amc_region_owns(outer, a2));

    AmcRegion* inner = amc_region_acquire();
    amc_region_enter(inner);
    void* b = AMC_ALLOC(40);
    CHECK(amc_region_owns(inner, b) && !amc_region_owns(outer, b));

    /* persist(...) inside the inner region: GC, then back to inner */
    AmcRegion* saved = amc_region_persist_begin();
    CHECK(amc_region_current_get() == NULL);
    void* p = AMC_ALLOC(40);
    AmcRegion* saved2 = amc_region_persist_begin();  /* nested persist */
    void* p2 = AMC_ALLOC_ATOMIC(16);
    amc_region_persist_end(saved2);
    amc_region_persist_end(saved);
    CHECK(saved == inner && amc_region_current_get() == inner);
    CHECK(!amc_region_owns(inner, p) && !amc_region_owns(outer, p));
    CHECK(!amc_region_owns(inner, p2) && !amc_region_owns(outer, p2));
#ifndef AMC_TEST_NO_GC
    CHECK(GC_base(p) == p);                          /* a real GC object */
#endif
    void* c = AMC_ALLOC(40);
    CHECK(amc_region_owns(inner, c));

    amc_region_leave(inner);
    CHECK(amc_region_current_get() == outer);
    amc_region_release(inner);
    void* d = AMC_ALLOC(40);
    CHECK(amc_region_owns(outer, d));
    CHECK(!amc_region_owns(outer, b));

    /* release of the current region leaves it first (exception path) */
    amc_region_release(outer);
    CHECK(amc_region_current_get() == NULL);
#ifdef AMC_TEST_NO_GC
    free(g0); free(p); free(p2);
#endif
}

/* ─── fiber switch: save / restore the current region ─ */
static void test_fiber_switch(void) {
    AmcRegion* fa = amc_region_acquire();
    AmcRegion* fb = amc_region_acquire();
    AmcRegion* saved_a = NULL, *saved_b = NULL;
    /* "fiber A" runs and enters its request region */
    amc_region_current_set(saved_a);
    amc_region_enter(fa);
    void* x = AMC_ALLOC(8);
    saved_a = amc_region_current_get(); amc_region_current_set(NULL);   /* A parks */
    amc_region_current_set(saved_b);                                    /* B resumes */
    CHECK(amc_region_current_get() == NULL);
    amc_region_enter(fb);
    void* y = AMC_ALLOC(8);
    saved_b = amc_region_current_get(); amc_region_current_set(NULL);   /* B parks */
    amc_region_current_set(saved_a);                                    /* A resumes */
    void* x2 = AMC_ALLOC(8);
    CHECK(amc_region_owns(fa, x) && amc_region_owns(fa, x2) && amc_region_owns(fb, y));
    amc_region_leave(fa); amc_region_release(fa);
    amc_region_current_set(saved_b);
    amc_region_leave(fb); amc_region_release(fb);
    CHECK(amc_region_current_get() == NULL);
}

/* ─── two translation units share one thread state ──── */
void* tu2_alloc(size_t n);
AmcRegion* tu2_current(void);
void* tu2_tls_address(void);

static void test_two_translation_units(void) {
    CHECK(tu2_tls_address() == (void*) &amc_region_tls);
    AmcRegion* r = amc_region_acquire();
    amc_region_enter(r);
    CHECK(tu2_current() == r);
    void* p = tu2_alloc(32);
    CHECK(amc_region_owns(r, p));
    amc_region_release(r);
    CHECK(tu2_current() == NULL);
}

/* ─── GC cohabitation ───────────────────────────────── */
#ifndef AMC_TEST_NO_GC
#define NOBJ 64
/* Disappearing links live in malloc'd memory, which Boehm does not scan,
 * so they never keep their objects alive. */
static void** links;

static __attribute__((noinline)) void fill_region(AmcRegion* r) {
    void** slots = (void**) amc_region_alloc(r, sizeof(void*) * NOBJ);
    for (int i = 0; i < NOBJ; i++) {
        void* o = GC_MALLOC(48);
        memset(o, 0x11, 48);
        slots[i] = o;                                /* only reference: the region */
        links[i] = o;
        GC_general_register_disappearing_link(&links[i], o);
    }
}

static __attribute__((noinline)) void wipe_stack(void) {
    volatile char buf[16384];
    memset((char*) buf, 0, sizeof buf);
}

static int count_alive(void) {
    int n = 0;
    for (int i = 0; i < NOBJ; i++) if (links[i]) n++;
    return n;
}

/* The region lives on its own thread. After the release the thread stays
 * alive, parked, with the released block still in its pool (allocated,
 * uncollectable, scanned): only the zeroing on release lets the objects
 * die. Running the fill on another thread also keeps stale copies of the
 * object pointers (registers, dead stack slots, scanned conservatively)
 * out of the main thread, so the result is deterministic. */
static pthread_mutex_t gc_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gc_cv = PTHREAD_COND_INITIALIZER;
static int gc_stage = 0;      /* 1: released, waiting; 2: main is done */
static size_t gc_pooled = 0;

static void* gc_thread(void* arg) {
    int* alive_before = (int*) arg;
    AmcRegion* r = amc_region_acquire();
    amc_region_alloc(r, 16);
    fill_region(r);
    wipe_stack();
    GC_gcollect(); GC_gcollect();
    *alive_before = count_alive();
    amc_region_release(r);                           /* zeroes the block */
    AmcRegionStats s;
    amc_region_stats_get(&s);
    gc_pooled = s.blocks_free;
    pthread_mutex_lock(&gc_mu);
    gc_stage = 1;
    pthread_cond_broadcast(&gc_cv);
    while (gc_stage != 2) pthread_cond_wait(&gc_cv, &gc_mu);
    pthread_mutex_unlock(&gc_mu);
    return NULL;
}

static void test_gc_cohabitation(void) {
    links = (void**) calloc(NOBJ, sizeof(void*));
    int alive_before = -1;
    pthread_t th;
    pthread_create(&th, NULL, gc_thread, &alive_before);
    pthread_mutex_lock(&gc_mu);
    while (gc_stage != 1) pthread_cond_wait(&gc_cv, &gc_mu);
    pthread_mutex_unlock(&gc_mu);
    CHECK(alive_before == NOBJ);                     /* kept alive by the region */
    CHECK(gc_pooled >= 1);                           /* the block is still allocated */
    int alive_after = NOBJ;
    for (int k = 0; k < 3 && alive_after > 0; k++) {
        wipe_stack();
        GC_gcollect();
        alive_after = count_alive();
    }
    pthread_mutex_lock(&gc_mu);
    gc_stage = 2;
    pthread_cond_broadcast(&gc_cv);
    pthread_mutex_unlock(&gc_mu);
    pthread_join(th, NULL);
    printf("  gc: %d/%d objects alive while referenced only from a region, %d after release\n",
           alive_before, NOBJ, alive_after);
    CHECK(alive_after == 0);
    for (int i = 0; i < NOBJ; i++) if (links[i]) GC_unregister_disappearing_link(&links[i]);
    free(links);
}
#endif

/* ─── threads: one pool per thread ──────────────────── */
typedef struct { int id; uintptr_t tls; uintptr_t lo, hi; size_t blocks; int ok; } ThreadResult;

static void* thread_main(void* arg) {
    ThreadResult* res = (ThreadResult*) arg;
    res->tls = (uintptr_t) &amc_region_tls;
    res->ok = 1;
    res->lo = UINTPTR_MAX; res->hi = 0;
    if (amc_region_current_get() != NULL) res->ok = 0;   /* not inherited */
    for (int round = 0; round < 200; round++) {
        AmcRegion* r = amc_region_acquire();
        amc_region_enter(r);
        for (int i = 0; i < 1000; i++) {
            unsigned char* p = (unsigned char*) AMC_ALLOC(8 + (i % 120));
            if (!all_zero(p, 8 + (i % 120))) res->ok = 0;
            memset(p, res->id, 8 + (i % 120));
            if ((uintptr_t) p < res->lo) res->lo = (uintptr_t) p;
            if ((uintptr_t) p > res->hi) res->hi = (uintptr_t) p;
        }
        amc_region_leave(r);
        amc_region_release(r);
    }
    AmcRegionStats s;
    amc_region_stats_get(&s);
    res->blocks = s.blocks_from_gc;
    if (s.regions_acquired != 200 || s.regions_released != 200 || s.blocks_live != 0) res->ok = 0;
    return NULL;   /* the pthread key destructor frees this thread's pool */
}

static void test_threads(void) {
    pthread_t th[2];
    ThreadResult res[2] = {{.id = 1}, {.id = 2}};
    AmcRegion* mine = amc_region_acquire();
    amc_region_enter(mine);                          /* must not leak into the threads */
    for (int i = 0; i < 2; i++) pthread_create(&th[i], NULL, thread_main, &res[i]);
    for (int i = 0; i < 2; i++) pthread_join(th[i], NULL);
    amc_region_release(mine);
    CHECK(res[0].ok && res[1].ok);
    CHECK(res[0].tls != res[1].tls && res[0].tls != (uintptr_t) &amc_region_tls);
    /* a 1000-allocation region (about 80 KB) fits in a few blocks and the
     * pool is reused across rounds: each pool stays small */
    size_t need = (size_t) 1000 * 144 / AMC_REGION_BLOCK_DATA_SIZE + 2;
    CHECK(res[0].blocks <= need && res[1].blocks <= need);
    printf("  threads: pool blocks from GC: %zu and %zu\n", res[0].blocks, res[1].blocks);
}

/* ─── debug mode: poison ────────────────────────────── */
#if defined(AMC_REGION_DEBUG) && !defined(AMC_REGION_ASAN)
static void test_debug_poison(void) {
    AmcRegionStats s0, s1;
    amc_region_stats_get(&s0);
    AmcRegion* r = amc_region_acquire();
    unsigned char* p = (unsigned char*) amc_region_alloc(r, 64);
    memset(p, 0x42, 64);
    amc_region_release(r);
    int poisoned = 1;
    for (int i = 0; i < 64; i++) if (p[i] != AMC_REGION_POISON) poisoned = 0;
    CHECK(poisoned);                                 /* block is pooled, still mapped */
    AmcRegion* r2 = amc_region_acquire();
    unsigned char* q = (unsigned char*) amc_region_alloc(r2, 64);
    CHECK(all_zero(q, 64));                          /* zeroed again on allocation */
    amc_region_release(r2);
    amc_region_stats_get(&s1);
    CHECK(s1.allocs - s0.allocs == 2 && s1.bytes - s0.bytes == 128);
}
#endif

static __attribute__((noinline)) int use_after_release(void) {
    AmcRegion* r = amc_region_acquire();
    volatile char* p = (volatile char*) amc_region_alloc(r, 32);
    p[0] = 7;
    amc_region_release(r);
    return p[0];                                     /* ASan: use-after-poison */
}

static __attribute__((noinline)) int overflow(void) {
    AmcRegion* r = amc_region_acquire();
    volatile char* p = (volatile char*) amc_region_alloc(r, 24);
    (void) amc_region_alloc(r, 24);
    p[24] = 1;                                       /* ASan: one byte past the object */
    return p[0];
}

int main(int argc, char** argv) {
    GC_INIT();
    if (argc > 1 && strcmp(argv[1], "uaf") == 0) return use_after_release();
    if (argc > 1 && strcmp(argv[1], "overflow") == 0) return overflow();
#define RUN(t) do { int f0 = failures; t(); printf("%-28s %s\n", #t, failures == f0 ? "ok" : "FAILED"); } while (0)
    RUN(test_alignment);
    RUN(test_large);
    RUN(test_many_blocks_and_reuse);
    RUN(test_reset);
    RUN(test_high_water);
    RUN(test_nested_and_persist);
    RUN(test_fiber_switch);
    RUN(test_two_translation_units);
#ifndef AMC_TEST_NO_GC
    RUN(test_gc_cohabitation);
#else
    printf("%-28s skipped (GC shim build)\n", "test_gc_cohabitation");
#endif
    RUN(test_threads);
#if defined(AMC_REGION_DEBUG) && !defined(AMC_REGION_ASAN)
    RUN(test_debug_poison);
#endif
    amc_region_thread_shutdown();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
