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
