#!/usr/bin/env python3
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The stage-1 reading of the anchor-miss campaign (#59), by #5's rule.

The rule is the one pre-registered on #5
(https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757193490,
accepted 2026-11-10; S-F10 added 2026-11-24,
https://github.com/swarm-routing/Termite/issues/5#issuecomment-7142498594):

- the contrast is the highest speed minus the lowest, a Welch difference of
  means with a 95 % CI on Welch-Satterthwaite df;
- gated, both required: PDR (``##RUN##`` ``pdr``) and the mean hop count of
  delivered data (``hopsMean``);
- PASS = PDR falls with its CI below 0 and hops rise with their CI above 0;
  WRONG-WAY = either moves the other way with its CI excluding 0; MISS =
  anything else;
- reported, not gated: the Termite - AODV difference on the same seed, the
  middle speeds, and the TTL-expiry and MAC shares of ``##DROPID##``.

Statistics stay scripted (sim-tools golden rule 13): ``##RUN##`` rows go
through swarm-routing/sim-tools' ``bench_parse.parse_runs`` and every
interval through its ``stats_util`` (``sample_sd``, ``t975``, ``t_ci``,
``wilcoxon``), imported from the checkout given with ``--sim-tools``
(its ``python/`` directory).

Where hopsMean comes from. The harness prints ``hopsMean`` as the last field
of ``##ROUTE##`` only when its path hook saw the arm's (flow, seq) pairs
(``routeValid``, sim-tools ``routing-bench-run.cc``); Termite's header sits
after the UDP header (#95), the hook sees nothing, and the row is absent for
``termite`` (absence, not zero). The same per-seed quantity, the mean IP-TTL
hop count over the seed's delivered packets, is on ``##COMMON##``: fields
``nSelf nCommon p99c meanc p99s hopsCommon hopsSurplus`` give
``(nCommon * hopsCommon + (nSelf - nCommon) * hopsSurplus) / nSelf``. The
script uses ``##ROUTE##`` when it is there, ``##COMMON##`` otherwise, and on
every seed that has both (the AODV rows) prints the largest difference
between the two, so the substitution is checked on the data.

The two are not the same quantity by construction. ``hopsMean`` averages
every sink delivery (``LocalDeliver``), a duplicate delivery of one
(flow, seq) included; ``##COMMON##`` averages one hop count per (flow, seq),
the last delivery's. Termite does not suppress a duplicate at the
destination (``core/termite-router.cc``: any addressed copy whose key it has
not forwarded is delivered), so the two can differ on its rows. The cells
hold no per-seed ``hopsMean`` for ``termite`` and no hop count of a
duplicate copy, so the per-delivery mean cannot be rebuilt per seed. What the
harness does print is its own ``hopsMean`` per job, on
``# paths <arm> ... hopsMean=`` (the mean over the job's seeds, two
decimals). The script checks every ``##COMMON##``-sourced seed against it:
the mean of the job's reconstructed values must equal the harness's job
value within its rounding (``HOP_TOL``). A seed with no such check, or in a
job that fails it, has no gated hop value, and its run's verdict is
UNAVAILABLE (see coverage below).

Coverage. A registered verdict needs the registered sample: every arm of a
run on exactly its seeds (``SEEDS``), each seed with both gated metrics. A
run with less is reported as UNAVAILABLE, with the reasons, and no outcome
row or hypothesis reading is taken from it.

The TTL-expiry and MAC shares. #5 reads them as ``termTtl`` and
``termMac + termTx`` over the terminal-fate counters of ``##DROPID##``. Those
counters exist only on the arms the harness tracks packet fates for
(``g_fateOn``); a cell whose rows lack them gets the share printed as not
measured, with the job-level ``# drops`` values (one line per job, no
per-seed value, no CI) next to it.

Usage:
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python \\
        --cells .campaign/anchor-miss-609a069/cells --generation anchor-miss-609a069
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python --self-test
"""

import argparse
import math
import os
import re
import sys
import tempfile

# The cells of tools/bench/campaigns/anchor-miss-609a069.yaml and the seeds
# #59 registered for each (comment 7348563190).
S_CELLS = (("s25", 25), ("s50", 50), ("s125", 125), ("s250", 250))
P_CELLS = (("p1", 1), ("p20", 20))
SF10_CELLS = (("sf10-25", 25), ("sf10-250", 250))
SEEDS = {"S": range(1, 26), "P": range(1, 31), "SF10": range(1, 26)}

# v2.5.0's AntHocNet arm, 20 - 1 m/s, as #5 recomputed it from the committed
# rows (section 0 of the pre-registration). H2a and H3 compare against these.
V250 = {
    "pdr_delta": -4.91,
    "pdr_ci": (-10.37, 0.55),
    "hops_ci": (-0.38, 2.96),
    "pdr_1ms": 47.45,
}
H1_TTL_FLOOR = 40.0  # %, #5 H1 pass/fail clause 1
# The job-level '# paths ... hopsMean=' prints two decimals (half-unit 0.005)
# and ##COMMON##'s hopsCommon/hopsSurplus three (at most 0.0005 per seed).
HOP_TOL = 0.0055
UNAVAILABLE = "UNAVAILABLE"

RUN = re.compile(r"^##RUN##\s+(\d+)\s+([A-Za-z][\w-]*)\s")
PATHS = re.compile(r"^#\s+paths\s+([A-Za-z][\w-]*)\s.*\bhopsMean=([0-9.]+)")
ROUTE = re.compile(r"^##ROUTE##\s+(\d+)\s+([A-Za-z][\w-]*)\s+(.+)$")
COMMON = re.compile(r"^##COMMON##\s+(\d+)\s+([A-Za-z][\w-]*)\s+(.+)$")
DROPID = re.compile(r"^##DROPID##\s+(\d+)\s+([A-Za-z][\w-]*)\s+(.+)$")
DROPS = re.compile(r"^#\s+drops\s+([A-Za-z][\w-]*)\s+(.+?)(?:\s+\[.*\])?\s*$")
PROV = re.compile(r"^##PROV##\s+(.+)$")
TERMINAL = (
    "delivered",
    "termMac",
    "termRoute",
    "termTtl",
    "termOther",
    "termTx",
    "termAtNode",
    "unseen",
)


def load_readers(path):
    """bench_parse and stats_util from a sim-tools python/ directory (the ns3_tool package)."""
    path = os.path.abspath(path)
    if os.path.basename(path) == "ns3_tool":
        path = os.path.dirname(path)
    if not os.path.isfile(os.path.join(path, "ns3_tool", "bench_parse.py")):
        sys.exit(f"anchor_miss_verdict: no ns3_tool/bench_parse.py under {path}")
    sys.path.insert(0, path)
    from ns3_tool import bench_parse, stats_util

    return bench_parse, stats_util


def kv(text):
    return dict(x.split("=", 1) for x in text.split() if "=" in x)


def parse_cell(text, bp):
    """{arm: {seed: {pdr, hops, hops_src, hops_ok, ttl, mac}}}, drops, PROV, hop check, job checks.

    The job checks: one (arm, seeds, harness hopsMean, reconstructed mean, ok)
    per '# paths' line, over the ##COMMON##-sourced seeds of that job.
    """
    arms = {
        a: {s: {"pdr": r["pdr"]} for s, r in rr.items()} for a, rr in bp.parse_runs(text).items()
    }
    route, common = {}, {}
    drops, prov = {}, []
    job_seeds, paths = {}, []
    for line in text.splitlines():
        if m := RUN.match(line):
            job_seeds.setdefault(m.group(2), []).append(int(m.group(1)))
        elif m := PATHS.match(line):
            paths.append((m.group(1), job_seeds.pop(m.group(1), []), float(m.group(2))))
        elif m := ROUTE.match(line):
            route[(m.group(2), int(m.group(1)))] = float(m.group(3).split()[7])
        elif m := COMMON.match(line):
            f = m.group(3).split()
            n_self, n_common = int(f[0]), int(f[1])
            hc = 0.0 if f[5] == "na" else float(f[5])
            hs = 0.0 if f[6] == "na" else float(f[6])
            if n_self > 0 and f[5] != "na":
                common[(m.group(2), int(m.group(1)))] = (
                    n_common * hc + (n_self - n_common) * hs
                ) / n_self
        elif m := DROPID.match(line):
            d = kv(m.group(3))
            row = arms.get(m.group(2), {}).get(int(m.group(1)))
            if row is not None and all(k in d for k in TERMINAL):
                term = sum(float(d[k]) for k in TERMINAL)
                if term > 0:
                    row["ttl"] = 100.0 * float(d["termTtl"]) / term
                    row["mac"] = 100.0 * (float(d["termMac"]) + float(d["termTx"])) / term
        elif m := DROPS.match(line):
            d = kv(m.group(2))
            drops.setdefault(m.group(1), []).append(
                {k: float(d[k]) for k in ("ttl", "mac") if k in d}
            )
        elif m := PROV.match(line):
            prov.append(kv(m.group(1)))
    check = []
    for (arm, seed), row in ((k, arms.get(k[0], {}).get(k[1])) for k in set(route) | set(common)):
        if row is None:
            continue
        if (arm, seed) in route:
            row["hops"], row["hops_src"] = route[(arm, seed)], "ROUTE"
            if (arm, seed) in common:
                check.append(abs(route[(arm, seed)] - common[(arm, seed)]))
        else:
            row["hops"], row["hops_src"] = common[(arm, seed)], "COMMON"
    for arm, rows in arms.items():
        for row in rows.values():
            row["hops_ok"] = row.get("hops_src") == "ROUTE"
    jobs = []
    for arm, seeds, harness in paths:
        rows = arms.get(arm, {})
        sel = [s for s in seeds if rows.get(s, {}).get("hops_src") == "COMMON"]
        if not sel:
            continue
        recon = mean([rows[s]["hops"] for s in sel])
        ok = abs(recon - harness) <= HOP_TOL
        for s in sel:
            rows[s]["hops_ok"] = ok
        jobs.append((arm, sel, harness, recon, ok))
    return arms, drops, prov, check, jobs


def mean(xs):
    return sum(xs) / len(xs)


def welch(lo, hi, su):
    """hi - lo: (delta, ci_lo, ci_hi, df); None when a side has < 2 values."""
    if len(lo) < 2 or len(hi) < 2:
        return None
    va, vb = su.sample_sd(lo) ** 2 / len(lo), su.sample_sd(hi) ** 2 / len(hi)
    d = mean(hi) - mean(lo)
    if va + vb == 0:
        return d, d, d, float(len(lo) + len(hi) - 2)
    df = (va + vb) ** 2 / (va**2 / (len(lo) - 1) + vb**2 / (len(hi) - 1))
    h = su.t975(max(df, 1.0)) * math.sqrt(va + vb)
    return d, d - h, d + h, df


def fmt(x, nd=2, sign=True):
    return f"{x:+.{nd}f}" if sign else f"{x:.{nd}f}"


def fmt_ci(w, nd=2):
    if w is None:
        return "n/a (fewer than 2 values on a side)"
    d, lo, hi, df = w
    return f"{fmt(d, nd)} [{fmt(lo, nd)}, {fmt(hi, nd)}] (df {df:.1f})"


def rule(wp, wh):
    """#5's decision rule on (PDR, hops) Welch contrasts."""
    if wp is None or wh is None:
        return "UNDECIDED"
    if wp[1] > 0 or wh[2] < 0:
        return "WRONG-WAY"
    if wp[2] < 0 and wh[1] > 0:
        return "PASS"
    return "MISS"


def values(cell, arm, metric):
    return [r[metric] for _, r in sorted(cell.get(arm, {}).items()) if metric in r]


FAMILIES = (
    ("S", S_CELLS, ("termite", "aodv")),
    ("P", P_CELLS, ("termite",)),
    ("SF10", SF10_CELLS, ("termite",)),
)


def coverage(cells):
    """{family: [reason, ...]}: what keeps each run from its registered sample (empty = complete)."""
    out = {}
    for fam, cl, arms in FAMILIES:
        want = set(SEEDS[fam])
        why = []
        for name, _ in cl:
            for arm in arms:
                rows = cells.get(name, {}).get(arm, {})
                got = set(rows)
                if got != want:
                    miss, extra = sorted(want - got), sorted(got - want)
                    why.append(
                        f"{name} {arm}: seeds missing {miss or '-'}, unregistered {extra or '-'}"
                    )
                no_pdr = sorted(s for s in got & want if "pdr" not in rows[s])
                no_hops = sorted(s for s in got & want if "hops" not in rows[s])
                unchecked = sorted(
                    s for s in got & want if "hops" in rows[s] and not rows[s].get("hops_ok")
                )
                if no_pdr:
                    why.append(f"{name} {arm}: no pdr on seeds {no_pdr}")
                if no_hops:
                    why.append(f"{name} {arm}: no hops on seeds {no_hops}")
                if unchecked:
                    why.append(
                        f"{name} {arm}: ##COMMON## hops not confirmed by the harness's job hopsMean on seeds {unchecked}"
                    )
        out[fam] = why
    return out


class Reading:
    def __init__(self, cells, su, out):
        self.cells, self.su, self.out = cells, su, out

    def p(self, s=""):
        self.out.append(s)

    def seeds_line(self, name, cell, arm, expect):
        got = sorted(cell.get(arm, {}))
        hops = [s for s in got if "hops" in cell[arm][s]]
        src = sorted({cell[arm][s]["hops_src"] for s in hops})
        note = "" if got == list(expect) else f"  EXPECTED {expect.start}..{expect.stop - 1}"
        self.p(
            f"  {name} {arm}: seeds {got[0] if got else '-'}..{got[-1] if got else '-'} "
            f"(n={len(got)}), hops on {len(hops)} from {'/'.join(src) or '-'}{note}"
        )

    def per_speed(self, family, arm):
        self.p(f"  {arm}: per speed, mean ± SD (n)")
        for name, speed in family:
            c = self.cells[name]
            row = []
            for metric, nd in (("pdr", 2), ("hops", 3)):
                v = values(c, arm, metric)
                row.append(
                    f"{metric} {mean(v):.{nd}f} ± {self.su.sample_sd(v):.{nd}f} ({len(v)})"
                    if v
                    else f"{metric} -"
                )
            self.p(f"    {speed:>4} m/s  " + "   ".join(row))

    def contrast(self, label, lo, hi, arm, fam):
        wp = welch(values(lo, arm, "pdr"), values(hi, arm, "pdr"), self.su)
        wh = welch(values(lo, arm, "hops"), values(hi, arm, "hops"), self.su)
        v = rule(wp, wh)
        if self.missing[fam]:
            v = f"{UNAVAILABLE} (incomplete sample, see Coverage)"
        self.p(f"  {label} {arm}: PDR Δ {fmt_ci(wp)} pp; hops Δ {fmt_ci(wh, 3)} -> {v}")
        return (UNAVAILABLE if self.missing[fam] else v), wp, wh

    def shares(self, label, cell, arm):
        for metric, name in (("ttl", "TTL-expiry"), ("mac", "MAC")):
            v = values(cell, arm, metric)
            if v:
                self.p(
                    f"    {label} {arm} {name} share (##DROPID##): {mean(v):.2f} ± {self.su.sample_sd(v):.2f} % (n={len(v)})"
                )
            else:
                jobs = [d[metric] for d in self.drops[label].get(arm, []) if metric in d]
                jl = (
                    f"job-level '# drops {metric}=' mean {mean(jobs):.2f} % over {len(jobs)} job(s), no CI"
                    if jobs
                    else "no '# drops' line"
                )
                self.p(
                    f"    {label} {arm} {name} share: not measured per seed (no terminal fates on ##DROPID##); {jl}"
                )

    def paired(self, label, cell, metric, nd):
        t, a = cell.get("termite", {}), cell.get("aodv", {})
        d = [
            t[s][metric] - a[s][metric]
            for s in sorted(set(t) & set(a))
            if metric in t[s] and metric in a[s]
        ]
        if len(d) < 2:
            return d
        m, h = self.su.t_ci(d)
        n, _, p, how = self.su.wilcoxon(d)
        ps = "-" if p is None else f"{p:.3g}"
        self.p(
            f"    {label} {metric}: {fmt(m, nd)} [{fmt(m - h, nd)}, {fmt(m + h, nd)}] (n={len(d)}), Wilcoxon p {ps} ({how})"
        )
        return d


def h1b_reading(s_v, f_v, manip, stage2):
    """#5's 2026-11-24 reading of S-F10 next to S."""
    if UNAVAILABLE in (s_v, f_v):
        return f"{UNAVAILABLE} (S {s_v}, S-F10 {f_v}: incomplete sample)"
    if not manip:
        return "NOT READ: the manipulation check failed, so S is not evidence on H1"
    if s_v == "PASS" and f_v == "MISS":
        return "SUPPORTED: S passes, S-F10 misses (F = 10 a contributor)"
    if s_v == "PASS" and f_v == "PASS":
        return "NOT SUPPORTED: both pass (F is not the cause)"
    if s_v == "MISS" and f_v == "PASS":
        return "QUESTIONS THE DEFAULT: S misses, S-F10 passes (to the maintainer; the default is not changed after looking)"
    return f"NOT DECIDED: the 2026-11-24 reading has no row for S {s_v}, S-F10 {f_v}; stage 2 F1: {stage2}"


def h2a_reading(s_v, s_p, manip):
    """H2(a): S passes and its PDR fall exceeds v2.5.0's in magnitude."""
    if s_v == UNAVAILABLE:
        return f"{UNAVAILABLE} (S incomplete sample)"
    if not manip:
        return "NOT READ: the manipulation check failed, so S is not evidence"
    if s_v == "PASS":
        big = s_p[0] < V250["pdr_delta"]
        return (
            "SUPPORTED" if big else "NOT SUPPORTED"
        ) + f" (S passes; PDR fall {fmt(s_p[0])} pp against v2.5.0's {fmt(V250['pdr_delta'])} pp)"
    return f"NOT SUPPORTED (S {s_v}; the clause needs S to pass)"


def outcome_row(s_v, p_v, manip):
    """The row of #5's outcome table the stage-1 verdicts select."""
    if s_v == UNAVAILABLE:
        return "no registered outcome: S's verdict is UNAVAILABLE (incomplete sample, see Coverage)"
    if not manip:
        return "AODV does not fall: a scenario failure; S is not evidence; revisit the scenario (MAC at 250 m/s, link-change check) before any further runs"
    if s_v == "WRONG-WAY":
        return "WRONG-WAY: an arm defect; fix the arm in #6, no re-run of the AntHocNet arm"
    if p_v == UNAVAILABLE:
        return f"no registered outcome: S {s_v}, P's verdict is UNAVAILABLE (incomplete sample, see Coverage)"
    if s_v == "PASS" and p_v == "PASS":
        return "S PASS, P PASS: H3, the v2.5.0 miss was power; S becomes the Termite anchor (H1 still scored on #6's run)"
    if s_v == "PASS" and p_v == "MISS":
        return "S PASS, P MISS: H2a (plus power); S becomes the anchor; the sheet records the speed deviation as the cause"
    if s_v == "MISS" and p_v == "PASS":
        return "S MISS, P PASS: saturation or a high-speed arm failure; stage 2 (F1, T32), read the TTL and MAC shares at 250 m/s"
    if s_v == "MISS" and p_v == "MISS":
        return "S MISS, P MISS: not power, not speed alone (H1 or H2b); stage 2, a probe that passes names the factor"
    return f"S {s_v}, P {p_v}: no row of #5's table"


def read(cells, drops, su, checks, jobs):
    out = []
    r = Reading(cells, su, out)
    r.drops = drops
    r.missing = coverage(cells)
    p = r.p
    if checks:
        p(
            f"hopsMean source check: ##ROUTE## vs ##COMMON## on {len(checks)} seed(s) with both, max |Δ| {max(checks):.4f} hops"
        )
    else:
        p("hopsMean source check: no seed has both ##ROUTE## and ##COMMON##")
    if jobs:
        bad = [j for j in jobs if not j[4]]
        worst = max(abs(j[3] - j[2]) for j in jobs)
        p(
            f"hopsMean job check: ##COMMON##-sourced seeds against the harness's '# paths ... hopsMean=' on {len(jobs)} job(s) "
            f"({sum(len(j[1]) for j in jobs)} seed(s)), max |Δ| {worst:.4f} hops (tolerance {HOP_TOL}), {len(bad)} failing"
        )
        for arm, sel, harness, recon, _ in bad:
            p(
                f"  FAILING: {arm} seeds {sel[0]}..{sel[-1]}: reconstructed {recon:.4f} against the harness's {harness:.2f}"
            )
    else:
        p("hopsMean job check: no ##COMMON##-sourced seed has a '# paths ... hopsMean=' line")
    p()
    p("Seeds")
    for fam, cl, arms in FAMILIES:
        for name, _ in cl:
            for arm in arms:
                r.seeds_line(name, cells[name], arm, SEEDS[fam])
    p()
    p(
        "Coverage (the registered sample: every arm on exactly its seeds, both gated metrics on each)"
    )
    for fam, _, _ in FAMILIES:
        why = r.missing[fam]
        p(f"  {fam}: {'complete' if not why else 'INCOMPLETE, verdict ' + UNAVAILABLE}")
        for w in why:
            p(f"    {w}")
    p()

    # S: the anchor.
    p("S: fixed speed (--speedMin = --speed), default Sensitivity; 250 - 25 m/s, Welch")
    for arm in ("termite", "aodv"):
        r.per_speed(S_CELLS, arm)
    s_v, s_p, s_h = r.contrast("S 250-25", cells["s25"], cells["s250"], "termite", "S")
    a_v, a_p, a_h = r.contrast("S 250-25", cells["s25"], cells["s250"], "aodv", "S")
    p("  reported, not gated: Termite - AODV paired by seed")
    dd = {}
    for name, speed in S_CELLS:
        for metric, nd in (("pdr", 2), ("hops", 3)):
            dd[(speed, metric)] = r.paired(f"{speed:>4} m/s", cells[name], metric, nd)
    for metric, nd, unit in (("pdr", 2, " pp"), ("hops", 3, "")):
        w = welch(dd[(25, metric)], dd[(250, metric)], su)
        p(
            f"    difference-in-differences {metric} (250 - 25 m/s, Welch on the per-seed differences): {fmt_ci(w, nd)}{unit}"
        )
    for name, _ in (S_CELLS[0], S_CELLS[-1]):
        for arm in ("termite", "aodv"):
            r.shares(name, cells[name], arm)
    p()

    # P: v2.5.0's cells verbatim.
    p("P: v2.5.0's lines (speed U(1, S)); 20 - 1 m/s, Welch")
    r.per_speed(P_CELLS, "termite")
    p_v, p_p, p_h = r.contrast("P 20-1", cells["p1"], cells["p20"], "termite", "P")
    p1 = values(cells["p1"], "termite", "pdr")
    if p1:
        p(
            f"  version drift (reported): P 1 m/s PDR {mean(p1):.2f} % against v2.5.0's {V250['pdr_1ms']:.2f} % (AntHocNet's arm, ns-3.42)"
        )
    for name, _ in P_CELLS:
        r.shares(name, cells[name], "termite")
    p()

    # S-F10.
    p("S-F10: S's endpoints at Sensitivity = 10; 250 - 25 m/s, Welch, next to S")
    r.per_speed(SF10_CELLS, "termite")
    f_v, f_p, f_h = r.contrast(
        "S-F10 250-25", cells["sf10-25"], cells["sf10-250"], "termite", "SF10"
    )
    for name, sp in SF10_CELLS:
        s_name = f"s{sp}"
        for metric, nd in (("pdr", 2), ("hops", 3)):
            w = welch(
                values(cells[s_name], "termite", metric), values(cells[name], "termite", metric), su
            )
            p(f"  reported: F=10 minus default at {sp} m/s, {metric}: {fmt_ci(w, nd)}")
    for name, _ in SF10_CELLS:
        r.shares(name, cells[name], "termite")
    p()

    # Verdicts.
    p("Verdicts (stage 1)")
    manip = s_v != UNAVAILABLE and a_p is not None and a_p[2] < 0
    mtxt = UNAVAILABLE if s_v == UNAVAILABLE else ("YES" if manip else "NO")
    p(f"  anchor rule, S (termite, 250 - 25 m/s): {s_v}")
    p(f"  manipulation check, AODV PDR in S falls with CI excluding 0: {mtxt} ({fmt_ci(a_p)} pp)")
    p(
        "  manipulation check, link-state-change rate against Table 4.2: NOT RUN (needs --dumpTrace of seed 1; not in the stage-1 cells)"
    )
    p(f"  P (termite, 20 - 1 m/s, v2.5.0's rule unchanged): {p_v}")
    p(f"  S-F10 (termite, Sensitivity 10, 250 - 25 m/s): {f_v}")
    p()
    if s_v != UNAVAILABLE and not manip:
        p(
            "  H1 and H2(a): NOT READ. AODV does not fall in S, so the scaled cells did not stress routing (#5 manipulation check); S is not evidence on H1 or H3 (H3 is read from P alone)."
        )
    # H1
    if s_v == UNAVAILABLE:
        c1 = f"{UNAVAILABLE} (S incomplete sample)"
    elif not manip:
        c1 = "NOT READ (manipulation check failed)"
    elif s_v == "MISS":
        c1 = "HOLDS (S misses)"
    elif s_v == "PASS":
        tt = [values(cells[n], "termite", "ttl") for n, _ in (S_CELLS[0], S_CELLS[-1])]
        if all(tt):
            w = welch(tt[0], tt[1], su)
            flat = w[1] <= 0 <= w[2]
            c1 = "HOLDS" if flat and min(mean(tt[0]), mean(tt[1])) >= H1_TTL_FLOOR else "FAILS"
            c1 += f" (TTL share {mean(tt[0]):.2f} / {mean(tt[1]):.2f} %, Δ {fmt_ci(w)})"
        else:
            c1 = "UNDECIDABLE from these cells (S passes; the per-seed TTL-expiry share is not measured for this arm)"
    elif s_v == "WRONG-WAY":
        c1 = "n/a: S is WRONG-WAY, an arm defect (#5 outcome table)"
    else:
        c1 = f"UNDECIDABLE (S {s_v})"
    p(
        f"  H1 clause 1 (S misses, or passes with the TTL share >= {H1_TTL_FLOOR:.0f} % and flat): {c1}"
    )
    if s_v == "MISS" and manip:
        stage2 = "WAITS for stage 2"
    elif s_v == "MISS" or (s_v != UNAVAILABLE and not manip):
        stage2 = "NOT REACHED: the manipulation check failed; the scenario is revisited first"
    else:
        stage2 = f"NOT REACHED: stage 2 is pre-registered on an S miss only, and S is {s_v}"
    p(
        "  H1 clause 2 (a stage-2 probe, or #6's arm, passes where the baseline did not, "
        f"or cuts the TTL share at 25 m/s): {stage2} (F1, T32)"
    )
    if manip:
        h1a = f"this arm's S is {s_v}; the TTL-share half is UNDECIDABLE (no AntHocNet-arm S cell, no per-seed TTL share here)"
    else:
        h1a = (
            f"{UNAVAILABLE} (S incomplete sample)"
            if s_v == UNAVAILABLE
            else "NOT READ (manipulation check failed)"
        )
    p(
        "  H1(a) (#6's arm passes S where the AntHocNet arm missed, with a lower TTL share at 25 m/s): "
        + h1a
    )
    p(f"  H1(b) via S-F10 (2026-11-24 reading): {h1b_reading(s_v, f_v, manip, stage2)}")
    # H2
    p(
        f"  H2(a) (S passes and its PDR fall exceeds v2.5.0's in magnitude): {h2a_reading(s_v, s_p, manip)}"
    )
    p(f"  H2(b) (the all-senders cell passes where S missed): {stage2} (ALL, needs its fixture PR)")
    # H3
    if p_v == UNAVAILABLE:
        h3 = f"{UNAVAILABLE} (P incomplete sample)"
    elif p_v == "PASS":
        h3 = "SUPPORTED (P passes the v2.5.0 rule unchanged)"
    elif p_v == "MISS" and p_p is not None and p_h is not None:
        inside = (
            V250["pdr_ci"][0] <= p_p[0] <= V250["pdr_ci"][1]
            and V250["hops_ci"][0] <= p_h[0] <= V250["hops_ci"][1]
        )
        h3 = (
            "REJECTED as the sole cause (P misses with both point estimates inside v2.5.0's CIs)"
            if inside
            else "NOT SUPPORTED (P misses; a point estimate lies outside v2.5.0's CIs, so neither #5 clause applies)"
        )
    else:
        h3 = f"NOT SUPPORTED (P {p_v})"
    p(f"  H3 (P passes the v2.5.0 rule): {h3}")
    p()
    # #5 outcome table.
    p(f"  #5 outcome table: {outcome_row(s_v, p_v, manip)}")
    if s_v == "WRONG-WAY" and a_v == "WRONG-WAY":
        p(
            "  note (reported, not a verdict): AODV, the manipulation-check arm, also moves the other way "
            f"under the same rule (hops Δ {fmt_ci(a_h, 3)}); #5's table reads WRONG-WAY as an arm defect "
            "and has no row for a comparator that does the same"
        )
    p(
        "  Stage 2 runs only on an S miss, each as its own pre-registered dispatch, on the maintainer's decision."
    )
    return out


def load(cells_dir, generation, bp):
    cells, drops, provs, checks, jobs = {}, {}, [], [], []
    for name, _ in S_CELLS + P_CELLS + SF10_CELLS:
        f = os.path.join(cells_dir, f"{name}-{generation}.txt")
        if not os.path.isfile(f):
            sys.exit(f"anchor_miss_verdict: missing cell {f}")
        with open(f, encoding="utf-8") as fh:
            arms, dr, prov, check, job = parse_cell(fh.read(), bp)
        cells[name], drops[name] = arms, dr
        provs += prov
        checks += check
        jobs += job
    return cells, drops, provs, checks, jobs


def prov_lines(provs):
    out = []
    for key in ("commit", "image", "base_tag", "modules"):
        vals = sorted({p.get(key, "-") for p in provs})
        out.append(f"##PROV## {key} ({len(provs)} job(s)): " + " | ".join(vals))
    return out


# --- self-test ---------------------------------------------------------------


def _fixture_cell(arms, seeds, pdr, hops, route_arms=(), paths_shift=None):
    """One job per arm. paths_shift: {arm: shift} of the job's '# paths' hopsMean
    from the per-seed values (a duplicate delivery the reconstruction misses);
    an arm missing from it gets no '# paths' line."""
    if paths_shift is None:
        paths_shift = {a: 0.0 for a in arms}
    lines = []
    for arm in arms:
        for i, s in enumerate(seeds):
            pv, hv = pdr[arm][i], hops[arm][i]
            lines.append(f"##RUN## {s} {arm} {pv} 40.0 1000.0 5.0 0.5 60.0 inf inf 0.3")
            n_self, n_c = 1000, 400
            hs = (hv * n_self - n_c * 2.0) / (n_self - n_c)
            lines.append(f"##COMMON## {s} {arm} {n_self} {n_c} 500.0 30.0 900.0 2.000 {hs:.6f}")
            if arm in route_arms:
                lines.append(f"##ROUTE## {s} {arm} 1.0 2.0 0 0.3 2.0 100 {hv:.4f} {hv:.4f}")
    for arm in arms:
        if arm in paths_shift:
            hm = mean(hops[arm][: len(seeds)]) + paths_shift[arm]
            lines.append(
                f"# paths {arm} divUsed=2.0 divMax=9.0 entropyBits=0.5 windowS=10.0 hopsMean={hm:.2f} hopsMax=9.0"
            )
    lines.append(
        "# drops termite pdr=30 route=1 queue=0 mac=20.00 chan=50 ttl=0.00 sum=101 other=0 [route: setup=- reconv=- repair=-]"
    )
    lines.append(
        "##PROV## commit=abc image=img@sha256:0 base_tag=img:t modules=swarm-core@1,termite@abc"
    )
    return "\n".join(lines) + "\n"


def _fixture_run(bp, su, aodv_falls=True, s250_seeds=26, s250_shift=None):
    """Write the eight cells, read them; (cells, checks, jobs, text).

    Default: S passes for termite (PDR falls 10 pp, hops rise 1), AODV falls
    (or stays flat with aodv_falls=False), P and S-F10 miss (flat).
    s250_seeds: the s250 cell holds seeds 1..s250_seeds-1; s250_shift: its
    '# paths' shift per arm (see _fixture_cell)."""
    gen = "selftest"
    s5 = list(range(1, 26))
    lo = [30.0 + (i % 5) * 0.4 for i in range(25)]
    with tempfile.TemporaryDirectory() as d:

        def put(name, text):
            with open(os.path.join(d, f"{name}-{gen}.txt"), "w", encoding="utf-8") as fh:
                fh.write(text)

        for name, sp in S_CELLS:
            k = (sp - 25) / 225
            last = name == "s250"
            put(
                name,
                _fixture_cell(
                    ("termite", "aodv"),
                    list(range(1, s250_seeds)) if last else s5,
                    {
                        "termite": [x - 10 * k for x in lo],
                        "aodv": [x + 10 - (12 * k if aodv_falls else 0) for x in lo],
                    },
                    {
                        "termite": [2.5 + k + (i % 3) * 0.05 for i in range(25)],
                        "aodv": [2.6 + (i % 4) * 0.05 for i in range(25)],
                    },
                    route_arms=("aodv",),
                    paths_shift=s250_shift if last else None,
                ),
            )
        s30 = list(range(1, 31))
        flat = [30.0 + (i % 6) for i in range(30)]
        for name, _ in P_CELLS:
            put(
                name,
                _fixture_cell(
                    ("termite",),
                    s30,
                    {"termite": flat},
                    {"termite": [3.0 + (i % 5) * 0.1 for i in range(30)]},
                ),
            )
        for name, _ in SF10_CELLS:
            put(
                name,
                _fixture_cell(
                    ("termite",),
                    s5,
                    {"termite": lo},
                    {"termite": [2.5 + (i % 3) * 0.05 for i in range(25)]},
                ),
            )
        cells, drops, _, checks, jobs = load(d, gen, bp)
        text = "\n".join(read(cells, drops, su, checks, jobs))
    return cells, checks, jobs, text


def _has(text, items, absent=()):
    for m in items:
        assert m in text, f"self-test: missing {m!r} in:\n{text}"
    for m in absent:
        assert m not in text, f"self-test: unexpected {m!r} in:\n{text}"


def self_test(bp, su):
    cells, checks, jobs, text = _fixture_run(bp, su)
    hc = cells["s250"]["termite"][1]
    assert hc["hops_src"] == "COMMON" and abs(hc["hops"] - 3.5) < 1e-6, hc
    assert cells["s25"]["aodv"][1]["hops_src"] == "ROUTE"
    assert max(checks) < 1e-3, checks
    must = [
        "S 250-25 termite: PDR Δ -10.00",
        "-> PASS",
        "anchor rule, S (termite, 250 - 25 m/s): PASS",
        "manipulation check, AODV PDR in S falls with CI excluding 0: YES",
        "P (termite, 20 - 1 m/s, v2.5.0's rule unchanged): MISS",
        "S-F10 (termite, Sensitivity 10, 250 - 25 m/s): MISS",
        "H1(b) via S-F10 (2026-11-24 reading): SUPPORTED",
        "H2(a) (S passes and its PDR fall exceeds v2.5.0's in magnitude): SUPPORTED",
        "H1 clause 1 (S misses, or passes with the TTL share >= 40 % and flat): UNDECIDABLE",
        "S PASS, P MISS: H2a",
        "not measured per seed",
        "S: complete",
        "P: complete",
        "SF10: complete",
        "0 failing",
    ]
    _has(text, must, absent=(UNAVAILABLE,))
    assert all(j[4] for j in jobs) and len(jobs) == 8, jobs

    # Fix 1: the ##COMMON## hops must match the harness's job hopsMean. A job
    # whose '# paths' value is 0.05 off (duplicate deliveries the per-key
    # reconstruction misses), or with no '# paths' line, has no gated hops.
    _, _, jobs, text = _fixture_run(bp, su, s250_shift={"termite": 0.05, "aodv": 0.0})
    assert [j[4] for j in jobs if j[0] == "termite"].count(False) == 1, jobs
    _has(
        text,
        [
            "1 failing",
            "FAILING: termite seeds 1..25",
            "S: INCOMPLETE, verdict UNAVAILABLE",
            "not confirmed by the harness's job hopsMean on seeds [1, 2,",
            "anchor rule, S (termite, 250 - 25 m/s): UNAVAILABLE",
            "#5 outcome table: no registered outcome: S's verdict is UNAVAILABLE",
        ],
        absent=("S PASS, P MISS",),
    )
    _, _, _, text = _fixture_run(bp, su, s250_shift={"aodv": 0.0})
    _has(text, ["S: INCOMPLETE", "anchor rule, S (termite, 250 - 25 m/s): UNAVAILABLE"])
    # The duplicate-delivery case of the review: deliveries A at 2 hops, A
    # again at 6, B at 4: hopsMean 4, the per-key (last) reconstruction 5.
    arms, _, _, _, jb = parse_cell(
        "##RUN## 1 termite 50.0 40.0 1000.0 5.0 0.5 60.0 inf inf 0.3\n"
        "##COMMON## 1 termite 2 1 1.0 1.0 1.0 6.000 4.000\n"
        "# paths termite hopsMean=4.00 hopsMax=6.0\n",
        bp,
    )
    assert abs(arms["termite"][1]["hops"] - 5.0) < 1e-9 and not arms["termite"][1]["hops_ok"], jb

    # Fix 2: AODV flat in S: the S-dependent readings are not read, the
    # descriptive contrast and the scenario-failure row stay.
    _, _, _, text = _fixture_run(bp, su, aodv_falls=False)
    _has(
        text,
        [
            "S 250-25 termite: PDR Δ -10.00",
            "manipulation check, AODV PDR in S falls with CI excluding 0: NO",
            "H1(b) via S-F10 (2026-11-24 reading): NOT READ",
            "H2(a) (S passes and its PDR fall exceeds v2.5.0's in magnitude): NOT READ",
            "H1 clause 1 (S misses, or passes with the TTL share >= 40 % and flat): NOT READ",
            "#5 outcome table: AODV does not fall: a scenario failure",
        ],
        absent=("SUPPORTED: S passes", "H2a (plus power)"),
    )
    assert h2a_reading("PASS", (-10.0, -11.0, -9.0, 40.0), False).startswith("NOT READ")
    assert h1b_reading("PASS", "MISS", False, "x").startswith("NOT READ")

    # Fix 3: H1(b) only on PASS/MISS and MISS/PASS, explicitly.
    assert h1b_reading("PASS", "MISS", True, "x").startswith("SUPPORTED")
    assert h1b_reading("PASS", "PASS", True, "x").startswith("NOT SUPPORTED")
    assert h1b_reading("MISS", "PASS", True, "x").startswith("QUESTIONS THE DEFAULT")
    for s, f in (
        ("PASS", "WRONG-WAY"),
        ("PASS", "UNDECIDED"),
        ("WRONG-WAY", "PASS"),
        ("UNDECIDED", "PASS"),
        ("MISS", "MISS"),
    ):
        assert h1b_reading(s, f, True, "x").startswith("NOT DECIDED"), (s, f)

    # Fix 4: the "P MISS" rows only on P == MISS.
    assert outcome_row("PASS", "MISS", True).startswith("S PASS, P MISS")
    assert outcome_row("MISS", "MISS", True).startswith("S MISS, P MISS")
    for s in ("PASS", "MISS"):
        for pv in ("WRONG-WAY", "UNDECIDED"):
            assert outcome_row(s, pv, True) == f"S {s}, P {pv}: no row of #5's table", (s, pv)
    assert outcome_row("WRONG-WAY", "UNDECIDED", True).startswith("WRONG-WAY: an arm defect")
    assert outcome_row("PASS", UNAVAILABLE, True).startswith("no registered outcome")

    # Fix 5: s250 holds seeds 1..5 only: S is UNAVAILABLE, no registered row.
    _, _, _, text = _fixture_run(bp, su, s250_seeds=6)
    _has(
        text,
        [
            "S: INCOMPLETE, verdict UNAVAILABLE",
            "s250 termite: seeds missing [6, 7,",
            "s250 aodv: seeds missing [6, 7,",
            "S 250-25 termite: PDR Δ -10.00",
            "-> UNAVAILABLE (incomplete sample, see Coverage)",
            "anchor rule, S (termite, 250 - 25 m/s): UNAVAILABLE",
            "manipulation check, AODV PDR in S falls with CI excluding 0: UNAVAILABLE",
            "H1(b) via S-F10 (2026-11-24 reading): UNAVAILABLE",
            "H2(a) (S passes and its PDR fall exceeds v2.5.0's in magnitude): UNAVAILABLE",
            "#5 outcome table: no registered outcome",
            "P (termite, 20 - 1 m/s, v2.5.0's rule unchanged): MISS",
        ],
        absent=("SUPPORTED: S passes", "S PASS, P MISS"),
    )

    assert rule((-1, -2, -0.1, 9), (1, 0.1, 2, 9)) == "PASS"
    assert rule((1, 0.1, 2, 9), (1, 0.1, 2, 9)) == "WRONG-WAY"
    assert rule((-1, -2, 0.1, 9), (1, 0.1, 2, 9)) == "MISS"
    w = welch([1.0, 2.0, 3.0], [2.0, 4.0, 6.0], su)
    assert abs(w[0] - 2.0) < 1e-12 and abs(w[3] - 2.94117647) < 1e-6, w
    print("anchor_miss_verdict self-test: OK")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--sim-tools", required=True, help="swarm-routing/sim-tools' python/ directory")
    ap.add_argument("--cells", help="the collected cells (ns3-campaign collect --out)")
    ap.add_argument("--generation", default="anchor-miss-609a069")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    bp, su = load_readers(a.sim_tools)
    if a.self_test:
        self_test(bp, su)
        return 0
    if not a.cells:
        ap.error("--cells is required (or --self-test)")
    cells, drops, provs, checks, jobs = load(a.cells, a.generation, bp)
    print(f"anchor-miss stage-1 reading, generation {a.generation} (#5's rule; #59)")
    for line in prov_lines(provs):
        print(line)
    print("\n".join(read(cells, drops, su, checks, jobs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
