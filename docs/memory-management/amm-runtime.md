# AMM runtime — regions (`runtime/amc_region.h`)

Phase 1 of `amm-roadmap.md`: the runtime half of AMM, before any compiler
work. The header is **not included by anything yet**. `_runtime.h`, the
other runtime headers and the code generator are unchanged, so the C that
amc emits and the programs it builds are the same as before (spec §1 bis).
Phase 4 includes it from `@amm` code; phase 2 uses it by hand in the
Mosaic prototype.

Tests and micro-benchmark: `tests/region/run.sh [--bench]`.

## Model

A **region** is a chain of 16 KiB blocks (64 KiB until phase 4; 16 KiB
measured better in phase 2, `amm-measure.md` §7) with a bump pointer. Allocating
moves the pointer forward (16-byte alignment). Releasing the region zeroes
the bytes it used and gives its blocks back to the thread's **pool**, ready
for the next region. Steady state makes no system call and no GC
allocation: a request takes a descriptor and a block from the pool and
puts them back.

Allocations above 4 KiB (a quarter of a block) get a dedicated block,
freed at release, so a large object does not waste the rest of the
current block.

## API

| Call | Effect |
|---|---|
| `AmcRegion* amc_region_acquire(void)` | Empty region from the calling thread's pool. The first block is taken on the first allocation. |
| `void amc_region_enter(AmcRegion* r)` | `r` becomes the thread's current region. Nests: the previous current region is remembered. |
| `void amc_region_leave(AmcRegion* r)` | Restores the region that was current at `enter`. |
| `void amc_region_release(AmcRegion* r)` | Frees everything allocated in `r` (zeroes it, blocks back to the pool) and recycles `r`. Leaves `r` first if it is still current (exception path). Must run on the thread that acquired `r`. |
| `void amc_region_reset(AmcRegion* r)` | Frees everything allocated in `r` but keeps `r` and one block: the per-iteration region of `@lifetime(.loop)`. |
| `void* amc_region_alloc(AmcRegion* r, size_t n)` | `n` zeroed bytes in `r`, 16-byte aligned. `NULL` on size overflow or if the GC has no memory. |
| `AMC_ALLOC(n)` | Current region if there is one, else `GC_MALLOC(n)`. What generated `@amm` code will call. |
| `AMC_ALLOC_ATOMIC(n)` | Current region if there is one, else `GC_MALLOC_ATOMIC(n)` (pointer-free data). |
| `AmcRegion* amc_region_persist_begin(void)` / `void amc_region_persist_end(AmcRegion* saved)` | `persist(expr)`: between the two, `AMC_ALLOC` goes to the GC even inside a region. Nests; pass `end` what `begin` returned. |
| `AmcRegion* amc_region_current_get(void)` / `void amc_region_current_set(AmcRegion* r)` | Read / replace the current region with no bookkeeping. For fiber schedulers (below). |
| `int amc_region_owns(const AmcRegion* r, const void* p)` | Whether `p` is in `r`'s memory. Linear in the number of blocks; debug and tests. |
| `void amc_region_stats_get(AmcRegionStats* out)` | The calling thread's counters: regions acquired / released, blocks live / free / high-water / from the GC / trimmed, large blocks. Allocation and byte counts only with `AMC_REGION_DEBUG`. |
| `void amc_region_trim(void)` | Gives every pooled block back to the GC now. |
| `void amc_region_thread_shutdown(void)` | Frees the calling thread's pool. Runs by itself at thread exit on POSIX (a `pthread_key` destructor); call it by hand on Windows. |

The sequence generated code will use for a request or a block:

```c
AmcRegion* r = amc_region_acquire();
amc_region_enter(r);
/* ... AMC_ALLOC(...) ... */
amc_region_leave(r);
amc_region_release(r);         /* also on every exit path, like `defer` */
```

## Cohabitation with the GC

Spec §7.2, as implemented:

- **Blocks are `GC_MALLOC_UNCOLLECTABLE`.** The collector never frees
  them and scans them at every collection, so a GC object referenced only
  from a region stays alive. `test_gc_cohabitation` checks it: 64 GC
  objects referenced only from a region survive `GC_gcollect()`.
- **Released memory is zeroed before it goes back to the pool.** A pooled
  block is still allocated and still scanned, so without the zeroing an
  old pointer in it would keep its GC object alive. The same test checks
  that the 64 objects are collected once the region is released while its
  block is still pooled; with the zeroing removed, all 64 survive. Zeroing
  on release also means that bumped memory is already zero, so allocation
  never clears memory (GC_MALLOC semantics).
