#!/bin/bash
# AMM phase 9 prototype (amm-phase9.md): hand edit of the reference server's
# generated C (`@amm` build, after contract_app_patch.sh), standing for what
# amc would generate with
#   j  region variants of the json parse path (stdlib json.am, audited as a
#      closed call graph: everything it allocates is reachable only from its
#      result or dead) and of Result.Ok / Err: Api.Field's variant parses in
#      the region it receives (AMM_IN), and the POST / PUT /api/notes
#      handlers call Field__amm: the body string is consumed in the request
#      (it goes to PostgreSQL, whose query functions borrow their params:
#      read, copied by libpq, not kept; audited for step p);
#   p  region variants of PostgreSQL.Query / PoolQuery (hand-written in the
#      driver header, feature/amm-proto: result set in the region, params
#      borrowed): BenchNote / CreateNote variants query with their region,
#      their argument lists (Args1/2 variants) go to the region, and the
#      POST /api/notes handler calls CreateNote__amm.
# usage: phase9_app_patch.sh refapp.c <levels: j | jp>
set -e
F=$1; LV=${2:-jp}
case $LV in *j*)
perl -0pi -e '
  # Field__amm: json parse in the region given to the variant
  s{(code_string RefApp_Api_Field__amm\(AmcRegion\* _amm_q, code_string body, code_string key\) \{\n(?:.*\n)*?\s*Amalgame_Formats_Json_JsonResult\* r = )Amalgame_Formats_Json_Json_Parse\(body\);}{$1AMM_IN(_amm_q, Amalgame_Formats_Json_Json_Parse(body));};
  # notes handlers: the body field in the request region
  s{code_string body = RefApp_Api_Field\(ctx->Body, "body"\);}{code_string body = RefApp_Api_Field__amm(amc_region_request(), ctx->Body, "body");}g;
' $F
;; esac
case $LV in *p*)
perl -0pi -e '
  for my $fn ("BenchNote", "CreateNote") {
    s{(RefApp_Store_${fn}__amm\(AmcRegion\* _amm_q, [^)]*\) \{\n(?:.*\n)*?\s*AmalgamePgRows\* rows = )Amalgame_Database_PostgreSQL_PoolQuery\(self->Pool, ("[^"]*"), RefApp_Store_(Args\d)\(}{$1Amalgame_Database_PostgreSQL_PoolQuery__amm(_amm_q, self->Pool, $2, RefApp_Store_$3__amm(_amm_q, };
  }
  # Result.Ok / Err in CreateNote__amm: closed stdlib calls, in the region
  s{(Amalgame_Result_Result\* RefApp_Store_CreateNote__amm\(AmcRegion\* _amm_q, [^)]*\) \{\n(?:.*\n)*?)(\s*return )(Amalgame_Result_Result_Err\(.*\));\n((?:.*\n)*?\s*return )(Amalgame_Result_Result_Ok\(.*\));}{$1$2AMM_IN(_amm_q, $3);\n$4AMM_IN(_amm_q, $5);};
  s{Amalgame_Result_Result\* r = RefApp_Store_CreateNote\(store, uid, body\);}{Amalgame_Result_Result* r = RefApp_Store_CreateNote__amm(amc_region_request(), store, uid, body);};
' $F
;; esac
echo "phase 9 patch ($LV): $(grep -c 'AMM_IN(_amm_q' $F) AMM_IN, $(grep -c "Field__amm(amc_region_request(), ctx" $F) Field variant calls, $(grep -c 'PoolQuery__amm(_amm_q' $F) PoolQuery variants, $(grep -c "CreateNote__amm(amc_region_request(), store" $F) CreateNote variant call"
