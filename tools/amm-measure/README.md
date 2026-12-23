# amm-measure — per-request allocation survival (AMM step 0)

Tools behind `docs/memory-management/amm-measure.md`. They measure, on a
server that uses bdwgc, which GC allocations of an HTTP request are dead
once the request is over (by allocation site), what keeps the others
alive, and how much CPU the collector costs.

| file | role |
|---|---|
| `allocsurv.c` | `LD_PRELOAD` library. Interposes `GC_malloc*` and `recv`/`send`. Two modes: `survive` (request-boundary survival tracking + holder analysis) and `time` (GC and allocator time under load). The method is in the header comment. |
| `reqloop.c` | Client: N requests strictly one at a time on one keep-alive connection (`read` = `GET /bench/note/:id`, `write` = `POST /api/notes` with a session cookie). |
| `run.sh` | Builds both, starts the server with one worker under the preload, drives it, and writes the report. |
| `report.py` | Turns a `survive` result file into markdown tables. Sites are resolved with `nm` and merged by 3-function chain. |
| `rss.sh` | RSS of the server under a long fixed-rate mixed load (80 % reads, 20 % writes), sampled every 10 s: the memory baseline for AMM phase 2. |
| `results/` | Reports of the 2026-12-23 step 0 run (v0.9.0 stack); `results/v0.9.2/` for the re-measure after the quick fixes, with the RSS samples. |

## Reproduce

Requirements: Linux, gcc, `libgc-dev` (bdwgc headers), python3, curl,
[wrk](https://github.com/wg/wrk) for the `time` mode, a built `refapp`
(the sprint's reference app), and a PostgreSQL database with its schema
and 10 000 notes (see `reset_db` in the sprint's `compare.sh`).

```bash
export PGHOST=127.0.0.1 PGPORT=5432 PGUSER=... PGPASSWORD=... PGDATABASE=refapp
export REFAPP_BIN=$HOME/refapp/refapp/refapp      # default
export OUT=$HOME/ammmeasure/out                    # default

tools/amm-measure/run.sh survive read     # -> $OUT/report_read.md
tools/amm-measure/run.sh survive write    # -> $OUT/report_write.md
tools/amm-measure/run.sh time read        # GC / allocator share of CPU under wrk -t4 -c128
tools/amm-measure/run.sh plain read       # same load without the preload (overhead check)
tools/amm-measure/rss.sh v092             # RSS under 10 min of mixed load -> $OUT/rss_v092.txt
```

Knobs (environment): `SKIP` (warm-up requests, 200), `MEASURE` (2000),
`AGE` (how many later boundaries survivors are followed, 16), `PORT`
(18099), `DURATION` (wrk seconds, 15), `ALLOCSURV_ANALYZE` (holder
analysis every N measured requests, 10), `ALLOCSURV_DEBUG=1` (prints the
unwound frames of the first analysis on the server's stderr).

A `survive` run of 2 224 requests takes 5–15 s. Each boundary runs three
full collections, and the holder analysis enumerates the whole heap. Do
not use timings from that mode.

## How it works (short)

- **Boundary**: the first `recv` returning data on the server-port socket
  after a `send` starts a new request. The previous one is closed first:
  three `GC_gcollect()` calls, with the dead part of the fiber stack
  (a `GC_MALLOC`'d block, scanned whole) wiped between the first and the
  second.
- **Liveness**: `GC_general_register_disappearing_link` on a slot in
  `mmap`'d memory, which is neither scanned nor a root. No raw object
  pointer is kept.
- **Holders**: the survivors are matched against words of the live fiber
  stack (attributed to frames with `_Unwind_GetCFA`), the writable data
  segments, and every reachable heap object
  (`GC_enumerate_reachable_objects_inner`, under the allocation lock).
  The holder's allocation site comes from a pointer → site map kept for
  all allocations since start.
- **Cost**: `GC_set_on_collection_event` (START → END) for collections,
  and `rdtsc` around each `GC_malloc*` call for the allocator, lazy
  sweeping included. Two `SIGUSR1` snapshots delimit the wrk window.

Limits: x86-64 Linux only (`rdtsc`, `backtrace`). One connection, one
request at a time. The server must call `recv`/`send` from libc (true for
amalgame-net-http over plain TCP; TLS goes through OpenSSL's `read`/`write`
and is not delimited).
