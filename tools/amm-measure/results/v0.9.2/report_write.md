## survive_write.txt

- requests measured: 2000 (after 200 warm-up); survivors re-checked at the next 16 boundaries
- GC allocations/request: 132.0   bytes/request: 15488   distinct sites (merged by function chain): 33
- fiber-stack wipes: 2016 ok, 0 missed, ~60424 bytes wiped each; objects still tracked at exit: 0

| scope | per req | dead at GC#1 (raw) | + after stack wipe | + at GC#3 | **dead at end of request** | survivor dies at k+1 | dies by k+AGE | alive after AGE |
|---|---|---|---|---|---|---|---|---|
| objects | 132.0 | 99.2 % | 0.8 % | 0.00 % | **100.0 %** | 0.0 % | 0.00 % | 0.00 % |
| bytes | 15488 B | 98.6 % | 1.4 % | 0.00 % | **100.0 %** | 0.0 % | 0.00 % | 0.00 % |

### Top allocation sites (by count)

| allocs/req | bytes/req | dead at end of req | survive → die at k+1 | → later | → never | site (allocating fn ← caller ← caller) |
|---|---|---|---|---|---|---|
| 14.00 | 3280 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonValue_new ← Formats_Json_JsonParser_ParseValue ← Formats_Json_JsonParser_ParseTopLevel |
| 14.00 | 3280 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonValue_new ← Formats_Json_JsonParser_ParseString ← Formats_Json_JsonParser_ParseValue |
| 12.00 | 217 | 100 % | 0.00 | 0.00 | 0.00 | amalgame_h1_parse_request ← amalgame_h1_async_conn_fn ← _amasync_fiber_entry |
| 7.00 | 1640 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonValue_new ← Formats_Json_Json_Parse ← Api_Field |
| 7.00 | 392 | 100 % | 0.00 | 0.00 | 0.00 | Web_WebContext_new ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 6.00 | 1088 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonParser_ParseString ← Formats_Json_JsonParser_ParseValue ← Formats_Json_JsonParser_ParseTopLevel |
| 5.00 | 640 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpRequest_new ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 5.00 | 543 | 100 % | 0.00 | 0.00 | 0.00 | Web_SignedCookieSessionStore_SerializeData ← Web_SignedCookieSessionStore_SaveSession ← Web_WebApp_dispatch |
| 5.00 | 368 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_new ← lam_4_fn ← Web_WebApp_dispatch |
| 5.00 | 57 | 100 % | 0.00 | 0.00 | 0.00 | Database_PostgreSQL_Query ← Store_CreateNote ← lam_4_fn |
| 4.00 | 1056 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonParser_ParseValue ← Formats_Json_JsonParser_ParseTopLevel ← Formats_Json_Json_Parse |
| 4.00 | 264 | 100 % | 0.00 | 0.00 | 0.00 | Web_Session_new ← Web_SignedCookieSessionStore_Decode ← Web_SignedCookieSessionStore_LoadSession |
| 4.00 | 258 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpRequest_Cookie ← Web_SignedCookieSessionStore_LoadSession ← Web_Session_Resolve |
| 4.00 | 40 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpRequest_FromH1Conn ← Web_WebApp_serveConn |
| 4.00 | 8 | 100 % | 0.00 | 0.00 | 0.00 | Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares ← Web_WebApp_Handle |
| 3.00 | 614 | 100 % | 0.00 | 0.00 | 0.00 | String_Split ← Net_Http_HttpRequest_Cookie ← Web_SignedCookieSessionStore_LoadSession |
| 3.00 | 136 | 100 % | 0.00 | 0.00 | 0.00 | Web_Router_Match ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 3.00 | 57 | 100 % | 0.00 | 0.00 | 0.00 | lam_4_fn ← Web_WebApp_dispatch ← Web_WebApp_Handle |
| 2.00 | 528 | 100 % | 0.00 | 0.00 | 0.00 | Store_CreateNote ← lam_4_fn ← Web_WebApp_dispatch |
| 2.00 | 408 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_new ← Web_SignedCookieSessionStore_DeserializeData ← Web_SignedCookieSessionStore_Decode |
| 2.00 | 80 | 100 % | 0.00 | 0.00 | 0.00 | Web_Route_SplitPath ← Web_Router_Match ← Web_WebApp_dispatch |
| 2.00 | 71 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_SignedCookieSessionStore_Decode ← Web_SignedCookieSessionStore_LoadSession |
| 2.00 | 48 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_Json_Parse ← Api_Field ← lam_4_fn |
| 2.00 | 20 | 100 % | 0.00 | 0.00 | 0.00 | AmalgameMap_set ← Net_Http_HttpResponse_Header ← Web_WebApp_applyResponseMiddlewares |
| 2.00 | 10 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_SignedCookieSessionStore_DeserializeData ← Web_SignedCookieSessionStore_Decode |
| 2.00 | 10 | 100 % | 0.00 | 0.00 | 0.00 | String_Substring ← Web_Route_SplitPath ← Web_Router_Match |
| 1.00 | 96 | 100 % | 0.00 | 0.00 | 0.00 | Web_WebApp_dispatch ← Web_WebApp_Handle ← Web_WebApp_serveConn |
| 1.00 | 93 | 100 % | 0.00 | 0.00 | 0.00 | amalgame_nh_header_block ← Net_Http_HttpResponse_WriteToH1Conn ← lam_6_fn |
| 1.00 | 80 | 100 % | 0.00 | 0.00 | 0.00 | Formats_Json_JsonParser_new ← Formats_Json_Json_Parse ← Api_Field |
| 1.00 | 65 | 100 % | 0.00 | 0.00 | 0.00 | Crypto_Hmac_Sha256OfStrings ← Web_SignedCookieSessionStore_Decode ← Web_SignedCookieSessionStore_LoadSession |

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
