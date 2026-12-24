#!/bin/bash
# AMM phase 7b prototype: hand edit of the reference server's generated C
# (`@amm` build), standing for what amc would generate under the
# request-lifetime contract (amm-phase7b.md):
#   - a value passed to a method of a request-scoped object (HttpResponse
#     .Json / .Text / .Status) may live in the request region, so
#     BenchNote is called in its region variant (its JSON is built in the
#     region) and the response calls run in the request region (AMM_FW_IN,
#     amm_proto.h);
#   - the ListNotes route is left alone: its argument runs application code
#     (PostgreSQL), which AMM_FW_IN would put in the region unchecked.
# usage: contract_app_patch.sh refapp.c
set -e
F=$1
perl -pi -e '
  s{^(\s*code_string j = )RefApp_Store_BenchNote\(store, }{$1RefApp_Store_BenchNote__amm(amc_region_request(), store, };
  if (/^\s*return AMALGAME_BOX\((Amalgame_Net_Http_HttpResponse_(?:Json|Text)\(.*\))\);$/ && !/RefApp_Store_ListNotes/) {
    s{^(\s*)return AMALGAME_BOX\((.*)\);$}{$1return AMALGAME_BOX(AMM_FW_IN($2));};
  }
' $F
echo "contract patch: $(grep -c 'AMM_FW_IN(' $F) response sites, $(grep -c 'BenchNote__amm(amc_region_request()' $F) BenchNote variant call"
