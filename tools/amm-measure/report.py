#!/usr/bin/env python3
"""Turns an allocsurv.so result file into markdown tables.
usage: report.py RESULT_FILE BINARY
Sites are merged by (phase, resolved 3-function chain)."""
import bisect, os, subprocess, sys

res, binary = sys.argv[1], os.path.realpath(sys.argv[2])
kv, raw, edges, khits = {}, [], [], []
for line in open(res):
    if line.startswith("S "):
        nums, frames = line[2:].split("|", 1)
        v = [int(x) for x in nums.split()]
        raw.append({"idx": v[0], "phase": v[1], "n": v[2], "bytes": v[3],
                    "d": v[4:10], "b": v[10:16], "held": v[16], "tesc": v[17], "frames": frames.split()})
    elif line.startswith("E "):
        edges.append([int(x) for x in line.split()[1:]])
    elif line.startswith("K "):
        _, n, loc = line.split()
        khits.append((int(n), loc))
    elif not line.startswith("#") and line.strip():
        k, val = line.split(None, 1)
        kv[k] = val.strip()

symcache = {}
def symtab(mod):
    if mod in symcache:
        return symcache[mod]
    tab = []
    for args in (["nm", "-n", "--defined-only", mod], ["nm", "-n", "-D", "--defined-only", mod]):
        try:
            out = subprocess.run(args, capture_output=True, text=True).stdout
        except OSError:
            out = ""
        for l in out.splitlines():
            p = l.split()
            if len(p) == 3 and p[1] in "tTwWiI":
                tab.append((int(p[0], 16), p[2]))
        if tab:
            break
    tab.sort()
    symcache[mod] = ([a for a, _ in tab], [n for _, n in tab])
    return symcache[mod]

def resolve(fr):
    if fr == "?":
        return "?"
    mod, off = fr.rsplit("+", 1)
    off = int(off, 16)
    addrs, names = symtab(mod)
    i = bisect.bisect_right(addrs, off - 1) - 1
    name = names[i] if i >= 0 else "?"
    tag = "" if os.path.realpath(mod) == binary else "[" + os.path.basename(mod).split(".so")[0] + "]"
    name = name.split("@")[0].replace("Amalgame_", "").replace("RefApp_", "")
    for suf in (".isra.0", ".part.0", ".constprop.0"):
        name = name.replace(suf, "")
    return tag + name

def chain(frames):
    return " ← ".join(resolve(f) for f in frames)

# merge sites by (phase, chain)
merged, idx2key = {}, {}
for s in raw:
    key = (s["phase"], chain(s["frames"]))
    idx2key[s["idx"]] = key
    m = merged.setdefault(key, {"phase": s["phase"], "chain": key[1], "n": 0, "bytes": 0,
                                "d": [0] * 6, "b": [0] * 6, "held": 0, "tesc": 0})
    m["n"] += s["n"]; m["bytes"] += s["bytes"]; m["held"] += s["held"]; m["tesc"] += s["tesc"]
    for i in range(6):
        m["d"][i] += s["d"][i]; m["b"][i] += s["b"][i]
sites = [m for m in merged.values() if m["n"]]

M = int(kv["measure"])
def pct(a, b):
    return 100.0 * a / b if b else 0.0
def agg(sel):
    n = sum(s["n"] for s in sel); b = sum(s["bytes"] for s in sel)
    d = [sum(s["d"][i] for s in sel) for i in range(6)]
    bb = [sum(s["b"][i] for s in sel) for i in range(6)]
    return n, b, d, bb

n_all, b_all, _, _ = agg(sites)
print(f"## {os.path.basename(res)}\n")
print(f"- requests measured: {M} (after {kv['skip']} warm-up); survivors re-checked at the next {kv['age']} boundaries")
print(f"- GC allocations/request: {n_all / M:.1f}   bytes/request: {b_all / M:.0f}   distinct sites (merged by function chain): {len(sites)}")
print(f"- fiber-stack wipes: {kv['wipe_ok']} ok, {kv['wipe_miss']} missed, ~{kv['wiped_bytes_avg']} bytes wiped each; objects still tracked at exit: {kv['still_tracked']}\n")
print("| scope | per req | dead at GC#1 (raw) | + after stack wipe | + at GC#3 | **dead at end of request** | survivor dies at k+1 | dies by k+AGE | alive after AGE |")
print("|---|---|---|---|---|---|---|---|---|")
for label, sel in (("objects", sites), ("bytes", sites)):
    n, b, d, bb = agg(sel)
    if label == "objects":
        tot, x, per = n, d, f"{n / M:.1f}"
    else:
        tot, x, per = b, bb, f"{b / M:.0f} B"
    dead = x[0] + x[1] + x[2]
    print(f"| {label} | {per} | {pct(x[0], tot):.1f} % | {pct(x[1], tot):.1f} % | {pct(x[2], tot):.2f} % | **{pct(dead, tot):.1f} %** | {pct(x[3], tot):.1f} % | {pct(x[4], tot):.2f} % | {pct(x[5], tot):.2f} % |")
