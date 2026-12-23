# AMM step 0 — do request allocations die with the request?

Measured 2026-12-23 on the reference server (`refapp`), as asked by
`amm-spec.md` §12: before building a per-request region, measure which
fraction of the GC allocations made while serving a request is dead once
the response is sent, and what escapes.

**Short answer.** Every allocation made while serving a request is dead
one request later, and none of them lives longer. Read in isolation,
Boehm sees 68 % (read route) / 78 % (write route) of the objects as dead
at the end of the request. The rest is not real escape: per request,
19 (read) / 23 (write) objects are kept only by stale words in an
uninitialised 4 KiB stack buffer (conservative noise). Only 3 / 9 objects
are referenced by longer-lived state, and they are overwritten at the next
request. **Semantically 95.7 % of the objects (99.6 % of the bytes) on the
read route and 93.9 % (98.8 %) on the write route belong to the request.**
A per-request region would capture almost everything, but today's GC cost
is small: 3 % of the CPU in collections, about 9–12 % of the CPU in the
allocator, collections included. The "~52 % of CPU in GC" figure in §12
is out of date.

**After the quick fixes (v0.9.2 stack, §6):** 100 % of the objects are
dead at the end of the request on both routes, 62 / 132 allocations per
request, 0.9 % / 3 % of the CPU in collections, and a flat RSS of
21.3 MB over 10 minutes of mixed load. That is the baseline for AMM
phase 2.

Tools and raw reports: `tools/amm-measure/` (see its README).

## 1. Setup

| | |
|---|---|
| Server | `refapp` (notes API on Mosaic + PostgreSQL), built 2026-12-22 with amc 0.9.0; net-http v0.33.0, web v0.43.0, async v0.4.1, postgresql v0.5.1 |
| Process | `REFAPP_WORKERS=1`: one process, one thread, connections served by fibers (amalgame-async, epoll) |
| GC | bdwgc 8.2.8 (Debian `libgc1`), free-space divisor 1 (Mosaic server default), no parallel marker |
| Read route | `GET /bench/note/:id`: one indexed `SELECT`, JSON response, no auth |
| Write route | `POST /api/notes`: signed session cookie, JSON body, one `INSERT … RETURNING` |
| Machine | WSL2 Debian, 12 threads, local PostgreSQL |

## 2. Method

`allocsurv.so` is loaded with `LD_PRELOAD`. It interposes `GC_malloc`,
`GC_malloc_atomic`, `GC_realloc` (the refapp only imports the first two)
and `recv` / `send`.

**Request boundaries.** The client (`reqloop`) sends requests strictly one
at a time on a single keep-alive connection and reads each response
completely (Content-Length) before sending the next one. A socket is an
HTTP connection when its local port is the server port; the libpq socket
is ignored. The first `recv` that returns data after a `send` on the HTTP
connection starts request k+1. Request k is closed just before that: at
this point the server is back in the connection loop, inside `recv`, and
the frames of request k's handler are gone. Allocations made after the
first `send` of request k are tagged "post-send". There were none: the
response is the last thing a request allocates.

**Lifetime tracking.** Every allocation of a measured request is recorded
as (site, size, request) in `mmap`'d memory. The GC does not scan that
memory. A disappearing link (`GC_general_register_disappearing_link`) is
registered on a slot of the record, and the GC clears the slot when the
object becomes unreachable. The table never stores a raw object pointer:
the pointer is kept complemented, for the holder analysis. The site is the
first three return addresses (`backtrace`), resolved with the binary's
symbol table and merged by function chain.

**At each boundary:**

