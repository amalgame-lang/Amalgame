## survive_read.txt

- requests measured: 2000 (after 200 warm-up); survivors re-checked at the next 16 boundaries
- GC allocations/request: 62.0   bytes/request: 2910   distinct sites (merged by function chain): 18
- fiber-stack wipes: 2016 ok, 0 missed, ~60424 bytes wiped each; objects still tracked at exit: 0

| scope | per req | dead at GC#1 (raw) | + after stack wipe | + at GC#3 | **dead at end of request** | survivor dies at k+1 | dies by k+AGE | alive after AGE |
|---|---|---|---|---|---|---|---|---|
| objects | 62.0 | 99.4 % | 0.6 % | 0.00 % | **100.0 %** | 0.0 % | 0.00 % | 0.00 % |
| bytes | 2910 B | 97.6 % | 2.4 % | 0.00 % | **100.0 %** | 0.0 % | 0.00 % | 0.00 % |

### Top allocation sites (by count)

| allocs/req | bytes/req | dead at end of req | survive → die at k+1 | → later | → never | site (allocating fn ← caller ← caller) |
|---|---|---|---|---|---|---|
| 9.00 | 150 | 100 % | 0.00 | 0.00 | 0.00 | Database_PostgreSQL_Query ← Store_BenchNote ← lam_8_fn |
| 7.00 | 392 | 100 % | 0.00 | 0.00 | 0.00 | Web_WebContext_new ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 7.00 | 312 | 100 % | 0.00 | 0.00 | 0.00 | Store_NoteJson ← lam_8_fn ← Web_WebApp_dispatch |
| 5.00 | 640 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 5.00 | 368 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_new ← lam_8_fn ← Web_WebApp_dispatch |
| 5.00 | 45 | 100 % | 0.00 | 0.00 | 0.00 | amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry |
| 4.00 | 8 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle |
| 3.00 | 136 | 100 % | 0.00 | 0.00 | 0.00 | Web_Router_Match ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 3.00 | 16 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_Route_SplitPath ← Web_Router_Match |
| 3.00 | 6 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_Json_EscapeString ← Store_NoteJson ← lam_8_fn |
| 2.00 | 528 | 100 % | 0.00 | 0.00 | 0.00 | Store_BenchNote ← lam_8_fn ← Web_WebApp_dispatch |
| 2.00 | 80 | 100 % | 0.00 | 0.00 | 0.00 | Web_Route_SplitPath ← Web_Router_Match ← Web_WebApp_dispatch |
| 2.00 | 20 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares |
| 1.00 | 96 | 100 % | 0.00 | 0.00 | 0.00 | Web_WebApp_dispatch ← Web_WebApp_Handle ← Web_WebApp_serveConn |
| 1.00 | 93 | 100 % | 0.00 | 0.00 | 0.00 | amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn |
| 1.00 | 13 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch |
| 1.00 | 5 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 1.00 | 3 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Web_Router_Match ← Web_WebApp_dispatch |

### Sites with survivors (alive after their request's boundary)

"held by heap" = per analysed request, survivors reachable from a heap or static holder outside the request (the rest hang only from stale stack words).

| survivors/req | allocs/req at site | bytes/req surviving | → die at k+1 | → later | → never | held by heap / req | site |
|---|---|---|---|---|---|---|---|

### Survivors by transitive root (per analysed request)

| rooted in | survivors/req | bytes/req | % of all allocs | % of all bytes |
|---|---|---|---|---|
| heap/static holder outside the request (true escape) | 0.00 | 0 | 0.0 % | 0.0 % |
| only stale stack words (conservative noise) | 0.00 | 0 | 0.0 % | 0.0 % |
| nothing scanned (registers, other roots) | 0.00 | 0 | 0.0 % | 0.0 % |
