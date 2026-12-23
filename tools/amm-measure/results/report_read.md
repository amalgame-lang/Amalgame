## survive_read.txt

- requests measured: 2000 (after 200 warm-up); survivors re-checked at the next 16 boundaries
- GC allocations/request: 69.0   bytes/request: 3571   distinct sites (merged by function chain): 19
- fiber-stack wipes: 2016 ok, 0 missed, ~60440 bytes wiped each; objects still tracked at exit: 0

| scope | per req | dead at GC#1 (raw) | + after stack wipe | + at GC#3 | **dead at end of request** | survivor dies at k+1 | dies by k+AGE | alive after AGE |
|---|---|---|---|---|---|---|---|---|
| objects | 69.0 | 67.9 % | 0.2 % | 0.00 % | **68.1 %** | 31.9 % | 0.00 % | 0.00 % |
| bytes | 3571 B | 63.7 % | 1.0 % | 0.00 % | **64.7 %** | 35.3 % | 0.00 % | 0.00 % |

### Top allocation sites (by count)

| allocs/req | bytes/req | dead at end of req | survive → die at k+1 | → later | → never | site (allocating fn ← caller ← caller) |
|---|---|---|---|---|---|---|
| 11.00 | 153 | 91 % | 1.00 | 0.00 | 0.00 | Database_PostgreSQL_Query ← Store_BenchNote ← lam_8_fn |
| 7.00 | 392 | 100 % | 0.00 | 0.00 | 0.00 | Web_WebContext_new ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 7.00 | 314 | 86 % | 1.00 | 0.00 | 0.00 | Store_NoteJson ← lam_8_fn ← Web_WebApp_dispatch |
| 5.00 | 640 | 0 % | 5.00 | 0.00 | 0.00 | Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 5.00 | 368 | 0 % | 5.00 | 0.00 | 0.00 | Net_Http_HttpResponse_new ← lam_8_fn ← Web_WebApp_dispatch |
| 5.00 | 45 | 20 % | 4.00 | 0.00 | 0.00 | amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry |
| 4.00 | 224 | 100 % | 0.00 | 0.00 | 0.00 | Web_Session_new ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 4.00 | 8 | 75 % | 1.00 | 0.00 | 0.00 | Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle |
| 3.00 | 136 | 100 % | 0.00 | 0.00 | 0.00 | Web_Router_Match ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 3.00 | 16 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_Route_SplitPath ← Web_Router_Match |
| 3.00 | 6 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_Json_EscapeString ← Store_NoteJson ← lam_8_fn |
| 2.00 | 528 | 100 % | 0.00 | 0.00 | 0.00 | Store_BenchNote ← lam_8_fn ← Web_WebApp_dispatch |
| 2.00 | 528 | 100 % | 0.00 | 0.00 | 0.00 | Web_SignedCookieSessionStore_SerializeData ← Web_SignedCookieSessionStore_SaveSession ← Web_WebApp_dispatch |
| 2.00 | 80 | 100 % | 0.00 | 0.00 | 0.00 | Web_Route_SplitPath ← Web_Router_Match ← Web_WebApp_dispatch |
| 2.00 | 20 | 0 % | 2.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares |
| 1.00 | 93 | 0 % | 1.00 | 0.00 | 0.00 | amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn |
| 1.00 | 13 | 0 % | 1.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch |
| 1.00 | 5 | 0 % | 1.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 1.00 | 3 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Web_Router_Match ← Web_WebApp_dispatch |

### Sites with survivors (alive after their request's boundary)

"held by heap" = per analysed request, survivors reachable from a heap or static holder outside the request (the rest hang only from stale stack words).

| survivors/req | allocs/req at site | bytes/req surviving | → die at k+1 | → later | → never | held by heap / req | site |
|---|---|---|---|---|---|---|---|
| 5.00 | 5.00 | 640 | 5.00 | 0.00 | 0.00 | 0.00 | Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 5.00 | 5.00 | 368 | 5.00 | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_new ← lam_8_fn ← Web_WebApp_dispatch |
| 4.00 | 5.00 | 36 | 4.00 | 0.00 | 0.00 | 2.00 | amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry |
| 2.00 | 2.00 | 20 | 2.00 | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares |
| 1.00 | 1.00 | 93 | 1.00 | 0.00 | 0.00 | 0.00 | amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn |
| 1.00 | 7.00 | 83 | 1.00 | 0.00 | 0.00 | 0.00 | Store_NoteJson ← lam_8_fn ← Web_WebApp_dispatch |
| 1.00 | 1.00 | 13 | 1.00 | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch |
| 1.00 | 1.00 | 5 | 1.00 | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 1.00 | 4.00 | 2 | 1.00 | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle |
| 1.00 | 11.00 | 1 | 1.00 | 0.00 | 0.00 | 1.00 | Database_PostgreSQL_Query ← Store_BenchNote ← lam_8_fn |

### What holds the survivors (200 requests analysed, 22.0 survivors/req)

Each survivor is classified by its strongest holder: heap object outside the request > stack > static data > other survivors.

| holder | survivors/req | bytes/req |
|---|---|---|
| only other survivors of the request | 12.00 | 667 |
| stack of the conn fiber | 7.00 | 578 |
| heap object allocated at amalgame_h1_async_accept_fn ← _amasync_fiber_entry ← [libc]__strtof128_nan | 2.00 | 15 |
| heap object allocated at Database_PostgreSQL_Acquire ← Store_BenchNote ← lam_8_fn | 1.00 | 1 |

| survivor site | holder | survivors/req |
|---|---|---|
| Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn | only other survivors of the request | 4.00 |
| Net_Http_HttpResponse_new ← lam_8_fn ← Web_WebApp_dispatch | stack of the conn fiber | 3.00 |
| Net_Http_HttpResponse_new ← lam_8_fn ← Web_WebApp_dispatch | only other survivors of the request | 2.00 |
| amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry | only other survivors of the request | 2.00 |
| AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares | only other survivors of the request | 2.00 |
| amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry | heap object allocated at amalgame_h1_async_accept_fn ← _amasync_fiber_entry ← [libc]__strtof128_nan | 2.00 |
| AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch | only other survivors of the request | 1.00 |
| amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn | stack of the conn fiber | 1.00 |
| Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle | stack of the conn fiber | 1.00 |
| Store_NoteJson ← lam_8_fn ← Web_WebApp_dispatch | stack of the conn fiber | 1.00 |
| Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn | stack of the conn fiber | 1.00 |
| AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn | only other survivors of the request | 1.00 |
| Database_PostgreSQL_Query ← Store_BenchNote ← lam_8_fn | heap object allocated at Database_PostgreSQL_Acquire ← Store_BenchNote ← lam_8_fn | 1.00 |

### Stack words pointing at survivors, by frame (18.0/req)

| hits/req | frame |
|---|---|
| 18.00 | amalgame_h1_parse_request |

### Survivors by transitive root (per analysed request)

| rooted in | survivors/req | bytes/req | % of all allocs | % of all bytes |
|---|---|---|---|---|
| heap/static holder outside the request (true escape) | 3.00 | 16 | 4.3 % | 0.4 % |
| only stale stack words (conservative noise) | 19.00 | 1244 | 27.5 % | 34.8 % |
| nothing scanned (registers, other roots) | 0.00 | 0 | 0.0 % | 0.0 % |
