# amm-proto — AMM phase 2 prototype (request regions in the reference server)

Tools behind `docs/memory-management/amm-measure.md` §7. They build the
reference server (`refapp`, Mosaic + net-http + PostgreSQL, one worker,
amalgame-async fibers) with **one memory region per HTTP request**, check
that it still answers correctly, and compare it with the normal GC build.
Nothing here is released or used by amc; the code generator, the runtime
headers and the packages' released versions are unchanged.

| file | role |
|---|---|
| `amm_proto.h` | Force-included (`gcc -include`) into every C file of the AMM build. Redirects `GC_MALLOC` / `GC_MALLOC_ATOMIC` (hence `code_alloc`) to the current region, makes `GC_REALLOC` / `GC_FREE` / `GC_STRDUP` / `GC_register_finalizer` region-aware, saves and restores the current region around `swapcontext` (fiber switches), and defines the request hooks `AMM_REQUEST_BEGIN/END` and `AMM_PERSIST_BEGIN/END`. The region is used only when `AMM_REGIONS=1`. `-DAMM_PROTO_QUARANTINE` turns it into an escape finder (below). |
| `build5.sh` | Phase 5 (`amm-phase5.md`): the reference server built by an amc of the `feature/amm` branch as is (`gc`), with `@amm` on its `main.am` (`amm`: request-region units, region given by the net-http provider of `feature/amm-proto`), and `ammd` (`amm` with `-DAMC_REGION_DEBUG`). No force-included header: only what the escape check proved safe goes to the region. Same `bench.sh` / `check.sh` / `battery.sh` with `W` set to its work dir. |
| `build7a.sh` | Phase 7a (`amm-phase7a-validation.md`): the reference server built as is (`gc`), with `@amm` and the phase 5 amc (`amm5`), and with `@amm` and the branch amc (`amm7`, region variants of the app's methods). Same `bench.sh` / `check.sh` / `battery.sh` with `W` set to its work dir. |
| `bench7a.am`, `bench7a.sh` | Phase 7a micro-benchmark: a request whose allocations are all in methods of the program (20 objects and their JSON through helper methods), built `gc` / `amm5` / `amm7`; GC collections, GC bytes per request, time. |
| `build7b.sh`, `contract_app_patch.sh`, `micro7b.c` | Phase 7b (`amm-phase7b.md`): `gc`, `amm`, and `ammc` / `ammcd`, the hand-written prototype of the request-lifetime contract (`build.sh` with `MOSAIC_DIR` = amalgame-web `feature/amm-proto`, whose dispatch suspends the request region around code that may keep a value, the net-http header whose provider hands the loop's region to `@amm` code, and `contract_app_patch.sh`, which edits the generated C as the compiler would under the contract; `AMM_FW_SUSPEND` / `AMM_FW_RESUME` / `AMM_FW_IN` in `amm_proto.h`). `micro7b.c`: cost of the region mechanism per request. |
| `build9.sh`, `phase9_app_patch.sh`, `series9.sh`, `median9.sh` | Phase 9 (`amm-phase9.md`): the phase 7b builds plus `ammcj` (json parse path in the request region), `ammcjp` (+ PostgreSQL result sets and argument lists in the region, `Query__amm` / `PoolQuery__amm` of amalgame-database-postgresql `feature/amm-proto`), `ammcjpd` (debug + counters) and `ammcjp4` (4 KiB region blocks, pool window of 8 192 releases). `phase9_app_patch.sh` edits the generated C as amc would with those region variants (`AMM_IN(r, e)` in `amm_proto.h`). `series9.sh`: alternated `bench.sh` runs with the build order rotated every round; `median9.sh`: medians per build, route and connection count. `bench.sh` takes `CONNS` (default 128), `check.sh` / `battery.sh` take `PORT`. |
| `build.sh` | `build.sh <variant> [gcc flags]`: a `gcc` wrapper first on `PATH`, a private copy of the amc tree (stdlib archive rebuilt through the wrapper, runtime single-char table patched to persist), a private package cache with the net-http and postgresql headers of their `feature/amm-proto` branches, then `amc build`. Output: `$W/<variant>/app/refapp` (`W=~/ammphase2`). |
| `battery.sh` | Functional sequence (all routes, error cases, keep-alive, pipelining), output without `Date`, for a diff against the GC build on a copy of the same database. |
| `check.sh` + `check.lua.in` | Mixed 80/20 wrk load where every response is validated (a read must return note N for id N, a write `{"id":n}`), with keep-alive and optional pipelining. |
| `symbolize.sh` | Resolves the frames printed by the quarantine build when request memory is used after its release. |
| `bench.sh` | One benchmark run (`wrk -t4 -c128`, 5 s warm-up, 15 s measured) with `GC_PRINT_STATS`: req/s, p50/p99, collections and their time in the window, CPU, GC heap, in-use heap, RSS; with `perf`, the share of samples per shared object. |
| `rss.sh` | RSS under 10 minutes of fixed-rate mixed load (same load as `tools/amm-measure/rss.sh`), several servers at once on different ports. |
| `results/` | Raw results: `phase5.txt`, `phase7a.txt`, `phase7b.txt`, `phase9.txt` (one file per phase), and of the 2026-12-23 runs: `bench.txt` (one RESULT line per run), `rss.txt` + `rss_samples_*.txt`, the validated loads (`wrk_amm*.txt`, CHECK lines) and the battery output with its diff against the GC build. |

The package side lives on unreleased branches, never merged:
`amalgame-net-http` `feature/amm-proto` (request hooks in the async
keep-alive loop) and `amalgame-database-postgresql` `feature/amm-proto`
(`persist` around the lazy opening of pool connections).

## Variants used in §7

```bash
build.sh amm                                    # regions, 64 KiB blocks
build.sh amm16 -DAMC_REGION_BLOCK_SIZE=16384    # regions, 16 KiB blocks
build.sh ammd  -DAMC_REGION_DEBUG -DAMM_PROTO_COUNT          # 0xDD poisoning + counters
build.sh ammq  -DAMM_PROTO_QUARANTINE -g -fno-omit-frame-pointer   # escape finder
```

The GC build is the same refapp built with the same amc and packages
without the wrapper (`$W/gc/app/refapp`).

## Quarantine (escape finder)

With `-DAMM_PROTO_QUARANTINE` each request region takes fresh pages from a
64 GiB reserved arena, registered as GC roots while the request runs.
At the end of the request the pages are dropped and set `PROT_NONE`, and
never reused. Any later read or write of request memory faults; the
SIGSEGV handler prints the address and a backtrace (`symbolize.sh`
resolves it). Unlike 0xDD poisoning, it catches the first access, even
one that would read plausible stale data, and it points at the reader.
It runs at ~11–13 k req/s on the reference server, so it can be used
under real load.