1. `GC_gcollect()`, then count the dead objects (Boehm's raw view).
2. Wipe the unused part of the connection fiber's stack, then
   `GC_gcollect()` and count again. A fiber stack is a 64 KiB `GC_MALLOC`
   block, and Boehm scans it whole, including the popped frames below the
   stack pointer.
3. `GC_gcollect()` a third time and count again, as a stability check.
4. Every 10th measured request, run a holder analysis on the objects
   still alive. It scans the live part of the fiber stack (each hit is
   attributed to a frame with the unwinder's CFAs), the writable data
   segments, and every reachable heap object
   (`GC_enumerate_reachable_objects_inner`). Each survivor gets its
   holders: a heap object outside the request (reported with its own
   allocation site, which is tracked from process start), the stack,
   static data, or other survivors of the same request. A transitive
   closure then sorts the survivors into "rooted in a heap/static holder",
   "rooted only in stack words" and "rooted in nothing scanned".
5. Re-check the survivors of earlier requests at every boundary: dead at
   k+1, dead within 16 requests, or still alive after 16 (long-lived).

The run is 200 warm-up requests, then 2 000 measured requests, then 24
more requests to age the last survivors. The end-of-request totals are exact integers per
request and came out identical in every run.

**Cost side.** In `ALLOCSURV_MODE=time` no tracking is done. The tool
times every collection (`GC_set_on_collection_event`, START → END) and
the cycles spent inside `GC_malloc*` (`rdtsc`). That includes the
allocation fast path, Boehm's lazy sweeping and the collections triggered
from the allocator. The load is `wrk -t4 -c128`: 5 s of warm-up, then a
15 s window delimited by two snapshots (`SIGUSR1`). The window ran after
the fuzzing campaigns had finished, on an idle machine (load < 3 on 12
threads). The preload costs about 5 % of throughput on the read route
(24 469 req/s against 25 718 without it) and nothing measurable on the
write route.

## 3. Results

### 3.1 Survival at the end of the request

| | read | write |
|---|---|---|
| GC allocations / request | **69.0** | **148.0** |
| bytes / request | 3 571 | 12 956 |
| dead at GC #1 (raw Boehm view), objects / bytes | 67.9 % / 63.7 % | 78.1 % / 87.9 % |
| + after wiping the dead part of the fiber stack | +0.2 % / +1.0 % | +0.3 % / +1.3 % |
| + at GC #3 | 0 / 0 | 0 / 0 |
| **dead at end of request (Boehm, conservative)** | **68.1 % / 64.7 %** | **78.4 % / 89.2 %** |
| survivors dead at the next boundary (k+1) | 31.9 % / 35.3 % | 21.6 % / 10.8 % |
| survivors dead later (k+2 … k+16) | 0 | 0 |
| alive after 16 requests (caches, pools, leaks) | **0** | **0** |

### 3.2 Survivors by root (holder analysis, 200 requests per route)

| rooted in | read: objects/req (share of allocs) | read: bytes/req | write: objects/req (share) | write: bytes/req |
|---|---|---|---|---|
| a heap object outside the request (**true escape**) | 3 (4.3 %) | 16 (0.4 %) | 9 (6.1 %) | 157 (1.2 %) |
| only stale stack words (conservative noise) | 19 (27.5 %) | 1 244 (34.8 %) | 23 (15.5 %) | 1 241 (9.6 %) |
| nothing scanned (registers, other roots) | 0 | 0 | 0 | 0 |

**Semantically dead at end of request: 95.7 % of the objects / 99.6 %
of the bytes (read), 93.9 % / 98.8 % (write).**

### 3.3 Top allocation sites

Read route (all 19 sites, merged by function chain; "surv" = still alive
at the boundary, all of them die at k+1):

| allocs/req | bytes/req | dead at end | surv | site (allocating fn ← caller ← caller) |
|---|---|---|---|---|
| 11 | 153 | 91 % | 1 | `Database_PostgreSQL_Query ← Store_BenchNote ← lam_8_fn` |
| 7 | 392 | 100 % | 0 | `Web_WebContext_new ← WebApp_dispatch ← WebApp_Handle` |
| 7 | 314 | 86 % | 1 | `Store_NoteJson ← lam_8_fn ← WebApp_dispatch` |
| 5 | 640 | 0 % | 5 | `HttpRequest_new ← HttpRequest_FromH1Conn ← WebApp_serveConn` |
| 5 | 368 | 0 % | 5 | `HttpResponse_new ← lam_8_fn ← WebApp_dispatch` |
| 5 | 45 | 20 % | 4 | `amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← fiber entry` |
| 4 | 224 | 100 % | 0 | `Web_Session_new ← WebApp_dispatch ← WebApp_Handle` |
| 4 | 8 | 75 % | 1 | `HttpResponse_Header ← applyResponseMiddlewares ← WebApp_Handle` |
| 3 | 136 | 100 % | 0 | `Web_Router_Match ← WebApp_dispatch ← WebApp_Handle` |
| 3 | 16 | 100 % | 0 | `String_Substring ← Route_SplitPath ← Router_Match` |
| 3 | 6 | 100 % | 0 | `Json_EscapeString ← Store_NoteJson ← lam_8_fn` |
| 2 | 528 | 100 % | 0 | `SignedCookieSessionStore_SerializeData ← SaveSession ← WebApp_dispatch` |
| 2 | 528 | 100 % | 0 | `Store_BenchNote ← lam_8_fn ← WebApp_dispatch` |
| 2 | 80 | 100 % | 0 | `Route_SplitPath ← Router_Match ← WebApp_dispatch` |
| 2 | 20 | 0 % | 2 | `AmalgameMap_set ← HttpResponse_Header ← applyResponseMiddlewares` |
| 1 | 93 | 0 % | 1 | `amalgame_nh_header_block ← HttpResponse_WriteToH1Conn ← lam_6_fn` |
| 1 | 13 | 0 % | 1 | `AmalgameMap_set ← HttpResponse_Json ← WebApp_dispatch` |
| 1 | 5 | 0 % | 1 | `AmalgameMap_set ← HttpRequest_FromH1Conn ← WebApp_serveConn` |
| 1 | 3 | 100 % | 0 | `AmalgameMap_set ← Router_Match ← WebApp_dispatch` |

Write route, top 12 of 31 sites (full table in
`tools/amm-measure/results/report_write.md`):

| allocs/req | bytes/req | dead at end | surv | site |
|---|---|---|---|---|
| 28 | 338 | 100 % | 0 | `JsonParser_ParseString ← JsonParser_ParseValue ← JsonParser_ParseTopLevel` |
| 14 | 3 280 | 100 % | 0 | `JsonValue_new ← JsonParser_ParseString ← JsonParser_ParseValue` |
| 12 | 217 | 8 % | 11 | `amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← fiber entry` |
| 7 | 1 640 | 100 % | 0 | `JsonValue_new ← Json_Parse ← Api_Field` |
| 7 | 1 640 | 100 % | 0 | `JsonValue_new ← JsonParser_ParseValue ← JsonParser_ParseTopLevel` |
| 7 | 392 | 100 % | 0 | `Web_WebContext_new ← WebApp_dispatch ← WebApp_Handle` |
| 7 | 59 | 86 % | 1 | `Database_PostgreSQL_Query ← Store_CreateNote ← lam_4_fn` |
| 5 | 640 | 0 % | 5 | `HttpRequest_new ← HttpRequest_FromH1Conn ← WebApp_serveConn` |
| 5 | 543 | 100 % | 0 | `SignedCookieSessionStore_SerializeData ← SaveSession ← WebApp_dispatch` |
| 5 | 368 | 0 % | 5 | `HttpResponse_new ← lam_4_fn ← WebApp_dispatch` |
| 4 | 1 056 | 100 % | 0 | `JsonParser_ParseValue ← JsonParser_ParseTopLevel ← Json_Parse` |
| 4 | 258 | 100 % | 0 | `HttpRequest_Cookie ← SignedCookieSessionStore_LoadSession ← WebApp_dispatch` |

JSON parsing of the one-field body (`Api.Field`) accounts for about 70 of
the 148 allocations and 8 KB of the 13 KB of the write route.

### 3.4 What escapes, and why

All survivors die at the next boundary. Three causes:

| survivors / req (read · write) | holder | what it is | design input |
|---|---|---|---|
| 19 · 23, with their sub-objects | stale words in the frame of `amalgame_h1_parse_request` (all 18 stack hits per request are in this frame) | `HttpRequest`, `HttpResponse`, their header maps, the response header block, the JSON body. `parse_request` puts an **uninitialised 4 KiB `sbuf`** on the stack, exactly where the previous request's handler frames were, so it still holds pointers to the previous request's graph. Conservative noise: nothing in the code reads these words. | No effect on a region (it frees by scope, not by reachability). For today's GC, each idle keep-alive connection pins its last request (~1.2 KB, 20–30 objects) until the next request arrives. Zeroing or shrinking the stale part of `sbuf` would release it. |
| 2 · 8 | the connection object `AmalgameH1Conn` (allocated by `amalgame_h1_async_accept_fn`) | the request's header name/value strings in `c->headers[i]`. `Amalgame_Net_Http_H1Conn_ResetForReuse` sets `header_count = 0` but does not clear the `headers[]` pointers (read: `Host`; write: 4 headers). | Request data stored in a **connection-lifetime** object: with regions, AMM003 (or a dangling pointer, since this is C runtime code). Fix in net-http: clear `headers[]` in `ResetForReuse`, or keep the parsed headers in the request's region and treat the conn struct as `@lifetime(conn)`. |
| 1 · 1 | the pooled PostgreSQL connection (`Database_PostgreSQL_Acquire`) | `db->last_error = _ampg_err_dup("")`: every successful query allocates an empty string and stores it in the pooled connection. | A **pool-lifetime** object (`.app`) keeps a pointer to per-request data, which is AMM003 under the spec. Fix: a static `""` (no allocation at all), or allocate the error string in the pool's lifetime only on error. |

Nothing survives more than one request: no cache, no lazily built static,
no pool growth and no leak was seen in steady state on these two routes.
Warm-up allocations (route table, pool, statics) were excluded by design.
They are the `.app` objects the spec already keeps in the GC.

### 3.5 Noise and uncertainty

- **Determinism.** The end-of-request totals, the survivor fates and the
  holder classes are identical in every run (exact integers per request),
  so sampling noise is nil. Only the split between GC #1 and "after wipe"
  varies between runs, by less than 1 point (0.2–0.8 %).
- **Stale words below the stack pointer.** These are the popped frames of
  the fiber stack. They hide only 0.2–0.8 % of the objects (1.0–1.6 % of
  the bytes) when they are not wiped.
- **Stale words inside live frames.** This is the large effect: 27.5 %
  (read) / 15.5 % (write) of the objects. The holder analysis attributes
  it precisely, so it is not uncertainty in the conclusion, only in the
  raw Boehm number.
- **Repeated collections.** GC #3 never finds anything GC #2 missed, so
  the collections are stable.
- **Interior pointers.** A false reference from a random integer or byte
  pattern would count as a survivor and could only *lower* the dead
  fraction. The "nothing scanned" category is 0 and every heap holder is
  explained, so no false retention went unexplained in the measured
  window.
- **Site attribution.** Sites are three-function chains. `static inline`
  helpers are merged into their callers, and one row can cover several
  call sites in the same function (e.g. the 11 allocations of
  `Database_PostgreSQL_Query` come from several lines). The holder
  `amalgame_h1_async_accept_fn ← fiber entry ← [libc]__strtof128_nan`:
  the last frame is glibc's `makecontext` trampoline, resolved to the
  nearest exported symbol.
- **Scope.** One connection, one request at a time. With many
  concurrent connections, each connection's region would be independent.
  Nothing here suggests that cross-request sharing appears under
  concurrency, but this run does not test it.

## 4. Cost today (GC share of CPU)

`wrk -t4 -c128 -d15s`, one worker, idle machine:

| | read | write |
|---|---|---|
| throughput (with preload / without) | 24 469 / 25 718 req/s | 4 617 / 4 617 req/s |
| server CPU in the 15 s window | 15.0 s (one core saturated) | 4.5 s (PostgreSQL-bound, server ~30 % busy) |
| collections | 245 (1.9 ms each) | 44 (2.7 ms each) |
| **time in collections / server CPU** | **3.1 %** | **2.7 %** |
| time inside `GC_malloc*` (fast path + lazy sweep + collections) / server CPU | 8.7 % (incl. ~1 % of `rdtsc` overhead) | 11.8 % |
| heap size at the end | 17 MB | 36 MB |

Under the current configuration (net-http v0.33 4 KiB stack buffer,
Mosaic free-space divisor 1), the collector costs about 3 % of the
server's CPU, and allocation plus collection about 9–12 %. The "~52 %"
row of `amm-spec.md` §12 dates from before those changes and should be
replaced by these numbers. Its "< 10 % GC" target is already met for
collections.

## 5. Conclusion

- **A per-request region would capture almost everything:** 95.7 % (read)
  / 93.9 % (write) of the objects and ≥ 98.8 % of the bytes are dead at
  the end of the request, and 100 % are dead by the next request. The
  §12 threshold (> 90 %) is met **semantically**. Boehm's raw view
  (68 % / 78 %) misses it only because of stale stack words.
- **What escapes is exactly the case the spec's safety rule (§3.2) has to
  catch:** request data stored in a longer-lived object, either the
  connection (`AmalgameH1Conn.headers[]`, `@lifetime(conn)`) or the
  pool (`PgConn.last_error`, `.app`). Both are small runtime fixes (clear
  on reuse; no allocation for `""`). No escape needs `persist(...)` on
  these routes.
- **The win is mostly not CPU on this server.** The allocator plus the
  GC take ~9–12 % of the CPU, so a region would save at most that, minus
  the region's own cost. What a region would buy is predictability: no
  collection pauses (1.9–2.7 ms each today, 245 in 15 s), a flat RSS, and
  no dependence on conservative scanning. The read route shows the
  remaining CPU is elsewhere (routing, session encode, JSON, PostgreSQL
  client).
- **Cheap wins visible in the data, independent of AMM:**
  - The read route allocates a session and serialises the signed cookie
    (6 allocations, ~750 B) on a route that never uses a session.
  - The write route spends ~70 allocations parsing a one-field JSON body.
  - Clearing `headers[]` on reuse, a static `""` for `last_error`, and
    zeroing the stale part of `sbuf` would drop the per-connection
    retention to zero.

Recommendation for §12: the step-0 gate passes on survival (> 90 %
semantically). Set the CPU target relative to the 3 % (collections) /
~10 % (allocator) baseline measured here, not to ~52 %. Bring the three
runtime fixes above into the plan as the first concrete inputs to
`@lifetime(conn)` and the AMM003 checks on runtime/library code.

## 6. Re-measure after the quick fixes (v0.9.2 stack)

Measured 2026-12-23, same method, same tools, same machine, to set the
baseline that AMM phase 2 has to beat. The step 0 runtime fixes (§3.4,
§5) are now released:

| | step 0 (§1) | re-measure |
|---|---|---|
| amc | 0.9.0 | 0.9.2 (develop `47fca81`): the JSON parser no longer allocates one string per character |
| net-http | v0.33.0 | **v0.34.2**: `ResetForReuse` clears the header pointers, the parser's stack buffer is zeroed |
| postgresql | v0.5.1 | **v0.5.2**: no allocation for an empty error string |
| web | v0.43.0 | v0.43.1 **+ PR #45** (`perf/lazy-session`, `a2d7a51`): the session is loaded and saved only when a handler uses it. **The PR was not merged at the time of measurement.** |
| async, tls, crypto… | v0.4.1, v0.3.6… | v0.4.1, v0.3.7 (pulled by web) |

The refapp source is unchanged; it was rebuilt in a separate directory
against that stack, with its own package cache (`AMALGAME_PACKAGES_DIR`)
and its own database (same schema, 10 000 notes). Timings come from
interleaved runs of the old binary (the step 0 build) and the new one in
the same session, on the same database: old, new, old, new, 15 s each.
The machine was not fully idle: during the timed runs the 1-minute load
was 2.8–5.4 on 12 threads, mostly wrk and the server itself, and another
agent's server was running during the micro-benchmark. Throughput varies
by about ±7 % between identical runs.

### 6.1 Before / after

| | read: before → after | write: before → after |
|---|---|---|
| GC allocations / request | 69 → **62** | 148 → **132** |
| bytes / request | 3 571 → **2 910** | 12 956 → **15 488** |
| dead at end of request, raw Boehm view (GC #1) | 67.9 % → **99.4 %** objects | 78.1 % → **99.2 %** |
| dead at end of request, after wiping the dead part of the fiber stack | 68.1 % → **100 %** objects / **100 %** bytes | 78.4 % → **100 %** / **100 %** |
| dead at end of request, semantic (holder analysis) | 95.7 % → **100 %** | 93.9 % → **100 %** |
| survivors / request (true escape + stale stack words) | 3 + 19 → **0 + 0** | 9 + 23 → **0 + 0** |
| time in collections / server CPU (wrk -t4 -c128) | 3.0 % → **0.9 %** | 2.8 % → **3.2 %** |
| time in `GC_malloc*` (incl. collections) / server CPU | 8.3 % → **6.3 %** | 11.8 % → **12.2 %** |
| collections in 15 s, mean pause | 214, 2.1 ms → **63, 2.2 ms** | 46, 3.0 ms → **56, 2.9 ms** |
| GC heap at the end of the window | 17 MB → **30 MB** | 32–34 MB → **34 MB** |
| throughput, no preload (mean of 2) | 22 830 → **21 300 req/s** | 3 950 → **4 380 req/s** |
| p99 latency, no preload (mean of 2) | 11.1 → **10.0 ms** | 54.5 → **46.3 ms** |
| RSS, 10 min mixed load (below) | **16.9 MB, flat** → **21.3 MB, flat** | (same run) |

"Before" in the timing rows is the old binary measured in this session
(it matches §4 within noise: 3.1 % / 2.7 % of the CPU in collections).
Allocation and survival rows are exact and identical in every run.

**Survival.** Nothing survives the end of a request any more, on either
route: Boehm's own first collection already finds 99.2–99.4 % of the
objects dead, and the remaining 0.6–0.8 % are the popped frames below
the fiber's stack pointer (§3.5), which a region does not care about. The
three causes of §3.4 are gone: zeroing `sbuf` removed the stale-stack
retention, `ResetForReuse` the connection's header pointers, and the
static `""` the pool's error string.

**Allocations.** The read route lost the 6 session allocations (lazy
session: the route never uses it) and 2 of the 11
`Database_PostgreSQL_Query` allocations (the empty error string), and
gained one 96-byte object in `WebApp_dispatch` (the deferred session).
The write route went from 148 to 132 allocations: the JSON
parser's per-character strings are gone (`JsonParser_ParseString`: 28
allocations of ~12 B → 6 of ~180 B). Its bytes went up, from 13.0 to
15.5 KB, because the parser's string buffers are now sized up front;
the 35 `JsonValue` objects (8.2 KB) are unchanged. The write route uses
the session, so it still decodes and re-serialises the signed cookie
(`SignedCookieSessionStore` Decode / Serialize: ~23 allocations, ~2.2 KB).

**Cost.** On the read route the collector's share fell from 3 % to
0.9 % of the CPU: 3.4× fewer collections, as the heap stays larger
(30 MB instead of 17 MB under 128 connections). The write route did not
change (≈ 3 % in collections, 12 % in the allocator). Throughput and p99
did not move beyond the run-to-run noise: the GC was never the
bottleneck at these rates, as §5 concluded.

### 6.2 RSS under a long load

`tools/amm-measure/rss.sh`: one worker, `wrk -t2 -c20` with a 10 ms delay
per connection between requests (≈ 1 800 req/s), 80 % `GET
/bench/note/:id`, 20 % `POST /api/notes` with a session cookie, 10
minutes. VmRSS sampled every 10 s, then 30 s after the load stopped.
Samples in `tools/amm-measure/results/v0.9.2/`.

| | v0.9.0 stack (step 0 build) | v0.9.2 stack |
|---|---|---|
| requests in 10 min | 1 068 260 (1 780 req/s) | 1 100 052 (~1 830 req/s) |
| RSS at start (idle) | 12.2 MB | 12.2 MB |
| RSS from t = 10 s to t = 600 s | **16 880 kB at every sample** | **21 280 kB at every sample** (one sample at 21 012 kB) |
| RSS 30 s after the load stopped | 16.9 MB | 21.3 MB |
| p99 (2-minute rerun, same rate) | 3.0 ms | 3.1 ms |

- **RSS does not grow.** On both stacks it reaches its plateau within
  the first 10 s and stays exactly there for 10 minutes and 1.1 million
  requests. Boehm keeps its heap, but at a fixed load the heap stops
  growing once it is large enough. The "RSS grows" line of spec §12 is
  not what happens on this server; what remains true is that the memory
  is not returned after a peak (the idle sample equals the loaded one).
- **The v0.9.2 stack sits 4.4 MB higher** (21.3 vs 16.9 MB), and its GC
  heap under 128 connections is 30 MB instead of 17 MB. This is not
  explained by the request allocations, which went down. Cause: see
  §6.4 (Boehm's heap sizing, switched by the lazy session; not a
  per-connection cost).
- In the 10-minute runs, p99 was 3.7 ms (new) and 61 ms (old). A
  2-minute rerun of both at the same rate gave 3.0 and 3.1 ms, so the
  61 ms is a transient of that run, not a property of the old stack.
  wrk also reported 14.7 minutes of elapsed time for the new stack's
  10-minute run (its per-thread rate, 2 × 0.92 k req/s, gives the
  ~1 830 req/s above); the RSS samples cover the 600 s of load.

**Baseline for phase 2:** 21.3 MB of flat RSS at ~1 800 req/s, one
worker, on the v0.9.2 stack.

### 6.3 What the GC still costs

- **Collections: 0.9 % (read) / 3 % (write) of the CPU**, pauses of
  2–3 ms, about 4 collections per second under full load. Whole
  `GC_malloc*` path: 6 % / 12 %.
- The largest remaining allocation sources, all dead at the end of the
  request: on the write route, JSON parsing of the one-field body (35
  `JsonValue` objects, 8.2 KB, plus 6 string buffers, 1.1 KB) and the
  signed-cookie session decode / serialise (~23 allocations); on both
  routes, the per-request framework objects (`WebContext` 7, request 5,
  response 5, router 6, header maps), and the PostgreSQL result (5–9).
- What a request region would remove: all of it (100 % dead at the end
  of the request). What it would gain: the 6–12 % of the CPU spent in
  the allocator and the collector, minus the region's own cost (phase 1
  micro-benchmark: ~2 ns per allocation, release included), and no
  collection pauses on the request path. Throughput is not limited by
  the GC on these routes.

### 6.4 D'où viennent les 4,4 Mo de plus (enquête du 2026-12-23)

**Cause : la taille du tas que Boehm choisit, pas une allocation de
plus.** Le tas vivant est le même sur les deux piles (≈ 1,5 Mo sous 20
connexions, surtout les piles de fibres de 64 Ko). La différence est
une étape de doublement du tas : 4 092 Kio → 8 188 Kio, plus 320 Kio de
tables internes du GC (448 → 768 Kio), soit 4 416 Kio, l'écart de RSS
mesuré (16,9 → 21,3 Mo). Sous 128 connexions, c'est la même marche, de
16,5 Mo à 33 Mo.

**Ce qui déclenche la marche : la session paresseuse (web PR #45, livrée
en v0.44.0).** Avec la session chargée à chaque requête, chaque requête
créait une `Session` dont le constructeur appelle `Threading.MutexNew()`,
qui enregistre un finaliseur (`GC_register_finalizer`, pour détruire le
`pthread_mutex`). Or `GC_collect_or_expand` de Boehm 8.2 force une
collection au lieu d'agrandir le tas dès que plus de 500 objets à
finaliser ont été enregistrés depuis la dernière collection. Ce
garde-fou tenait le tas à 4 Mo sur l'ancienne pile. Sans session sur la
route de lecture, il ne joue plus (≈ 20 finaliseurs par collection au
lieu de ≈ 370), et Boehm suit sa règle normale : il agrandit le tas tant
que l'allocation depuis la dernière collection reste sous
`(2 × composite + atomic/4 + racines + 2 × pile) / 3`. Le tas monte donc
à 8 Mo, puis se stabilise.

Bissection (même charge que §6.2, 20 à 30 s, RSS à la fin, 2 passes par
cas, écart entre passes < 0,5 %) :

| binaire | tas GC | RSS |
|---|---|---|
| ancienne pile (§6.2) | 4 092 Kio | 16,8–16,9 Mo |
| nouvelle pile (§6.2) | 8 188 Kio | 21,2–21,3 Mo |
| nouvelle pile, construite avec amc 0.9.0 | 8 188 Kio | 21,3 Mo |
| nouvelle pile, net-http v0.34.1 / v0.34.0 / v0.33.2 | 8 188 Kio | 21,2–21,3 Mo |
| nouvelle pile, postgresql v0.5.1 | 8 188 Kio | 21,3 Mo |
| **nouvelle pile, web v0.43.1 sans la session paresseuse** | **4 092 Kio** | **16,8–16,9 Mo** |
| nouvelle pile + un objet finalisable par requête (`LD_PRELOAD`) | 2 044 Kio | 14,7 Mo |
| web v0.43.1 sans session paresseuse, finaliseurs désactivés (`LD_PRELOAD`) | 8 188 Kio | 21,3 Mo |
| ancienne pile, finaliseurs désactivés (`LD_PRELOAD`) | 8 188 Kio | 21,4 Mo |

Sous 128 connexions (route de lecture, `wrk -t4 -c128`, 15 s) : nouvelle
pile 33 Mo de tas, 47,6 Mo de RSS, ≈ 60 collections ; sans la session
paresseuse 16,5 Mo, 29,8 Mo, ≈ 250 collections ; les deux bascules par
`LD_PRELOAD` donnent les mêmes valeurs inversées.

**Pistes écartées.** La table `amalgame_h1_carry_tab` de net-http
v0.34.1 (196 Ko en BSS, présente trois fois dans le binaire car chaque
unité de compilation qui inclut l'en-tête garde sa copie de la définition
faible : 576 Ko de racines en plus, 1 014 Ko au lieu de 424 Ko) ne change
rien : l'exclure des racines sur la nouvelle pile, ou ajouter 576 Ko de
racines à l'ancienne, laisse le tas et le RSS identiques. Les tampons
JSON préalloués d'amc 0.9.2 et la pile de net-http v0.34.x non plus
(tableau ci-dessus).

**Conséquences.**

- Ce n'est pas un coût par connexion ni une fuite : c'est de l'espace
  libre que Boehm garde, en échange de 3 à 4 fois moins de collections.
  La baisse de la part du GC sur la route de lecture en §6.1 (3 % →
  0,9 %) vient surtout de là, pas de la baisse des allocations.
- Pour la phase 2, le RSS seul n'est pas une bonne référence : un build
  à régions qui retire des allocations du tas GC change les décisions de
  Boehm, et le RSS peut bouger par marches de ±4 Mo (ou ±16 Mo sous 128
  connexions) sans rapport avec l'efficacité des régions. Il faut
  comparer à configuration du GC fixée (par exemple
  `GC_INITIAL_HEAP_SIZE` identique des deux côtés) et relever, en plus du
  RSS, le tas vivant (`In-use heap` de `GC_PRINT_STATS`), la taille du
  tas et le nombre de collections. La référence de §6.2 (21,3 Mo) reste
  valable comme valeur observée, avec un tas de 8 Mo dont ≈ 1,5 Mo
  vivant.

## 7. Phase 2 — prototype Mosaic (une région par requête)

Mesuré le 2026-12-23, même pile que §6 sauf web **v0.44.0** (session
paresseuse livrée) : amc 0.9.2, net-http v0.34.2, postgresql v0.5.2,
async v0.4.1. Outils : `tools/amm-proto/` (voir son README). Rien de
publié ne change : ni le générateur, ni les en-têtes du runtime, ni les
versions livrées des paquets.

### 7.1 Ce que fait le prototype

- **Build AMM sans toucher au code.** Un faux `gcc` placé en tête du
  `PATH` ajoute `-include tools/amm-proto/amm_proto.h` à toutes les
  compilations qu'amc lance : le C généré de l'application, les façades
  des paquets (cache de paquets séparé, `AMALGAME_PACKAGES_DIR`, pour ne
  jamais mélanger les `.o`) et l'archive stdlib d'amc (reconstruite dans
  une copie de l'arbre amc). L'en-tête inclut `runtime/amc_region.h`
  (phase 1) puis redéfinit `GC_MALLOC` / `GC_MALLOC_ATOMIC` (donc
  `code_alloc`) vers `amc_alloc` : région courante si une requête est
  ouverte, GC sinon. `GC_REALLOC`, `GC_FREE`, `GC_STRDUP` et
  `GC_register_finalizer` reconnaissent un pointeur de région (un objet
  de région est à l'intérieur d'un bloc non collectable : `GC_base(p) !=
  p`).
- **Une région par requête.** Branche `feature/amm-proto` de
  amalgame-net-http (non publiée) : la boucle keep-alive du serveur à
  fibres appelle `AMM_REQUEST_BEGIN()` avant d'analyser la requête et
  `AMM_REQUEST_END()` après le gestionnaire (la réponse est déjà envoyée)
  et `ResetForReuse`. La région couvre donc aussi l'analyse HTTP
  (méthode, chemin, en-têtes, corps), pas seulement le gestionnaire
  Mosaic. Hors build AMM, ces macros ne produisent rien. Drapeau
  expérimental : la région n'est utilisée qu'avec `AMM_REGIONS=1`.
- **Fibres.** `swapcontext` est redéfini dans le même en-tête : la région
  courante du contexte qu'on quitte est gardée sur sa propre pile et
  restaurée quand il reprend ; une fibre neuve démarre sans région.
  Aucun changement dans amalgame-async (c'est l'équivalent du crochet
  décrit dans `amm-runtime.md`, posé autour de chaque `swapcontext`).
- **`persist`.** `AMM_PERSIST_BEGIN/END` autour de l'ouverture paresseuse
  des connexions du pool PostgreSQL (branche `feature/amm-proto` de
  amalgame-database-postgresql, 2 lignes), et la table des 256 chaînes
  d'un caractère du runtime amc allouée par le GC (réécrite par
  `build.sh` dans la copie privée du runtime).

### 7.2 Correction

Trois builds de la même source : `amm` (régions, blocs de 64 Kio),
`ammd` (`AMC_REGION_DEBUG` : mémoire libérée remplie de 0xDD, contrôles
enter/leave, compteurs) et **`ammq`, un détecteur d'échappements** écrit
pour cette phase : chaque requête reçoit des pages neuves d'une arène
réservée de 64 Gio, déclarées racines GC pendant la requête, puis rendues
`PROT_NONE` à sa fin et jamais réutilisées. Le premier accès à de la
mémoire d'une requête terminée provoque un SIGSEGV dont le gestionnaire
imprime l'adresse et la pile (symbolisée par `symbolize.sh`). À la
différence du poison 0xDD, il attrape aussi une lecture qui aurait
rendu une donnée périmée plausible, et il désigne le lecteur. Il tient
11 à 13 k req/s, donc s'utilise sous vraie charge.

| test | build | résultat |
|---|---|---|
| séquence fonctionnelle (`battery.sh` : toutes les routes, inscription, connexion, erreurs 400/401/404/409, JSON invalide, PUT/DELETE, `/metrics`, 60 requêtes sur une connexion keep-alive, 4 requêtes en pipeline dans un segment), base clonée identique pour chaque build | `ammq`, `ammd` contre GC | réponses **identiques** octet pour octet (statuts, corps, `Set-Cookie`), hors en-tête `Date`, horodatages des notes créées et la somme des durées de `/metrics` |
| charge mixte 80/20 validée réponse par réponse (`check.sh` : une lecture doit rendre la note N pour l'id N, une écriture `{"id":n}`), c20 / c64 pipeline 3 / c128 / c128 pipeline 4 / c128 pipeline 2 | `ammq` (5 runs, 20 s), `ammd` (2 runs, 10 et 30 s) | **1,64 million de requêtes (1,06 M en quarantaine), 0 réponse fausse, 0 plantage**, serveur vivant après chaque run |

Compteurs (`ammd`, 148 290 requêtes mixtes) : 76 allocations par requête
servies par la région (0,8 × 62 + 0,2 × 132 : exactement les chiffres de
§6.1), 206 allocations GC pour tout le processus, 2 collections, un bloc
de 64 Kio par requête en vol (20 blocs pour 20 connexions, 128 pour 128),
jamais de bloc dédié (aucune allocation > 16 Kio).

### 7.3 Objets qui s'échappent (entrée de la phase 3)

Trouvés par `ammq` (les deux premiers plantaient à la deuxième ou
cinquième requête) ou par lecture du code des chemins non exercés :

| # | site | nature | traité dans le prototype par |
|---|---|---|---|
| 1 | runtime amc, `__amc_char_table` (`String_CharAt1`) | cache statique rempli au premier usage, donc dans la première requête ; relu ensuite par toutes (`HttpResponse.HeaderValueHasControl` → `PoweredBy.Apply`) | allocation GC forcée (`persist`) |
| 2 | postgresql, `Acquire` → `Open` | connexion du pool ouverte paresseusement pendant une requête, gardée par le pool (`p->idle`) ; plantage dans `PostgreSQL_Query` à la requête suivante | `AMM_PERSIST_BEGIN/END` |
| 3 | net-http, `AmalgameH1Conn` | la connexion (objet GC, vit tant que le client garde la connexion) pointe vers les chaînes de la requête (méthode, chemin, en-têtes, corps, `pending`) jusqu'à `ResetForReuse` | fin de région placée après `ResetForReuse`, aussi sur la sortie sans keep-alive |
| 4 | threading, `MutexNew` (via `Session` sur les routes qui l'utilisent) | finaliseur enregistré sur un objet de la requête (une par écriture) | finaliseur ignoré et compté (`pthread_mutex_destroy` est sans effet sous glibc) ; à trancher en phase 3 : un objet finalisable n'a pas sa place dans une région |
| 5 | postgresql, `db->last_error` / `p->last_error` / `rs->last_error` sur les chemins d'erreur | chaîne de la requête rangée dans la connexion persistante ; relue seulement si `LastError` est appelé avant la requête SQL suivante | non traité (aucune erreur SQL dans les tests) |
| 6 | async, `FiberSpawn` depuis un gestionnaire | la fibre et sa pile de 64 Kio seraient dans la région de la requête qui la crée | non exercé par le serveur de référence (les fibres de connexion sont créées par la boucle d'acceptation, hors région) |

Rien d'autre dans Mosaic, net-http, le routeur, la session à cookie
signé, l'observabilité ou le JSON : leurs objets longs sont créés avant
la première requête. La phase 3 doit donc surtout savoir dire « cache
statique rempli paresseusement », « objet rangé dans un pool / une
connexion » et « objet finalisable ».

### 7.4 Mesures

Méthode : `bench.sh`, un worker, `wrk -t4 -c128`, 5 s de chauffe puis
15 s mesurées, `GC_PRINT_STATS=1` (collections de la fenêtre lues dans
le journal), CPU du processus par `/proc/PID/stat`, RSS à la fin. Même
configuration du GC des deux côtés : celle de Mosaic (`GC_FREE_SPACE_DIVISOR`
1), rien d'autre. Runs alternés GC / amm / amm16 / amm0, 3 runs chacun
(2 pour amm0), plus un run sous `perf record -e cpu-clock` (échantillons
côté utilisateur seulement : `perf_event_paranoid` = 2). `amm16` = blocs
de 16 Kio au lieu de 64 ; `amm0` = build AMM avec `AMM_REGIONS=0` (coût
de l'indirection seule). Machine non garantie au repos (charge 1,3 à 6,5,
un autre agent lançait des tests) : ±7 % entre runs identiques.

**Route de lecture** (`GET /bench/note/:id`, serveur à 100 % d'un cœur) :

| | GC | amm0 | amm | amm16 |
|---|---|---|---|---|
| req/s (moyenne, min–max) | 23 660 (22 930–24 980) | 24 420 (23 770–25 070) | 24 580 (22 840–26 040) | 25 070 (23 210–26 260) |
| p99 (moyenne, min–max) | 9,3 ms (8,9–10,2) | 8,4 ms (8,3–8,4) | 10,1 ms (7,6–12,9) | 8,4 ms (6,5–10,9) |
| CPU serveur / requête | 42,3 µs | 40,9 µs | 40,7 µs | 39,9 µs |
| collections en 15 s | 68–74 | 70–71 | **1** | **0** |
| temps de collection en 15 s | 135–143 ms (0,9 % du CPU) | 139–141 ms | **2,2 ms** | **0** |
| part de libgc (perf, échantillons utilisateur) | 13,9 % | – | **1,2 %** | **1,2 %** |
| tas GC à la fin | 28,7–33,0 Mo | 33,0 Mo | 24,8 Mo | **8,1–8,4 Mo** |
| tas en usage (`In-use heap`) | 8,7–8,9 Mo | 8,7–8,9 Mo | 17,1–17,9 Mo | 7,3–7,6 Mo |
| RSS à la fin | 43,4–47,6 Mo | 47,7 Mo | **37,6 Mo** | **33,7–33,8 Mo** |

**Route d'écriture** (`POST /api/notes` avec session, serveur à ≈ 29 %
d'un cœur : le débit est fixé par les INSERT PostgreSQL) :

| | GC | amm0 | amm | amm16 |
|---|---|---|---|---|
| req/s (moyenne, min–max) | 4 690 (4 670–4 700) | 4 650 (4 650–4 660) | 4 600 (4 520–4 720) | 4 680 (4 610–4 790) |
| p99 (min–max) | 36,5–38,3 ms | 37,3–39,3 ms | 36,2–75,6 ms (un run à 75,6) | 33,7–41,2 ms |
| CPU serveur / requête | 61,4 µs | 63,4 µs | **56,9 µs (−7 %)** | **56,1 µs (−9 %)** |
| collections en 15 s | 52–62 | 48–55 | 0–1 | 0 |
| temps de collection en 15 s | 131–150 ms (3,2 % du CPU) | 121–147 ms | 0–2,4 ms | 0 |
| part de libgc (perf) | 25,7 % | – | **2,7 %** | **2,9 %** |
| tas GC à la fin | 31,8–35,8 Mo | 33,6–37,4 Mo | 8,4 Mo (24,8 dans un run) | 8,2–8,4 Mo |
| RSS à la fin | 46,5–50,7 Mo | 48,4–52,6 Mo | **37,7–40,0 Mo** | **33,7–34,1 Mo** |

Lecture :

- **Le GC disparaît du chemin de la requête.** Collections ÷ 70 (lecture)
  et ÷ 50 (écriture) : il en reste une par run, au démarrage. Le temps
  de libgc dans le profil tombe de 13,9 % à 1,2 % (lecture) et de 25,7 %
  à 2,7 % (écriture) : ÷ 10. Ce qui reste est `GC_set_stackbottom`,
  appelé à chaque changement de fibre par amalgame-async, sans rapport
  avec l'allocation. Le coût propre des régions ne se voit pas dans le
  profil (l'allocation est en ligne ; la remise à zéro à la libération,
  ≈ 5,5 Ko par requête, est un `memset` de libc).
- **CPU par requête : −4 à −6 % en lecture, −7 à −9 % en écriture.** En
  lecture l'écart est dans le bruit (amm0, qui fait le même travail que
  GC plus l'indirection, sort lui-même 3 % devant GC). En écriture le
  CPU est mesuré sur un serveur non saturé et l'écart est stable sur
  les trois runs. Le débit ne bouge pas au-delà du bruit : le GC n'a
  jamais été le goulot à ces débits (§5, §6.3).
- **p99 : pas d'amélioration mesurable.** Les écarts entre runs d'un même
  build (6,5 à 12,9 ms en lecture) dépassent l'écart entre builds. Sous
  128 connexions et un cœur saturé, le p99 est fait de file d'attente ;
  une pause GC de 2 ms toutes les 200 ms y pèse peu.
- **Mémoire : −21 % de RSS avec des blocs de 64 Kio, −29 % avec 16 Kio**
  (lecture, c128). Le tas GC n'a plus besoin de grandir : 8 Mo au lieu de
  33 Mo avec des blocs de 16 Kio. Avec des blocs de 64 Kio, les blocs des
  128 requêtes en vol (8 Mo, comptés dans `In-use heap` car non
  collectables) font monter le tas à 24,8 Mo : une requête n'utilise que
  ≈ 5,5 Ko (lecture) à 15 Ko (écriture), le bloc de 64 Kio est trop gros
  pour une requête de serveur. 16 Kio ne coûte rien en débit ici.

### 7.5 RSS sous charge longue

`rss.sh` : même charge que §6.2 (un worker, `wrk -t2 -c20`, 10 ms entre
deux requêtes d'une connexion, 80 % lectures, 20 % écritures avec
session), 10 minutes, RSS relevé toutes les 10 s puis 30 s après l'arrêt.
Les cinq serveurs ont tourné **en même temps** (ports différents, même
base), donc dans les mêmes conditions de machine ; deux d'entre eux avec
une taille initiale de tas imposée identique (`GC_INITIAL_HEAP_SIZE=16M`)
pour neutraliser les marches de dimensionnement de Boehm (§6.4).

| | GC | amm | amm16 | GC, tas initial 16 Mo | amm, tas initial 16 Mo |
|---|---|---|---|---|---|
| requêtes en 10 min | 1 085 320 | 1 086 463 | 1 086 402 | 1 085 184 | 1 086 361 |
| p99 | 4,41 ms | 4,37 ms | 4,36 ms | 4,41 ms | 4,38 ms |
| RSS de t = 10 s à t = 600 s | **21 208 Ko, constant** | **15 660 Ko, constant** | **14 628 Ko, constant** | 30 188 Ko, constant | 15 968 Ko, constant |
| RSS 30 s après l'arrêt | 21 208 Ko | 15 660 Ko | 14 628 Ko | 30 188 Ko | 15 968 Ko |
| collections en 10 min | 1 137 | 2 | 4 | 486 | 1 |
| tas GC à la fin | 8 188 Kio | 2 044 Kio | 2 044 Kio | 16 384 Kio | 16 384 Kio |
| tas en usage (dernière collection) | 1 499 Kio | 1 491 Kio | 1 589 Kio | 1 544 Kio | – (pas de collection après le démarrage) |

- Le RSS reste plat partout : ni le GC ni les régions ne dérivent sur
  1,1 million de requêtes. Le pool de régions garde ses blocs (≈ 20
  blocs pour 20 connexions) et n'en demande plus.
- **−26 % (64 Kio) et −31 % (16 Kio)** à configuration du GC par défaut,
  **−47 %** à tas initial imposé identique : le build GC parcourt tout
  son tas de 16 Mo entre deux collections et touche toutes ses pages ; le
  build à régions réutilise toujours les mêmes blocs et ne touche
  presque rien du tas GC. Le tas vivant est le même des deux côtés
  (≈ 1,5 Mo, surtout les piles de fibres) : le gain vient de la place
  libre que Boehm n'a plus besoin de garder.
- p99 identique (4,4 ms ; les cinq serveurs partageaient la machine, d'où
  un p99 plus haut qu'en §6.2).

### 7.6 Verdict

Critère de la phase 2 : « gain net et publiable (CPU GC divisé par
plusieurs, p99 et RSS meilleurs) ».

| critère | résultat | atteint ? |
|---|---|---|
| CPU du GC divisé par plusieurs | collections ÷ 50 à 500, temps de collection 0,9–3,2 % du CPU → ≈ 0 ; part de libgc dans le profil ÷ 10 (13,9 → 1,2 % en lecture, 25,7 → 2,7 % en écriture) | **oui, largement** |
| RSS meilleur | −21 à −29 % sous 128 connexions, −26 à −31 % en charge longue, −47 % à configuration du GC imposée identique ; plat sur 10 min | **oui** |
| p99 meilleur | identique au bruit près (lecture, écriture, charge longue) | **non** |
| (débit, CPU / requête) | débit inchangé au bruit près ; CPU par requête −7 à −9 % en écriture, −4 à −6 % en lecture (dans le bruit) | neutre à légèrement positif |
| correction | 1,64 million de requêtes validées, réponses identiques au build GC, 0 plantage ; 6 sites d'échappement recensés, 3 traités par `persist` / ordre de libération | **oui** |

**Gate franchi en partie : oui pour le CPU du GC et la mémoire, non pour
la latence.** Le gain publiable est « le GC ne travaille plus pendant les
requêtes (une collection au démarrage au lieu de 2 par seconde) et le
serveur occupe un quart à un tiers de mémoire en moins », pas « le serveur
est plus rapide » : sur ce serveur, le GC coûtait déjà peu (§6.3) et ne
fixait ni le débit ni le p99. Ce qu'il faut garder en tête pour la
suite :

- Le gain mémoire est réel mais dépend de la taille de bloc : 64 Kio est
  trop gros pour une requête de serveur (5–15 Ko utilisés) ; **16 Kio**
  fait mieux partout, sans coût mesurable. À reprendre dans
  `amc_region.h` (bloc par défaut ou premier bloc plus petit).
- Les échappements réels sont peu nombreux et de trois sortes seulement
  (cache statique rempli paresseusement, objet rangé dans un pool ou une
  connexion, objet finalisable). C'est une bonne nouvelle pour la
  phase 3 : le contrôle d'échappement doit au minimum les reconnaître, et
  le détecteur en quarantaine de `tools/amm-proto` peut servir de banc
  de validation (zéro faux négatif attendu sur ces trois sites).
- La décision de passer à la phase 3 revient au mainteneur : le critère
  p99 n'est pas tenu, les deux autres le sont avec une marge nette.
