## survive_write.txt

- requests measured: 2000 (after 200 warm-up); survivors re-checked at the next 16 boundaries
- GC allocations/request: 148.0   bytes/request: 12956   distinct sites (merged by function chain): 31
- fiber-stack wipes: 2016 ok, 0 missed, ~60440 bytes wiped each; objects still tracked at exit: 0

| scope | per req | dead at GC#1 (raw) | + after stack wipe | + at GC#3 | **dead at end of request** | survivor dies at k+1 | dies by k+AGE | alive after AGE |
|---|---|---|---|---|---|---|---|---|
| objects | 148.0 | 78.1 % | 0.3 % | 0.00 % | **78.4 %** | 21.6 % | 0.00 % | 0.00 % |
| bytes | 12956 B | 87.9 % | 1.3 % | 0.00 % | **89.2 %** | 10.8 % | 0.00 % | 0.00 % |

### Top allocation sites (by count)

| allocs/req | bytes/req | dead at end of req | survive → die at k+1 | → later | → never | site (allocating fn ← caller ← caller) |
|---|---|---|---|---|---|---|
| 28.00 | 338 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonParser_ParseString ← Formats_Json_JsonParser_ParseValue ← Formats_Json_JsonParser_ParseTopLevel |
| 14.00 | 3280 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonValue_new ← Formats_Json_JsonParser_ParseString ← Formats_Json_JsonParser_ParseValue |
| 12.00 | 217 | 8 % | 11.00 | 0.00 | 0.00 | amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry |
| 7.00 | 1640 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonValue_new ← Formats_Json_Json_Parse ← Api_Field |
| 7.00 | 1640 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonValue_new ← Formats_Json_JsonParser_ParseValue ← Formats_Json_JsonParser_ParseTopLevel |
| 7.00 | 392 | 100 % | 0.00 | 0.00 | 0.00 | Web_WebContext_new ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 7.00 | 59 | 86 % | 1.00 | 0.00 | 0.00 | Database_PostgreSQL_Query ← Store_CreateNote ← lam_4_fn |
| 5.00 | 640 | 0 % | 5.00 | 0.00 | 0.00 | Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 5.00 | 543 | 100 % | 0.00 | 0.00 | 0.00 | Web_SignedCookieSessionStore_SerializeData ← Web_SignedCookieSessionStore_SaveSession ← Web_WebApp_dispatch |
| 5.00 | 368 | 0 % | 5.00 | 0.00 | 0.00 | Net_Http_HttpResponse_new ← lam_4_fn ← Web_WebApp_dispatch |
| 4.00 | 1056 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonParser_ParseValue ← Formats_Json_JsonParser_ParseTopLevel ← Formats_Json_Json_Parse |
| 4.00 | 258 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpRequest_Cookie ← Web_SignedCookieSessionStore_LoadSession ← Web_WebApp_dispatch |
| 4.00 | 224 | 100 % | 0.00 | 0.00 | 0.00 | Web_Session_new ← Web_SignedCookieSessionStore_Decode ← Web_SignedCookieSessionStore_LoadSession |
| 4.00 | 40 | 0 % | 4.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 4.00 | 8 | 75 % | 1.00 | 0.00 | 0.00 | Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle |
| 3.00 | 614 | 100 % | 0.00 | 0.00 | 0.00 | String_Split ← Net_Http_HttpRequest_Cookie ← Web_SignedCookieSessionStore_LoadSession |
| 3.00 | 136 | 100 % | 0.00 | 0.00 | 0.00 | Web_Router_Match ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 3.00 | 120 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_Json_Parse ← Api_Field ← lam_4_fn |
| 3.00 | 57 | 67 % | 1.00 | 0.00 | 0.00 | lam_4_fn ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 2.00 | 528 | 100 % | 0.00 | 0.00 | 0.00 | Store_CreateNote ← lam_4_fn ← Web_WebApp_dispatch |
| 2.00 | 408 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_new ← Web_SignedCookieSessionStore_DeserializeData ← Web_SignedCookieSessionStore_Decode |
| 2.00 | 80 | 100 % | 0.00 | 0.00 | 0.00 | Web_Route_SplitPath ← Web_Router_Match ← Web_WebApp_dispatch |
| 2.00 | 71 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_SignedCookieSessionStore_Decode ← Web_SignedCookieSessionStore_LoadSession |
| 2.00 | 20 | 0 % | 2.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares |
| 2.00 | 10 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_SignedCookieSessionStore_DeserializeData ← Web_SignedCookieSessionStore_Decode |
| 2.00 | 10 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_Route_SplitPath ← Web_Router_Match |
| 1.00 | 93 | 0 % | 1.00 | 0.00 | 0.00 | amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn |
| 1.00 | 65 | 100 % | 0.00 | 0.00 | 0.00 | Crypto_Hmac_Sha256OfStrings ← Web_SignedCookieSessionStore_Decode ← Web_SignedCookieSessionStore_LoadSession |
| 1.00 | 24 | 100 % | 0.00 | 0.00 | 0.00 | Result_Result_Ok ← lam_4_fn ← Web_WebApp_dispatch |
| 1.00 | 13 | 0 % | 1.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch |

