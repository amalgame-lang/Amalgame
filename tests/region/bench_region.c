/* Micro-benchmark for runtime/amc_region.h (AMM phase 1).
 *
 * Each round allocates K objects of 16-200 bytes (fixed pseudo-random
 * mix, mean ~108 B) and writes their first word, then frees them all:
 *   region: AMC_ALLOC inside an entered region, then amc_region_release
 *           (which zeroes the used bytes and returns the blocks to the pool)
 *   gc:     GC_MALLOC, the pointers kept in a scanned array until the end of
 *           the round, then dropped; collections run when the allocator
 *           triggers them, so their cost is inside the allocation time
 * Scenarios: K = 70 (one request of the reference server) and K = 10 000
 * (a batch), each with 0 and 16 MiB of other live GC data, which is what
 * the collector has to mark at each collection.
 *
 * GC settings as on a Mosaic server: free-space divisor 1, one thread.
 * Usage: bench_region [total_allocs]   (default 20 000 000) */
#include "amc_region.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

static inline uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ull + (uint64_t) ts.tv_nsec;
}

#define NSIZES 4096
static size_t sizes[NSIZES];
static void** keep;                 /* GC_MALLOC'd: scanned, keeps a round alive */
static void* live_head;             /* background live data */
static volatile uintptr_t sink;

static void make_live(size_t mib) {
    live_head = NULL;
    size_t n = mib * 1024 * 1024 / 64;
    for (size_t i = 0; i < n; i++) {
        void** o = (void**) GC_MALLOC(64);
        o[0] = live_head;
        live_head = o;
    }
}

typedef struct { double alloc_ns, release_ns, total_ns; size_t gcs; } Result;

static uint64_t timer_overhead;

static Result run_region(size_t K, size_t total) {
    size_t rounds = total / K, si = 0;
    uint64_t ta = 0, tr = 0;
    uintptr_t acc = 0;
    for (size_t r = 0; r < rounds; r++) {
        AmcRegion* reg = amc_region_acquire();
        amc_region_enter(reg);
        uint64_t t0 = now_ns();
        for (size_t i = 0; i < K; i++) {
            void** p = (void**) AMC_ALLOC(sizes[si++ & (NSIZES - 1)]);
            p[0] = (void*) p;
            acc += (uintptr_t) p;
        }
        uint64_t t1 = now_ns();
        amc_region_leave(reg);
        amc_region_release(reg);
        uint64_t t2 = now_ns();
        ta += t1 - t0 - timer_overhead;
        tr += t2 - t1 - timer_overhead;
    }
    sink = acc;
    Result res = { (double) ta / (double) (rounds * K), (double) tr / (double) rounds,
                   (double) (ta + tr) / (double) (rounds * K), 0 };
    return res;
}

static Result run_gc(size_t K, size_t total) {
    size_t rounds = total / K, si = 0;
    uint64_t ta = 0, tr = 0;
    size_t gc0 = GC_get_gc_no();
    uintptr_t acc = 0;
    for (size_t r = 0; r < rounds; r++) {
        uint64_t t0 = now_ns();
        for (size_t i = 0; i < K; i++) {
            void** p = (void**) GC_MALLOC(sizes[si++ & (NSIZES - 1)]);
            p[0] = (void*) p;
            keep[i] = p;
            acc += (uintptr_t) p;
        }
        uint64_t t1 = now_ns();
        memset(keep, 0, K * sizeof(void*));          /* the round's objects become garbage */
        uint64_t t2 = now_ns();
        ta += t1 - t0 - timer_overhead;
        tr += t2 - t1 - timer_overhead;
    }
    sink = acc;
    Result res = { (double) ta / (double) (rounds * K), (double) tr / (double) rounds,
                   (double) (ta + tr) / (double) (rounds * K), GC_get_gc_no() - gc0 };
    return res;
}

int main(int argc, char** argv) {
    GC_INIT();
    GC_set_free_space_divisor(1);
    size_t total = argc > 1 ? (size_t) atol(argv[1]) : 20000000;
    uint32_t x = 12345;
    double mean = 0;
    for (int i = 0; i < NSIZES; i++) {
        x = x * 1664525u + 1013904223u;
        sizes[i] = 16 + (x >> 8) % 185;              /* 16..200 */
        mean += (double) sizes[i];
    }
    mean /= NSIZES;
    keep = (void**) GC_MALLOC(sizeof(void*) * 10000);
    uint64_t t0 = now_ns();
    for (int i = 0; i < 1000; i++) (void) now_ns();
    timer_overhead = (now_ns() - t0) / 1001;

    printf("allocations per run: %zu, sizes 16-200 B (mean %.0f B), timer overhead %llu ns (subtracted)\n",
           total, mean, (unsigned long long) timer_overhead);
    printf("| K (allocs/round) | live GC heap | GC ns/alloc | GC collections | region ns/alloc | region release ns/round | region total ns/alloc (incl. release) | speed-up (GC / region total) |\n");
    printf("|---|---|---|---|---|---|---|---|\n");
    size_t Ks[2] = { 70, 10000 };
    size_t lives[2] = { 0, 16 };
    for (int li = 0; li < 2; li++) {
        live_head = NULL;
        GC_gcollect();
        make_live(lives[li]);
        GC_gcollect();
        for (int ki = 0; ki < 2; ki++) {
            size_t K = Ks[ki];
            run_region(K, total / 10);               /* warm-up: pool, caches */
            run_gc(K, total / 10);
            Result g = run_gc(K, total);
            Result r = run_region(K, total);
            printf("| %zu | %zu MiB | %.1f | %zu | %.2f | %.0f | %.2f | %.1fx |\n",
                   K, lives[li], g.total_ns, g.gcs, r.alloc_ns, r.release_ns, r.total_ns,
                   g.total_ns / r.total_ns);
        }
    }
    AmcRegionStats s;
    amc_region_stats_get(&s);
    printf("region pool: %zu blocks from the GC, high-water %zu blocks, %zu trimmed\n",
           s.blocks_from_gc, s.blocks_high_water, s.blocks_trimmed);
    return 0;
}
