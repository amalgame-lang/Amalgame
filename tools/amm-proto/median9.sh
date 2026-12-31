#!/bin/bash
# AMM phase 9: medians per build, route and connection count of a series9.sh results file
# (requests/s, server CPU per request, p99, collections per 1 000 requests, collection time,
# RSS and peak RSS at the end of the run, load average before the run).
# usage: median9.sh <results.txt>
R=$1
awk '
function med(a, n,   i, j, t) { for (i = 1; i <= n; i++) for (j = i + 1; j <= n; j++) if (a[j] < a[i]) { t = a[i]; a[i] = a[j]; a[j] = t }
  return (n % 2) ? a[(n + 1) / 2] : (a[n / 2] + a[n / 2 + 1]) / 2 }
/^RESULT/ {
  delete f; for (i = 2; i <= NF; i++) { split($i, kv, "="); f[kv[1]] = kv[2] }
  split(f["label"], lp, "_"); v = lp[1]; k = v "|" f["route"] "|" f["conns"]
  if (!(k in seen)) { seen[k] = 1; keys[++nk] = k }
  n = ++cnt[k]
  rps[k, n] = f["rps"]; cpu[k, n] = (f["rps"] > 0) ? f["cpu_ms"] * 1000 / (f["rps"] * f["wall_ms"] / 1000) : 0
  p99 = f["p99"]; if (p99 ~ /ms$/) p99 = substr(p99, 1, length(p99) - 2) + 0; else if (p99 ~ /us$/) p99 = substr(p99, 1, length(p99) - 2) / 1000; else if (p99 ~ /s$/) p99 = substr(p99, 1, length(p99) - 1) * 1000
  lat[k, n] = p99
  req = f["rps"] * f["wall_ms"] / 1000; gcn[k, n] = (req > 0) ? f["gc_n"] * 1000 / req : 0; gcms[k, n] = f["gc_ms"]
  rss[k, n] = f["rss_kb"] / 1024; hwm[k, n] = f["hwm_kb"] / 1024; ld[k, n] = f["load"]
}
END {
  printf "%-8s %-5s %5s | %8s %8s %8s %8s %8s %7s %7s %6s %4s\n", "variant", "route", "conns", "rps", "cpu_us", "p99_ms", "gc/1k", "gc_ms", "rss_MB", "hwm_MB", "load", "n"
  for (q = 1; q <= nk; q++) { k = keys[q]; n = cnt[k]; split(k, kk, "|")
    for (i = 1; i <= n; i++) { a1[i] = rps[k, i]; a2[i] = cpu[k, i]; a3[i] = lat[k, i]; a4[i] = gcn[k, i]; a5[i] = gcms[k, i]; a6[i] = rss[k, i]; a7[i] = hwm[k, i]; a8[i] = ld[k, i] }
    rmin = 1e18; rmax = 0; for (i = 1; i <= n; i++) { if (rss[k, i] < rmin) rmin = rss[k, i]; if (rss[k, i] > rmax) rmax = rss[k, i] }
    printf "%-8s %-5s %5s | %8.0f %8.1f %8.2f %8.3f %8.0f %7.1f %7.1f %6.2f %4d  rss %.1f-%.1f\n", kk[1], kk[2], kk[3], med(a1, n), med(a2, n), med(a3, n), med(a4, n), med(a5, n), med(a6, n), med(a7, n), med(a8, n), n, rmin, rmax
  }
}' $R