- **The other direction is not allowed:** a GC object must not point into
  a region, since the region's memory is reused after the release. The
  compiler's escape check (spec §6, phase 3) enforces it; the runtime does
  not and cannot.
- **`AMC_ALLOC_ATOMIC` in a region** uses the same scanned blocks. Only
  outside a region does it save scanning (`GC_MALLOC_ATOMIC`). A separate
  chain of `GC_MALLOC_ATOMIC_UNCOLLECTABLE` blocks would let the collector
  skip pointer-free region data; it is left for later, if phase 2 shows
  that scanning live region blocks matters.
- **Memory goes back to the GC.** The pool keeps the free blocks that the
  busiest moment of the current and previous windows of 1 024 releases
  needed (blocks in use + free), at least 4 and at most 256 (16 MiB). Any
  block beyond that is `GC_FREE`d as soon as a release returns it. After a
  burst the pool shrinks back within two windows (`test_high_water`), so
  the GC can reuse or unmap the memory.
- The region descriptors are also `GC_MALLOC_UNCOLLECTABLE` (64 bytes, 72 in debug builds,
  recycled through the pool).

## Threads

The current region and the pool are thread-local (`__thread`). Each
thread has its own pool, a new thread starts with no current region, and
nothing is shared, so there is no lock. A region must be released on the
thread that acquired it (`AMC_REGION_DEBUG` traps otherwise). Values in a
region must not be passed to another thread: AMM011, compiler side.

The thread-local state is declared `__attribute__((weak))` in the header,
so all the translation units of a program (the generated C and every
package object that includes it) share one copy, as amalgame-async does
for its scheduler. `test_two_translation_units` checks it. gcc reaches it
with the initial-exec model in an executable. On Windows the declaration
is a plain `__thread`, which is per translation unit: phase 4 must emit a
single definition there (or define `AMC_REGION_TLS`) before AMM can be
enabled on Windows.

## Fibers (amalgame-async)

A request region belongs to the request, that is to the fiber, not to the
thread: it must follow the fiber across every `await` / park. In
amalgame-async v0.4.1 (`runtime/Amalgame_Async.h`) every switch goes
through the scheduler: a fiber always yields to the scheduler context
(`_amasync_yield_to_main`) and the scheduler resumes the next fiber with
one `swapcontext` in `_amasync_scheduler_pump`. That loop is the single
place to hook, and phase 2 will add (to amalgame-async, not done in phase
1):

```c
/* AmalgameFiber gains:   void* amm_region;   (NULL at spawn) */

/* _amasync_scheduler_pump, around the resume of fiber f: */
void* sched_region = amc_region_current_get();   /* the scheduler's own, normally NULL */
amc_region_current_set(f->amm_region);
swapcontext(&_amasync_sched.main_ctx, &f->ctx);
f->amm_region = amc_region_current_get();        /* whatever f left current */
amc_region_current_set(sched_region);
```

With this, a fiber that parks inside `amc_region_enter` / `leave` finds
its region current again when it resumes, and the other fibers never
see it. Notes for phase 2:

- The hook needs `amc_region.h` (or two function pointers) in
  amalgame-async, guarded so that a build without AMM is unchanged.
- A `persist` block that parks keeps working: `persist_begin` sets the
  current region to `NULL`, the hook saves `NULL` for the fiber, and the
  saved region is on the fiber's own stack.
- Mosaic opens the request region in the connection fiber
  (`WebApp.serveConn`), around `dispatch` and the response write, and
  releases it before reading the next request on the keep-alive
  connection.
- A fiber that dies inside a region (`AMASYNC_DEAD`) must have released
  it: the generated code releases on every exit path, and the hook can
  assert that `f->amm_region` is `NULL` for a dead fiber in a debug build.
- All fibers of a scheduler run on one thread, so the region is released
  on the thread that acquired it.

`test_fiber_switch` simulates two fibers interleaving with
`amc_region_current_get/set`.

## Debug, ASan, UBSan

- `-DAMC_REGION_DEBUG`: released memory and new blocks are filled with
  `0xDD` (a `0xDDDD…` word is not a valid heap address, so it keeps no GC
  object alive), allocation zeroes the bytes it hands out, enter / leave
  / release are checked (`__builtin_trap` on misuse), and allocations and
  bytes are counted.