post = [s for s in sites if s["phase"] == 1]
if post:
    n, b, _, _ = agg(post)
    print(f"\n(post-send phase: {n / M:.2f} allocations/request)")

print("\n### Top allocation sites (by count)\n")
print("| allocs/req | bytes/req | dead at end of req | survive → die at k+1 | → later | → never | site (allocating fn ← caller ← caller) |")
print("|---|---|---|---|---|---|---|")
for s in sorted(sites, key=lambda s: (-s["n"], -s["bytes"]))[:int(os.environ.get("TOP", "30"))]:
    n = s["n"]; d = s["d"]
    print(f"| {n / M:.2f} | {s['bytes'] / M:.0f} | {pct(d[0] + d[1] + d[2], n):.0f} % | {d[3] / M:.2f} | {d[4] / M:.2f} | {d[5] / M:.2f} | {s['chain']}{' (post)' if s['phase'] else ''} |")

print("\n### Sites with survivors (alive after their request's boundary)\n")
A = int(kv.get("analyzed_requests", "0"))
print("\"held by heap\" = per analysed request, survivors reachable from a heap or static holder outside the request (the rest hang only from stale stack words).\n")
print("| survivors/req | allocs/req at site | bytes/req surviving | → die at k+1 | → later | → never | held by heap / req | site |")
print("|---|---|---|---|---|---|---|---|")
rows = []
for s in sites:
    d, b = s["d"], s["b"]
    surv = s["n"] - d[0] - d[1] - d[2]
    if surv > 0:
        rows.append((surv, s, b[3] + b[4] + b[5]))
for surv, s, sb in sorted(rows, key=lambda r: (-r[0], -r[2])):
    d = s["d"]
    print(f"| {surv / M:.2f} | {s['n'] / M:.2f} | {sb / M:.0f} | {d[3] / M:.2f} | {d[4] / M:.2f} | {d[5] / M:.2f} | {s['tesc'] / A if A else 0:.2f} | {s['chain']} |")

A = int(kv.get("analyzed_requests", "0"))
if A and edges:
    CAT = ["heap object", "stack of the conn fiber", "static data", "only other survivors of the request", "nothing found"]
    def hname(cat, h):
        if cat != 0:
            return CAT[cat]
        return "heap object allocated at " + (idx2key[h][1] if h in idx2key else "an untracked site")
    tot = sum(e[3] for e in edges)
    print(f"\n### What holds the survivors ({A} requests analysed, {tot / A:.1f} survivors/req)\n")
    print("Each survivor is classified by its strongest holder: heap object outside the request > stack > static data > other survivors.\n")
    print("| holder | survivors/req | bytes/req |")
    print("|---|---|---|")
    agg_h = {}
    for ss, cat, h, n, b in edges:
        key = hname(cat, h)
        agg_h.setdefault(key, [0, 0]); agg_h[key][0] += n; agg_h[key][1] += b
    for name, (n, b) in sorted(agg_h.items(), key=lambda x: -x[1][0]):
        print(f"| {name} | {n / A:.2f} | {b / A:.0f} |")
    print("\n| survivor site | holder | survivors/req |")
    print("|---|---|---|")
    agg_e = {}
    for ss, cat, h, n, b in edges:
        key = (idx2key[ss][1] if ss in idx2key else str(ss), hname(cat, h))
        agg_e[key] = agg_e.get(key, 0) + n
    for (sname, name), n in sorted(agg_e.items(), key=lambda x: -x[1]):
        print(f"| {sname} | {name} | {n / A:.2f} |")
if khits:
    tot = sum(n for n, _ in khits)
    print(f"\n### Stack words pointing at survivors, by frame ({tot / max(A, 1):.1f}/req)\n")
    print("| hits/req | frame |")
    print("|---|---|")
    for n, loc in sorted(khits, key=lambda x: -x[0]):
        print(f"| {n / max(A, 1):.2f} | {resolve(loc) if loc != '?' else '?'} |")
if A and "closure_heap_n" in kv:
    hn, hb = int(kv["closure_heap_n"]), int(kv["closure_heap_bytes"])
    sn, sb = int(kv["closure_stack_n"]), int(kv["closure_stack_bytes"])
    nn, nb = int(kv["closure_none_n"]), int(kv["closure_none_bytes"])
    print("\n### Survivors by transitive root (per analysed request)\n")
    print("| rooted in | survivors/req | bytes/req | % of all allocs | % of all bytes |")
    print("|---|---|---|---|---|")
    for label, n, b in (("heap/static holder outside the request (true escape)", hn, hb),
                        ("only stale stack words (conservative noise)", sn, sb),
                        ("nothing scanned (registers, other roots)", nn, nb)):
        print(f"| {label} | {n / A:.2f} | {b / A:.0f} | {pct(n / A, n_all / M):.1f} % | {pct(b / A, b_all / M):.1f} % |")