### Sites with survivors (alive after their request's boundary)

"held by heap" = per analysed request, survivors reachable from a heap or static holder outside the request (the rest hang only from stale stack words).

| survivors/req | allocs/req at site | bytes/req surviving | → die at k+1 | → later | → never | held by heap / req | site |
|---|---|---|---|---|---|---|---|
| 11.00 | 12.00 | 208 | 11.00 | 0.00 | 0.00 | 8.00 | amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry |
| 5.00 | 5.00 | 640 | 5.00 | 0.00 | 0.00 | 0.00 | Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 5.00 | 5.00 | 368 | 5.00 | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_new ← lam_4_fn ← Web_WebApp_dispatch |
| 4.00 | 4.00 | 40 | 4.00 | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 2.00 | 2.00 | 20 | 2.00 | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares |
| 1.00 | 1.00 | 93 | 1.00 | 0.00 | 0.00 | 0.00 | amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn |
| 1.00 | 3.00 | 13 | 1.00 | 0.00 | 0.00 | 0.00 | lam_4_fn ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 1.00 | 1.00 | 13 | 1.00 | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch |
| 1.00 | 4.00 | 2 | 1.00 | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle |
| 1.00 | 7.00 | 1 | 1.00 | 0.00 | 0.00 | 1.00 | Database_PostgreSQL_Query ← Store_CreateNote ← lam_4_fn |

### What holds the survivors (200 requests analysed, 32.0 survivors/req)

Each survivor is classified by its strongest holder: heap object outside the request > stack > static data > other survivors.

| holder | survivors/req | bytes/req |
|---|---|---|
| only other survivors of the request | 16.00 | 733 |
| heap object allocated at amalgame_h1_async_accept_fn ← _amasync_fiber_entry ← [libc]__strtof128_nan | 8.00 | 156 |
| stack of the conn fiber | 7.00 | 508 |
| heap object allocated at Database_PostgreSQL_Acquire ← Store_Register ← lam_0_fn | 1.00 | 1 |

| survivor site | holder | survivors/req |
|---|---|---|
| amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry | heap object allocated at amalgame_h1_async_accept_fn ← _amasync_fiber_entry ← [libc]__strtof128_nan | 8.00 |
| AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn | only other survivors of the request | 4.00 |
| Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn | only other survivors of the request | 4.00 |
| Net_Http_HttpResponse_new ← lam_4_fn ← Web_WebApp_dispatch | stack of the conn fiber | 3.00 |
| amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry | only other survivors of the request | 3.00 |
| Net_Http_HttpResponse_new ← lam_4_fn ← Web_WebApp_dispatch | only other survivors of the request | 2.00 |
| AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares | only other survivors of the request | 2.00 |
| Database_PostgreSQL_Query ← Store_CreateNote ← lam_4_fn | heap object allocated at Database_PostgreSQL_Acquire ← Store_Register ← lam_0_fn | 1.00 |
| Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn | stack of the conn fiber | 1.00 |
| lam_4_fn ← Web_WebApp_dispatch ← Web_WebApp_Handle | stack of the conn fiber | 1.00 |
| AmalgameMap_set ← Net_Http_HttpResponse_Json ← Web_WebApp_dispatch | only other survivors of the request | 1.00 |
| amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn | stack of the conn fiber | 1.00 |
| Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle | stack of the conn fiber | 1.00 |

### Stack words pointing at survivors, by frame (18.0/req)

| hits/req | frame |
|---|---|
| 18.00 | amalgame_h1_parse_request |

### Survivors by transitive root (per analysed request)

| rooted in | survivors/req | bytes/req | % of all allocs | % of all bytes |
|---|---|---|---|---|
| heap/static holder outside the request (true escape) | 9.00 | 157 | 6.1 % | 1.2 % |
| only stale stack words (conservative noise) | 23.00 | 1241 | 15.5 % | 9.6 % |
| nothing scanned (registers, other roots) | 0.00 | 0 | 0.0 % | 0.0 % |