- AddressSanitizer builds (detected through `__SANITIZE_ADDRESS__`) keep
  the unused part of every block and all released memory poisoned, and
  leave a 16-byte poisoned gap after each allocation. A read of released
  region memory or one byte past an object is reported as
  `use-after-poison`; `run.sh` checks both.
- The ASan build replaces bdwgc with a `calloc` shim
  (`tests/region/shim/gc.h`, same idea as `tests/fuzz/gcshim`). The GC
  test runs in the plain and UBSan builds, with the real bdwgc.

## Tests

`tests/region/run.sh` builds `test_region.c` (+ a second translation
unit) four ways and runs it:

| build | GC | covers |
|---|---|---|
| plain, `-O2` | bdwgc | everything |
| `-DAMC_REGION_DEBUG`, UBSan | bdwgc | everything + poison and debug counters |
| ASan + UBSan | calloc shim | everything but the GC test |
| ASan + UBSan, `-DAMC_REGION_DEBUG` | calloc shim | same |

Plus two runs of the ASan build that must fail with `use-after-poison`:
a read of released region memory and a write one byte past an object.
Tests: alignment and zeroing for sizes 0–299, overflowing sizes, large
allocations (1 MiB and 192 KiB, dedicated blocks, the current block not
wasted), 20 000 allocations over ~33 blocks with release and reuse
(same descriptor, pooled zeroed blocks, no new GC block), `reset`, the
high-water trimming after a 200-block burst, nested regions,
`persist` (nested) inside a region, a simulated fiber switch, two
translation units sharing the thread state, the GC test above, and two
threads with their own pools (leak-checked by ASan through the
thread-exit destructor). Not wired into `run_all_tests.sh`, since
nothing uses the header yet.

## Micro-benchmark

`tests/region/run.sh --bench` (`bench_region.c`, `-O2`): rounds of K
allocations of 16–200 bytes (fixed pseudo-random mix, mean 108 B), first
word written, then everything freed. Region: `AMC_ALLOC` in an entered
region, then `amc_region_release` (zeroing included). GC: `GC_MALLOC`, the
pointers kept in a scanned array until the end of the round, collections
triggered by the allocator and counted in the allocation time; free-space
divisor 1, as Mosaic sets it. 20 million allocations per case, three
runs on 2026-12-23 (WSL2 Debian, 12 threads, gcc 14.2, bdwgc 8.2.8; the
machine was not idle: load ~2.5–3, another agent's server running).

| K (allocations / round) | other live GC data | GC ns / alloc | region ns / alloc | region release / round | region total ns / alloc | GC / region |
|---|---|---|---|---|---|---|
| 70 (one refapp request) | 0 | 18–26 | 1.2–1.9 | 44–77 ns | 1.8–3.0 | **8.6–11.5×** |
| 70 | 16 MiB | 44–48 | 1.2–1.4 | 43–56 ns | 1.8–2.2 | **21–25×** |
| 10 000 (batch, ~1 MiB) | 0 | 34–49 | 2.4–3.0 | 23–29 µs | 4.7–6.0 | **6–8×** |
| 10 000 | 16 MiB | 41–51 | 2.5–2.9 | 24–28 µs | 5.0–5.8 | **8.4–8.8×** |

"Total" is allocation plus the release spread over the round's
allocations. Reading:

- Allocation itself costs 1.2–3 ns (a thread-local load, a compare, a
  bump), 14–35× less than `GC_MALLOC` with its share of collections.
- Release is a `memset` of the bytes used (~45 GB/s here) plus returning
  the blocks: ~50 ns for a 7.5 KB request region, ~25 µs for 1 MiB. In
  the batch case it is half of the total, so the zeroing, not the bump,
  bounds the speed-up.
- The roadmap criterion (**≥ 10× for allocation + release**) is met for
  request-sized regions as soon as the GC has live data to mark, which a
  server always has (21–25×), borderline with an empty GC heap
  (8.6–11.5×, noisy), and **not met for 1 MiB batch regions** (6–9×).
  Zeroing at release cannot be skipped without giving up either
  `GC_MALLOC`'s zeroed-memory contract or the guarantee that pooled
  blocks keep no GC object alive. If batch regions matter, the next step
  would be a separate chain of `GC_MALLOC_ATOMIC_UNCOLLECTABLE` blocks
  for `AMC_ALLOC_ATOMIC`: pointer-free data is not scanned, so it needs
  no zeroing on release.
- The pool took 32 blocks (2 MiB) from the GC over the whole run, with a
  high-water mark of 18 blocks; 14 were given back by the trimming.
