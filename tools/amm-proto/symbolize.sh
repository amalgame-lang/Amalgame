#!/bin/bash
# usage: symbolize.sh <variant dir>
# Resolves the "refapp(+0x...)" frames that the quarantine build's SIGSEGV
# handler prints in $W/<variant>/app/srv.log (build with -g).
cd ${W:-$HOME/ammphase2}/$1/app
grep -o "refapp(+0x[0-9a-f]*)" srv.log | grep -o "0x[0-9a-f]*" | while read a; do
  printf '%s ' $a
  addr2line -f -i -p -e refapp $(printf '0x%x' $(( a - 1 ))) | sed 's|/[^ ]*/pkgs/github.com/amalgame-lang/||' | head -3 | tr '\n' ' '
  echo
done
