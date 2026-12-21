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

Amendment 1 (``--amendment 1``). #5's Amendment 1
(https://github.com/swarm-routing/Termite/issues/5#issuecomment-7482678376,
accepted 2026-12-07 in comment 7484289895) replaces, for S's hop metric only,
Termite's own 250 - 25 m/s hops contrast by a difference-in-differences: per
seed i at speed v, d_i(v) = hops_termite(i, v) - hops_aodv(i, v), the two arms
paired by seed in one cell; DiD = mean d(250) - mean d(25), Welch across the
two speeds (95 % CI, Welch-Satterthwaite df, ``stats_util.t975``). The hops
gate passes with the CI above 0, is WRONG-WAY with it below 0, and misses
otherwise; the PDR gate, PASS = both gates, WRONG-WAY = either opposite, and
the manipulation check are unchanged. It applies only to runs dispatched after
its acceptance (``anchor-s-amend1-af48768``, S's four cells, termite and
aodv), so the flag reads S's cells alone and never re-scores stage 1; without
the flag nothing above changes. Hops per seed are ``##ROUTE##``'s
``hopsMean``, cross-checked against the seed's ``##DROPID##`` ``hopsMean=``
(sim-tools#476/#477, read with ``bench_parse.parse_dropid``, the reader of
``bench_parse --get hopsMean --from dropid``): the harness prints both from
one value to four decimals, so a seed where they disagree stops the reading
with an error naming every such seed. A seed with no ``##ROUTE##`` row takes
``##DROPID##``'s value (Amendment 1: the per-seed value of sim-tools#476); a
seed with no ``##DROPID##`` ``hopsMean`` has no gated hops (coverage). The
``##COMMON##`` reconstruction is not used. P is not re-run: its stage-1
verdict (PASS, #59) selects the outcome-table row.

H1 on #6's run (``--amendment 1 --h1``). #5 scores H1 on this repository's
arm (#6) on S (#5 "After #6"; comment 7142498594 names S on this arm as that
run). With ``--h1`` the Amendment 1 reading ends with #5's H1 clauses on S's
verdict: clause 1 as in stage 1; clause 2 and H1(a), which compare #6's arm
with AntHocNet's (the baseline), are UNDECIDABLE when no baseline S cell is
read; H1(b) keeps stage 1's reading (S-F10 has no AODV). Without ``--h1`` the
output is unchanged.

Run H1 (``--h1-run``). The run pre-registered on #6 (comment 7553291033,
accepted in comment 7557907607; tools/bench/campaigns/anchor-h1-5662a8a.yaml)
puts AntHocNet's arm (B, ``termite-ahn``) beside this repository's (T,
``termite``) and AODV in S's endpoint cells, seeds 1..25. S's Amendment 1
rule is scored for B and T apart; the manipulation check is AODV's PDR fall.
H1 clause 1 is read on B (HOLDS if B misses, or passes with both mean TTL
shares >= 40 % and the 250 - 25 m/s TTL-share CI containing 0; n/a on a B
WRONG-WAY), clause 2 holds if T passes where B does not or T's 25 m/s TTL
share is below B's (Welch CI of T - B below 0), H1 is supported iff both
hold, and H1(a) iff B misses, T passes and that CI is below 0. The TTL share
is ``termTtl`` over the ``##DROPID##`` terminal fates; a row whose partition
does not close (a terminal key missing, a value not a count, ``unseen`` not
0) stops the reading, as a ``##ROUTE##`` / ``##DROPID##`` hops disagreement
does.

Usage:
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python \\
        --cells .campaign/anchor-miss-609a069/cells --generation anchor-miss-609a069
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python --amendment 1 \\
        --cells .campaign/anchor-s-amend1-af48768/cells --generation anchor-s-amend1-af48768
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python --amendment 1 --h1 \\
        --cells results/cells/anchor-s-amend1-a554afe --generation anchor-s-amend1-a554afe
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python --h1-run \\
        --cells results/cells/anchor-h1-5662a8a
    python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python --self-test

The self-test needs a sim-tools at swarm-routing/sim-tools 25d3091 or later
(``bench_parse.parse_dropid``).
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

    def paired(self, label, cell, metric, nd, arm="termite", ref="aodv"):
        d = paired_diffs(cell, metric, arm, ref)
        if len(d) < 2:
            return d
        m, h = self.su.t_ci(d)
        n, _, p, how = self.su.wilcoxon(d)
        ps = "-" if p is None else f"{p:.3g}"
        self.p(
            f"    {label} {metric}: {fmt(m, nd)} [{fmt(m - h, nd)}, {fmt(m + h, nd)}] (n={len(d)}), Wilcoxon p {ps} ({how})"
        )
        return d


def h1_clause1(cells, s_v, manip, su):
    """#5's H1 clause 1: S misses, or passes with the TTL share >= the floor and flat."""
    if s_v == UNAVAILABLE:
        return f"{UNAVAILABLE} (S incomplete sample)"
    if not manip:
        return "NOT READ (manipulation check failed)"
    if s_v == "MISS":
        return "HOLDS (S misses)"
    if s_v == "PASS":
        tt = [values(cells[n], "termite", "ttl") for n, _ in (S_CELLS[0], S_CELLS[-1])]
        if all(tt):
            w = welch(tt[0], tt[1], su)
            if w is None:
                return "UNDECIDABLE from these cells (S passes; the TTL-expiry share has fewer than two seeds at an endpoint)"
            flat = w[1] <= 0 <= w[2]
            c1 = "HOLDS" if flat and min(mean(tt[0]), mean(tt[1])) >= H1_TTL_FLOOR else "FAILS"
            return c1 + f" (TTL share {mean(tt[0]):.2f} / {mean(tt[1]):.2f} %, Δ {fmt_ci(w)})"
        return "UNDECIDABLE from these cells (S passes; the per-seed TTL-expiry share is not measured for this arm)"
    if s_v == "WRONG-WAY":
        return "n/a: S is WRONG-WAY, an arm defect (#5 outcome table)"
    return f"UNDECIDABLE (S {s_v})"


def h1_amend1(cells, s_v, manip, su):
    """#5's H1 scored on #6's run: this repository's arm on S, under Amendment 1.

    #5 fixed H1's pass/fail before the data: clause 1 (S misses, or passes with
    the TTL share flat and >= 40 %), clause 2 (a stage-2 probe or #6's arm
    passes where the baseline arm did not, or cuts the TTL share at 25 m/s)
    and H1(a) (#6's arm passes S where the AntHocNet arm missed, with a lower
    TTL share at 25 m/s, CI excluding 0). H1 is supported only if clauses 1
    and 2 both hold. The baseline is AntHocNet's arm; its S cells are not in
    these cells, so every comparison with it is UNDECIDABLE here.
    """
    out = []
    p = out.append
    p(
        "H1 on #6's run (this repository's arm on S; #5's H1 pass/fail, S's verdict under Amendment 1)"
    )
    c1 = h1_clause1(cells, s_v, manip, su)
    p(
        f"  H1 clause 1 (S misses, or passes with the TTL share >= {H1_TTL_FLOOR:.0f} % and flat): {c1}"
    )
    if s_v == UNAVAILABLE or not manip:
        c2 = h1a = c1.split(" (")[0]
    else:
        base = "UNDECIDABLE: no AntHocNet-arm (baseline) S cell to compare with"
        stage2 = (
            "stage 2 WAITS (pre-registered on an S miss: F1, T32)"
            if s_v == "MISS"
            else "stage 2 NOT REACHED (pre-registered on an S miss only)"
        )
        c2 = f"#6's arm is {s_v} on S; {base}; {stage2}"
        ttl = bool(values(cells[S_CELLS[0][0]], "termite", "ttl"))
        h1a = f"#6's arm is {s_v} on S; {base}" + (
            "" if ttl else "; the per-seed TTL-expiry share is not measured for this arm"
        )
    p(
        "  H1 clause 2 (a stage-2 probe, or #6's arm, passes where the baseline did not, "
        f"or cuts the TTL share at 25 m/s): {c2}"
    )
    p(
        "  H1(a) (#6's arm passes S where the AntHocNet arm missed, with a lower TTL share at 25 m/s): "
        + h1a
    )
    p(
        "  H1(b): not scored under Amendment 1 (no AODV in S-F10's cells); stage 1's reading stands "
        f"({STAGE1_H1B}, anchor-miss-609a069, #59)"
    )
    # Clause 2 needs the baseline's S cells, which no run here has: H1 is never
    # SUPPORTED from these cells, only NOT SUPPORTED by clause 1 or undecided.
    if c1.startswith("FAILS"):
        verdict = "NOT SUPPORTED (clause 1 fails)"
    elif c1.startswith(("n/a", "NOT READ", UNAVAILABLE)):
        verdict = f"NOT READ (clause 1: {c1})"
    else:
        verdict = (
            "NOT DECIDED from the registered cells (clause 2 needs the baseline arm's S cells)"
        )
    p(f"  H1: {verdict}")
    return out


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
    c1 = h1_clause1(cells, s_v, manip, su)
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


# --- Amendment 1 (#5, comment 7482678376, accepted 7484289895) ----------------

AMEND1_GENERATION = "anchor-s-amend1-af48768"
# P is not re-run under Amendment 1: its stage-1 verdict (anchor-miss-609a069,
# #59, comment 7430313400) stands and selects the outcome-table row.
STAGE1_P = "PASS"
# Stage 1's H1(b) via S-F10 (S and S-F10 both WRONG-WAY; #59, comment
# 7430313400). Amendment 1 cannot re-score it: S-F10's cells have no AODV.
STAGE1_H1B = "NOT DECIDED"
# ##ROUTE## and ##DROPID## print hopsMean from one value to 4 decimals
# (sim-tools docs/markers.md), so they are equal where both are written; half a
# unit of the last digit absorbs float parsing only.
ROUTE_DROPID_TOL = 0.00005


def amend1_hops(arms, dropid):
    """Amendment 1's per-seed hops, set in place on parse_cell's rows; the disagreements.

    A seed's ##DROPID## hopsMean is required. With a ##ROUTE## row the gated
    value is ##ROUTE##'s, which must equal it (else the seed is returned as
    (arm, seed, route, dropid)); without one it is ##DROPID##'s. A non-finite
    value (nan, inf) on either line is returned the same way (route None when
    the seed has no ##ROUTE## row). The ##COMMON## reconstruction parse_cell
    may have set is dropped.
    """
    bad = []
    for arm, rows in arms.items():
        for seed, row in rows.items():
            tok = dropid.get(arm, {}).get(seed, {}).get("hopsMean")
            d = None if tok is None else float(tok)
            if d is None:
                row.pop("hops", None)
                row.pop("hops_src", None)
            elif row.get("hops_src") == "ROUTE":
                r = row["hops"]
                if not (math.isfinite(r) and math.isfinite(d)) or abs(r - d) > ROUTE_DROPID_TOL:
                    bad.append((arm, seed, r, d))
                row["hops_src"] = "ROUTE=DROPID"
            else:
                if not math.isfinite(d):
                    bad.append((arm, seed, None, d))
                row["hops"], row["hops_src"] = d, "DROPID"
            row["hops_ok"] = "hops" in row
    return bad


def load_amend1(cells_dir, generation, bp):
    """S's four cells only; stops on any ##ROUTE## / ##DROPID## disagreement."""
    if not hasattr(bp, "parse_dropid"):
        sys.exit(
            "anchor_miss_verdict: --amendment 1 needs bench_parse.parse_dropid "
            "(swarm-routing/sim-tools 25d3091 or later)"
        )
    cells, drops, provs, bad = {}, {}, [], []
    base = os.path.realpath(cells_dir)
    for name, _ in S_CELLS:
        f = os.path.realpath(os.path.join(base, f"{name}-{generation}.txt"))
        if not f.startswith(base + os.sep):
            sys.exit(f"anchor_miss_verdict: cell {name}-{generation}.txt is outside {base}")
        if not os.path.isfile(f):
            sys.exit(f"anchor_miss_verdict: missing cell {f}")
        with open(f, encoding="utf-8") as fh:
            text = fh.read()
        arms, dr, prov, _, _ = parse_cell(text, bp)
        bad += [(name, *b) for b in amend1_hops(arms, bp.parse_dropid(text))]
        cells[name], drops[name] = arms, dr
        provs += prov
    if bad:
        sys.exit(
            "anchor_miss_verdict: ##ROUTE## and ##DROPID## hopsMean disagree, or are not finite, on "
            f"{len(bad)} seed(s) (Amendment 1's cross-check); no verdict is read:\n"
            + "\n".join(
                f"  {n} {a} seed {s}: ##ROUTE## {'-' if r is None else f'{r:.4f}'}, ##DROPID## {d:.4f}"
                for n, a, s, r, d in bad
            )
        )
    return cells, drops, provs


def coverage_amend1(cells):
    """What keeps S from its registered sample under Amendment 1 (empty = complete)."""
    want, why = set(SEEDS["S"]), []
    for name, _ in S_CELLS:
        for arm in ("termite", "aodv"):
            rows = cells.get(name, {}).get(arm, {})
            got = set(rows)
            if got != want:
                miss, extra = sorted(want - got), sorted(got - want)
                why.append(
                    f"{name} {arm}: seeds missing {miss or '-'}, unregistered {extra or '-'}"
                )
            no_pdr = sorted(s for s in got & want if "pdr" not in rows[s])
            no_hops = sorted(s for s in got & want if "hops" not in rows[s])
            if no_pdr:
                why.append(f"{name} {arm}: no pdr on seeds {no_pdr}")
            if no_hops:
                why.append(f"{name} {arm}: no ##DROPID## hopsMean on seeds {no_hops}")
    return why


def gate(w, up):
    """One gate on a Welch contrast: PASS in the registered direction (up: CI above 0)."""
    if w is None:
        return "UNDECIDED"
    lo, hi = (w[1], w[2]) if up else (-w[2], -w[1])
    if lo > 0:
        return "PASS"
    if hi < 0:
        return "WRONG-WAY"
    return "MISS"


def paired_diffs(cell, metric, arm="termite", ref="aodv"):
    """arm - ref per seed, over the seeds both arms have the metric on."""
    t, a = cell.get(arm, {}), cell.get(ref, {})
    return [
        t[s][metric] - a[s][metric]
        for s in sorted(set(t) & set(a))
        if metric in t[s] and metric in a[s]
    ]


def read_amend1(cells, drops, su, h1=False):
    out = []
    r = Reading(cells, su, out)
    r.drops = drops
    why = coverage_amend1(cells)
    p = r.p
    src = [
        row.get("hops_src", "-")
        for c in cells.values()
        for rows in c.values()
        for row in rows.values()
    ]
    p(
        f"hopsMean source (Amendment 1): ##ROUTE## confirmed by ##DROPID## on {src.count('ROUTE=DROPID')} seed(s), "
        f"##DROPID## alone (no ##ROUTE## row) on {src.count('DROPID')}, none on {src.count('-')}; 0 disagreeing"
    )
    p()
    p("Seeds")
    for name, _ in S_CELLS:
        for arm in ("termite", "aodv"):
            r.seeds_line(name, cells[name], arm, SEEDS["S"])
    p()
    p("Coverage (the registered sample: both arms on exactly seeds 1..25, pdr and hops on each)")
    p(f"  S: {'complete' if not why else 'INCOMPLETE, verdict ' + UNAVAILABLE}")
    for w in why:
        p(f"    {w}")
    p()

    lo, hi = cells["s25"], cells["s250"]
    p(
        "S under Amendment 1: fixed speed (--speedMin = --speed), default Sensitivity; 250 - 25 m/s, Welch"
    )
    for arm in ("termite", "aodv"):
        r.per_speed(S_CELLS, arm)
    wp = welch(values(lo, "termite", "pdr"), values(hi, "termite", "pdr"), su)
    wd = welch(paired_diffs(lo, "hops"), paired_diffs(hi, "hops"), su)
    s_v = UNAVAILABLE if why else rule(wp, wd)
    p(f"  PDR gate, termite 250 - 25 m/s (CI below 0): {fmt_ci(wp)} pp -> {gate(wp, False)}")
    p(
        "  hops gate, DiD of termite - aodv paired by seed, 250 - 25 m/s (CI above 0): "
        f"{fmt_ci(wd, 3)} -> {gate(wd, True)}"
    )
    tail = " (incomplete sample, see Coverage)" if why else ""
    p(f"  S 250-25 under Amendment 1: {s_v}{tail}")
    p("  reported, not gated: each arm's own 250 - 25 m/s hops contrast")
    for arm in ("termite", "aodv"):
        w = welch(values(lo, arm, "hops"), values(hi, arm, "hops"), su)
        p(f"    {arm}: hops Δ {fmt_ci(w, 3)}")
    p("  reported, not gated: Termite - AODV paired by seed")
    for name, speed in S_CELLS:
        for metric, nd in (("pdr", 2), ("hops", 3)):
            r.paired(f"{speed:>4} m/s", cells[name], metric, nd)
    for name, _ in (S_CELLS[0], S_CELLS[-1]):
        for arm in ("termite", "aodv"):
            r.shares(name, cells[name], arm)
    p()

    a_p = welch(values(lo, "aodv", "pdr"), values(hi, "aodv", "pdr"), su)
    manip = s_v != UNAVAILABLE and a_p is not None and a_p[2] < 0
    mtxt = UNAVAILABLE if s_v == UNAVAILABLE else ("YES" if manip else "NO")
    p("Verdicts (Amendment 1)")
    p(f"  anchor rule, S (termite, 250 - 25 m/s; Amendment 1's hops gate): {s_v}")
    p(f"  manipulation check, AODV PDR in S falls with CI excluding 0: {mtxt} ({fmt_ci(a_p)} pp)")
    p(
        "  manipulation check, link-state-change rate against Table 4.2: read on linkchange-609a069 "
        "(#59, comment 7484252992), not re-measured in these cells"
    )
    p(f"  P: {STAGE1_P}, stage 1's verdict (anchor-miss-609a069, #59), not re-run")
    p("  S-F10: not scored under Amendment 1 (no AODV in its cells); stage 1 is not re-scored")
    p()
    p(f"  #5 outcome table: {outcome_row(s_v, STAGE1_P, manip)}")
    if h1:
        p()
        out += h1_amend1(cells, s_v, manip, su)
    return out


# --- run H1 (#6, comment 7553291033, accepted in 7557907607) -----------------

H1RUN_GENERATION = "anchor-h1-5662a8a"
# S's endpoints only (#6 decision 4), seeds 1..25 (tools/bench/campaigns/anchor-h1-5662a8a.yaml).
H1RUN_CELLS = (S_CELLS[0], S_CELLS[-1])
T_ARM, B_ARM = "termite", "termite-ahn"
H1RUN_ARMS = (T_ARM, B_ARM, "aodv")


def partition_faults(dropid):
    """(arm, seed, why) for every ##DROPID## row whose terminal-fate partition does not close.

    sim-tools docs/markers.md: the partition closes per seed, ``unseen`` being
    the offered packets no hook booked; the plan requires every terminal key
    on the row, each a non-negative integer, and unseen = 0.
    """
    bad = []
    for arm, rows in dropid.items():
        for seed, d in rows.items():
            miss = [k for k in TERMINAL if k not in d]
            if miss:
                bad.append((arm, seed, f"no {', '.join(miss)}"))
                continue
            neg = [k for k in TERMINAL if not d[k].isdigit()]
            if neg:
                bad.append((arm, seed, "not a count: " + ", ".join(f"{k}={d[k]}" for k in neg)))
            elif int(d["unseen"]) != 0:
                bad.append((arm, seed, f"unseen={d['unseen']}"))
    return bad


def h1run_cell_faults(name, speed, generation, text):
    """Why a file is not the named cell of this run: its ##CONFIG## speed, its
    ##PROV## ref, or a ##DROPID## (arm, seed) written twice (parse_dropid keeps
    the last, so an earlier row would escape partition_faults)."""
    why = []
    # The run's ##CONFIG## line carries speed=; its 'attr' lines do not.
    speeds = sorted(
        {
            kv(x)["speed"]
            for x in text.splitlines()
            if x.startswith("##CONFIG##") and "speed" in kv(x)
        }
    )
    if speeds != [str(speed)]:
        why.append(f"##CONFIG## speed {', '.join(speeds) or 'absent'}, expected {speed}")
    refs = sorted(
        {kv(m.group(1)).get("ref", "-") for x in text.splitlines() if (m := PROV.match(x))}
    )
    if refs != [f"campaign/{generation}"]:
        why.append(f"##PROV## ref {', '.join(refs) or 'absent'}, expected campaign/{generation}")
    seen, dup = set(), set()
    for x in text.splitlines():
        if m := DROPID.match(x):
            key = (m.group(2), int(m.group(1)))
            (dup if key in seen else seen).add(key)
    why += [f"##DROPID## {a} seed {s} written more than once" for a, s in sorted(dup)]
    return why


def load_h1run(cells_dir, generation, bp):
    """The two cells of run H1; stops on a file that is not its cell, a hops
    disagreement or an open partition."""
    if not hasattr(bp, "parse_dropid"):
        sys.exit(
            "anchor_miss_verdict: --h1-run needs bench_parse.parse_dropid "
            "(swarm-routing/sim-tools 25d3091 or later)"
        )
    cells, drops, provs, bad, open_ = {}, {}, [], [], []
    base = os.path.realpath(cells_dir)
    for name, speed in H1RUN_CELLS:
        f = os.path.realpath(os.path.join(base, f"{name}-{generation}.txt"))
        if not f.startswith(base + os.sep):
            sys.exit(f"anchor_miss_verdict: cell {name}-{generation}.txt is outside {base}")
        if not os.path.isfile(f):
            sys.exit(f"anchor_miss_verdict: missing cell {f}")
        with open(f, encoding="utf-8") as fh:
            text = fh.read()
        if why := h1run_cell_faults(name, speed, generation, text):
            sys.exit(
                f"anchor_miss_verdict: {name}-{generation}.txt is not cell {name} of {generation}; "
                "no verdict is read:\n" + "\n".join(f"  {w}" for w in why)
            )
        arms, dr, prov, _, _ = parse_cell(text, bp)
        dropid = bp.parse_dropid(text)
        bad += [(name, *b) for b in amend1_hops(arms, dropid)]
        open_ += [(name, *b) for b in partition_faults(dropid)]
        cells[name], drops[name] = arms, dr
        provs += prov
    if bad:
        sys.exit(
            "anchor_miss_verdict: ##ROUTE## and ##DROPID## hopsMean disagree, or are not finite, on "
            f"{len(bad)} seed(s); no verdict is read:\n"
            + "\n".join(
                f"  {n} {a} seed {s}: ##ROUTE## {'-' if r is None else f'{r:.4f}'}, ##DROPID## {d:.4f}"
                for n, a, s, r, d in bad
            )
        )
    if open_:
        sys.exit(
            f"anchor_miss_verdict: the terminal-fate partition does not close on {len(open_)} seed(s) "
            "(the plan: unseen = 0 on every seed); no verdict is read:\n"
            + "\n".join(f"  {n} {a} seed {s}: {why}" for n, a, s, why in open_)
        )
    return cells, drops, provs


def coverage_h1run(cells):
    """What keeps run H1 from its registered sample (empty = complete)."""
    want, why = set(SEEDS["S"]), []
    for name, _ in H1RUN_CELLS:
        for arm in H1RUN_ARMS:
            rows = cells.get(name, {}).get(arm, {})
            got = set(rows)
            if got != want:
                miss, extra = sorted(want - got), sorted(got - want)
                why.append(
                    f"{name} {arm}: seeds missing {miss or '-'}, unregistered {extra or '-'}"
                )
            for key, what in (
                ("pdr", "pdr"),
                ("hops", "##DROPID## hopsMean"),
                ("ttl", "terminal fates"),
            ):
                no = sorted(s for s in got & want if key not in rows[s])
                if no:
                    why.append(f"{name} {arm}: no {what} on seeds {no}")
    return why


def h1run_clause1(b_v, ttl_lo, ttl_hi, w):
    """Clause 1 on B (#6 decision 1): B misses, or passes with both TTL shares >= 40 % and flat."""
    if b_v == "MISS":
        return "HOLDS (B misses)"
    if b_v == "WRONG-WAY":
        return "n/a: B is WRONG-WAY"
    if b_v != "PASS":
        return f"UNDECIDABLE (B {b_v})"
    if w is None:
        return "UNDECIDABLE (B passes; the TTL share has fewer than two seeds at an endpoint)"
    flat = w[1] <= 0 <= w[2]
    floor = min(ttl_lo, ttl_hi) >= H1_TTL_FLOOR
    c1 = "HOLDS" if flat and floor else "FAILS"
    return (
        f"{c1} (B passes; TTL share {ttl_lo:.2f} / {ttl_hi:.2f} %, "
        f"{'both' if floor else 'not both'} >= {H1_TTL_FLOOR:.0f} %; Δ {fmt_ci(w)} pp, "
        f"{'contains' if flat else 'excludes'} 0)"
    )


def h1run_clause2(t_v, b_v, w25):
    """Clause 2: T passes where B does not, or T's 25 m/s TTL share is below B's (CI of T - B below 0)."""
    by_pass = t_v == "PASS" and b_v != "PASS"
    by_ttl = w25 is not None and w25[2] < 0
    if by_pass or by_ttl:
        why = []
        if by_pass:
            why.append(f"T PASS, B {b_v}")
        if by_ttl:
            why.append("T's TTL share at 25 m/s below B's")
        return "HOLDS (" + "; ".join(why) + ")"
    if w25 is None:
        return f"UNDECIDABLE (T {t_v}, B {b_v}; no 25 m/s TTL-share CI)"
    return f"FAILS (T {t_v}, B {b_v}; T - B TTL share at 25 m/s {fmt_ci(w25)} pp, not below 0)"


def h1run_verdict(c1, c2):
    if c1.startswith("n/a"):
        return f"NOT READ (clause 1: {c1})"
    if c1.startswith("FAILS") or c2.startswith("FAILS"):
        return (
            "NOT SUPPORTED ("
            + ", ".join(f"clause {i} fails" for i, c in ((1, c1), (2, c2)) if c.startswith("FAILS"))
            + ")"
        )
    if c1.startswith("HOLDS") and c2.startswith("HOLDS"):
        return "SUPPORTED (clauses 1 and 2 hold)"
    return "NOT DECIDED (a clause is undecidable)"


def h1run_a(t_v, b_v, w25):
    """H1(a): B misses, T passes, and T - B's TTL-share CI at 25 m/s is below 0."""
    ok = b_v == "MISS" and t_v == "PASS" and w25 is not None and w25[2] < 0
    ci = fmt_ci(w25)
    return f"{'SUPPORTED' if ok else 'NOT SUPPORTED'} (B {b_v}, T {t_v}; T - B TTL share at 25 m/s {ci} pp)"


def read_h1run(cells, drops, su):
    out = []
    r = Reading(cells, su, out)
    r.drops = drops
    p = r.p
    why = coverage_h1run(cells)
    src = [
        row.get("hops_src", "-")
        for c in cells.values()
        for rows in c.values()
        for row in rows.values()
    ]
    p(
        f"hopsMean source: ##ROUTE## confirmed by ##DROPID## on {src.count('ROUTE=DROPID')} seed(s), "
        f"##DROPID## alone (no ##ROUTE## row) on {src.count('DROPID')}, none on {src.count('-')}; 0 disagreeing"
    )
    n_fate = sum(
        1 for c in cells.values() for rows in c.values() for row in rows.values() if "ttl" in row
    )
    p(
        f"terminal-fate partition: closes with unseen=0 on every ##DROPID## row; TTL share on {n_fate} seed(s)"
    )
    p()
    p("Seeds")
    for name, _ in H1RUN_CELLS:
        for arm in H1RUN_ARMS:
            r.seeds_line(name, cells[name], arm, SEEDS["S"])
    p()
    p(
        "Coverage (the registered sample: three arms on exactly seeds 1..25, pdr, hops and fates on each)"
    )
    p(f"  S endpoints: {'complete' if not why else 'INCOMPLETE, verdicts ' + UNAVAILABLE}")
    for w in why:
        p(f"    {w}")
    p()

    lo, hi = cells["s25"], cells["s250"]
    p("S's rule per termite arm (Amendment 1): 250 - 25 m/s, Welch; T = termite, B = termite-ahn")
    for arm in H1RUN_ARMS:
        r.per_speed(H1RUN_CELLS, arm)
    v = {}
    for tag, arm in (("B", B_ARM), ("T", T_ARM)):
        wp = welch(values(lo, arm, "pdr"), values(hi, arm, "pdr"), su)
        wd = welch(paired_diffs(lo, "hops", arm), paired_diffs(hi, "hops", arm), su)
        v[tag] = UNAVAILABLE if why else rule(wp, wd)
        p(
            f"  {tag} ({arm}) PDR gate, 250 - 25 m/s (CI below 0): {fmt_ci(wp)} pp -> {gate(wp, False)}"
        )
        p(
            f"  {tag} ({arm}) hops gate, DiD of {arm} - aodv paired by seed (CI above 0): "
            f"{fmt_ci(wd, 3)} -> {gate(wd, True)}"
        )
        p(f"  {tag} ({arm}) S rule: {v[tag]}")
    p("  reported, not gated: each arm's own 250 - 25 m/s hops contrast")
    for arm in H1RUN_ARMS:
        w = welch(values(lo, arm, "hops"), values(hi, arm, "hops"), su)
        p(f"    {arm}: hops Δ {fmt_ci(w, 3)}")
    p("  reported, not gated: TTL-expiry and MAC shares of the terminal fates")
    for name, _ in H1RUN_CELLS:
        for arm in H1RUN_ARMS:
            r.shares(name, cells[name], arm)
    p("  reported, not gated: T - B paired by seed (one invocation per seed)")
    for name, speed in H1RUN_CELLS:
        for metric, nd in (("pdr", 2), ("hops", 3)):
            r.paired(f"{speed:>4} m/s", cells[name], metric, nd, T_ARM, B_ARM)
    p()

    a_p = welch(values(lo, "aodv", "pdr"), values(hi, "aodv", "pdr"), su)
    manip = not why and a_p is not None and a_p[2] < 0
    mtxt = UNAVAILABLE if why else ("YES" if manip else "NO")
    p("Verdicts (run H1)")
    p(f"  S rule, B (termite-ahn): {v['B']}")
    p(f"  S rule, T (termite): {v['T']}")
    p(
        f"  manipulation check, AODV PDR falls 25 -> 250 m/s with CI excluding 0: {mtxt} ({fmt_ci(a_p)} pp)"
    )
    p()
    p("H1 (#5's clauses as fixed for this run on #6)")
    if why or not manip:
        reason = "incomplete sample" if why else "manipulation check failed"
        for k in ("H1 clause 1 (on B)", "H1 clause 2", "H1", "H1(a)"):
            p(f"  {k}: NOT READ ({reason})")
    else:
        ttl = {(n, a): values(cells[n], a, "ttl") for n, _ in H1RUN_CELLS for a in (T_ARM, B_ARM)}
        wb = welch(ttl[("s25", B_ARM)], ttl[("s250", B_ARM)], su)
        w25 = welch(ttl[("s25", B_ARM)], ttl[("s25", T_ARM)], su)
        c1 = h1run_clause1(v["B"], mean(ttl[("s25", B_ARM)]), mean(ttl[("s250", B_ARM)]), wb)
        c2 = h1run_clause2(v["T"], v["B"], w25)
        p(
            f"  H1 clause 1 (on B: B misses, or passes with both TTL shares >= {H1_TTL_FLOOR:.0f} % and "
            f"the 250 - 25 m/s TTL-share CI containing 0): {c1}"
        )
        p(
            "  H1 clause 2 (T passes where B does not, or T's TTL share at 25 m/s is below B's, "
            f"CI of T - B below 0): {c2}"
        )
        p(f"  H1: {h1run_verdict(c1, c2)}")
        p(
            f"  H1(a) (B misses, T passes, T - B TTL share at 25 m/s CI below 0): {h1run_a(v['T'], v['B'], w25)}"
        )
    p("  H1(b): not part of this run (B and T differ in F, the duplicate list and the TTL at once)")
    return out


# --- self-test ---------------------------------------------------------------


def _fixture_cell(arms, seeds, pdr, hops, route_arms=(), paths_shift=None, dropid=None):
    """One job per arm. paths_shift: {arm: shift} of the job's '# paths' hopsMean
    from the per-seed values (a duplicate delivery the reconstruction misses);
    an arm missing from it gets no '# paths' line. dropid: {arm: [hopsMean per
    seed]}, one ##DROPID## line per seed (none by default)."""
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
            if dropid and arm in dropid:
                lines.append(
                    f"##DROPID## {s} {arm} hopTx=0 hopsMean={dropid[arm][i]:.4f} hopsN=100"
                )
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


def _amend1_run(
    bp, su, t_fall, a_fall, route_arms=("termite", "aodv"), mismatch=None, no_dropid=None, h1=False
):
    """Write S's four cells for Amendment 1, read them; the reading's text.

    termite's PDR falls 10 pp, AODV's 12 pp; each arm's hops fall by t_fall /
    a_fall from 25 to 250 m/s, with per-seed noise that differs between the
    arms. mismatch: (cell, arm, seed, delta) whose ##DROPID## hopsMean is delta off
    ##ROUTE##'s; no_dropid: (cell, arm) written without ##DROPID## lines."""
    gen = "selftest-amend1"
    lo = [30.0 + (i % 5) * 0.4 for i in range(25)]
    with tempfile.TemporaryDirectory() as d:
        for name, sp in S_CELLS:
            k = (sp - 25) / 225
            hops = {
                "termite": [2.5 - t_fall * k + (i % 3) * 0.05 for i in range(25)],
                "aodv": [2.6 - a_fall * k + (i % 4) * 0.05 for i in range(25)],
            }
            drop = {a: list(v) for a, v in hops.items()}
            if mismatch and mismatch[0] == name:
                drop[mismatch[1]][mismatch[2] - 1] += mismatch[3]
            if no_dropid and no_dropid[0] == name:
                del drop[no_dropid[1]]
            text = _fixture_cell(
                ("termite", "aodv"),
                list(range(1, 26)),
                {"termite": [x - 10 * k for x in lo], "aodv": [x + 10 - 12 * k for x in lo]},
                hops,
                route_arms=route_arms,
                dropid=drop,
            )
            with open(os.path.join(d, f"{name}-{gen}.txt"), "w", encoding="utf-8") as fh:
                fh.write(text)
        cells, drops, _ = load_amend1(d, gen, bp)
        return "\n".join(read_amend1(cells, drops, su, h1))


def _self_test_amend1(bp, su):
    # PASS: termite's hops fall less than AODV's (DiD +0.9), though they fall.
    text = _amend1_run(bp, su, 0.5, 1.4)
    _has(
        text,
        [
            "##ROUTE## confirmed by ##DROPID## on 200 seed(s)",
            "S: complete",
            "PDR gate, termite 250 - 25 m/s (CI below 0): -10.00",
            "hops gate, DiD of termite - aodv paired by seed, 250 - 25 m/s (CI above 0): +0.900",
            "S 250-25 under Amendment 1: PASS",
            "    termite: hops Δ -0.500",
            "anchor rule, S (termite, 250 - 25 m/s; Amendment 1's hops gate): PASS",
            "manipulation check, AODV PDR in S falls with CI excluding 0: YES",
            "#5 outcome table: S PASS, P PASS: H3",
        ],
        absent=(UNAVAILABLE, "WRONG-WAY", "P: complete", "S-F10 250-25", "H1 on #6's run"),
    )
    # --h1 appends H1 on #6's run and changes nothing above it. S passes, the
    # cells have no per-seed TTL share and no baseline-arm S cell: undecided.
    h1 = _amend1_run(bp, su, 0.5, 1.4, h1=True)
    assert h1.startswith(text + "\n\nH1 on #6's run"), h1
    _has(
        h1,
        [
            "H1 clause 1 (S misses, or passes with the TTL share >= 40 % and flat): UNDECIDABLE from these cells",
            "H1 clause 2 (a stage-2 probe, or #6's arm, passes where the baseline did not, or cuts the TTL share at 25 m/s): "
            "#6's arm is PASS on S; UNDECIDABLE: no AntHocNet-arm (baseline) S cell",
            "H1(a) (#6's arm passes S where the AntHocNet arm missed, with a lower TTL share at 25 m/s): "
            "#6's arm is PASS on S; UNDECIDABLE: no AntHocNet-arm (baseline) S cell to compare with; "
            "the per-seed TTL-expiry share is not measured for this arm",
            "H1(b): not scored under Amendment 1 (no AODV in S-F10's cells); stage 1's reading stands (NOT DECIDED,",
            "H1: NOT DECIDED from the registered cells",
        ],
    )
    # WRONG-WAY: clause 1 is n/a, so H1 is not read.
    _has(
        _amend1_run(bp, su, 1.4, 0.5, h1=True),
        [
            "H1 clause 1 (S misses, or passes with the TTL share >= 40 % and flat): n/a",
            "H1: NOT READ (clause 1: n/a",
        ],
    )
    # An incomplete sample: everything UNAVAILABLE.
    _has(
        _amend1_run(bp, su, 0.5, 1.4, no_dropid=("s250", "termite"), h1=True),
        [
            f"H1(a) (#6's arm passes S where the AntHocNet arm missed, with a lower TTL share at 25 m/s): {UNAVAILABLE}",
            f"H1: NOT READ (clause 1: {UNAVAILABLE}",
        ],
    )
    # A TTL share on one seed at an endpoint: Welch has no CI, clause 1 is
    # UNDECIDABLE (no TypeError).
    one = {
        "s25": {"termite": {1: {"ttl": 45.0}}},
        "s250": {"termite": {1: {"ttl": 45.0}, 2: {"ttl": 46.0}}},
    }
    c1 = h1_clause1(one, "PASS", True, su)
    assert c1.startswith("UNDECIDABLE") and "fewer than two seeds" in c1, c1
    # S misses with the manipulation check passed: stage 2 waits, not "not reached".
    miss = "\n".join(h1_amend1({"s25": {"termite": {}}}, "MISS", True, su))
    _has(
        miss,
        [
            "H1 clause 1 (S misses, or passes with the TTL share >= 40 % and flat): HOLDS (S misses)",
            "#6's arm is MISS on S; UNDECIDABLE: no AntHocNet-arm (baseline) S cell to compare with; stage 2 WAITS",
            "H1: NOT DECIDED",
        ],
        absent=("NOT REACHED",),
    )
    # The same with AODV's hops from ##DROPID## alone (no ##ROUTE## row).
    text = _amend1_run(bp, su, 0.5, 1.4, route_arms=("termite",))
    _has(text, ["on 100 seed(s), ##DROPID## alone (no ##ROUTE## row) on 100", "-> PASS"])
    # WRONG-WAY: termite's hops fall more than AODV's (DiD -0.9).
    text = _amend1_run(bp, su, 1.4, 0.5)
    _has(
        text,
        [
            "(CI above 0): -0.900",
            "-> WRONG-WAY",
            "S 250-25 under Amendment 1: WRONG-WAY",
            "#5 outcome table: WRONG-WAY: an arm defect",
        ],
        absent=("S 250-25 under Amendment 1: PASS",),
    )
    # MISS: both arms' hops fall alike, so d(v) is the same at both speeds.
    text = _amend1_run(bp, su, 1.0, 1.0)
    _has(
        text,
        [
            "(CI above 0): +0.000",
            "S 250-25 under Amendment 1: MISS",
            "#5 outcome table: S MISS, P PASS",
        ],
    )
    # No ##DROPID## hopsMean for termite at 250 m/s: no gated hops, UNAVAILABLE.
    text = _amend1_run(bp, su, 0.5, 1.4, no_dropid=("s250", "termite"))
    _has(
        text,
        [
            "none on 25",
            "s250 termite: no ##DROPID## hopsMean on seeds [1, 2,",
            "S: INCOMPLETE, verdict UNAVAILABLE",
            "anchor rule, S (termite, 250 - 25 m/s; Amendment 1's hops gate): UNAVAILABLE",
            "#5 outcome table: no registered outcome",
        ],
    )
    # ##ROUTE## and ##DROPID## disagree on one seed, or ##DROPID## says nan
    # (with or without a ##ROUTE## row): the reading stops, loudly.
    for kw, want in (
        (
            {"mismatch": ("s125", "aodv", 7, 0.01)},
            "s125 aodv seed 7: ##ROUTE## 2.0778, ##DROPID## 2.0878",
        ),
        (
            {"mismatch": ("s50", "termite", 3, math.nan)},
            "s50 termite seed 3: ##ROUTE## 2.5444, ##DROPID## nan",
        ),
        (
            {"mismatch": ("s50", "aodv", 4, math.nan), "route_arms": ("termite",)},
            "s50 aodv seed 4: ##ROUTE## -, ##DROPID## nan",
        ),
    ):
        try:
            _amend1_run(bp, su, 0.5, 1.4, **kw)
        except SystemExit as e:
            msg = str(e.code)
            assert "disagree, or are not finite, on 1 seed(s)" in msg and want in msg, msg
        else:
            raise AssertionError(f"self-test: {kw} did not stop the reading")
    assert gate((1, 0.1, 2, 9), True) == "PASS" and gate((1, 0.1, 2, 9), False) == "WRONG-WAY"
    assert gate((-1, -2, -0.1, 9), False) == "PASS" and gate((0, -1, 1, 9), True) == "MISS"


def _h1run_run(
    bp,
    su,
    b_rise,
    t_rise=0.9,
    b_ttl=(35.0, 6.0),
    t_ttl=(0.0, 0.0),
    aodv_falls=True,
    unseen=None,
    short=None,
    swap=False,
    dup=None,
    ref=None,
):
    """Write run H1's two cells, read them; the reading's text.

    Each arm's hops DiD against AODV is b_rise (B) / t_rise (T); T's PDR falls
    10 pp, B's 4, AODV's 12 (none with aodv_falls=False). b_ttl / t_ttl: the
    TTL share in % at (25, 250) m/s, per seed out of 1000 terminal fates.
    unseen: (cell, arm, seed) written with unseen=3; short: (cell, arm) with
    seeds 1..24 only; swap: the two cells' files exchanged; dup: (cell, arm,
    seed) whose ##DROPID## row is preceded by a copy with unseen=3; ref: the
    ##PROV## ref (default campaign/<generation>)."""
    gen = "selftest-h1run"
    lo = [30.0 + (i % 5) * 0.4 for i in range(25)]
    names = [n for n, _ in H1RUN_CELLS][:: -1 if swap else 1]
    with tempfile.TemporaryDirectory() as d:
        for j, ((_, sp), name) in enumerate(zip(H1RUN_CELLS, names)):
            k = (sp - 25) / 225
            base_hops = {"aodv": 2.6, T_ARM: 2.5, B_ARM: 8.0}
            rise = {"aodv": 0.0, T_ARM: t_rise, B_ARM: b_rise}
            noise = {"aodv": 4, T_ARM: 3, B_ARM: 5}
            fall = {"aodv": 12.0 if aodv_falls else 0.0, T_ARM: 10.0, B_ARM: 4.0}
            ttl = {"aodv": 0.0, T_ARM: t_ttl[j], B_ARM: b_ttl[j]}
            lines = [
                f"##CONFIG## scenario=paper speed={sp} speedMin={sp}",
                "##CONFIG## attr routing-bench::aodv::IcmpNoRoute=veto-all",
            ]
            for arm in H1RUN_ARMS:
                for i in range(25):
                    s = i + 1
                    if short == (name, arm) and s == 25:
                        continue
                    hv = base_hops[arm] + (rise[arm] - 1.0) * k + (i % noise[arm]) * 0.05
                    lines.append(
                        f"##RUN## {s} {arm} {lo[i] - fall[arm] * k} 40.0 1000.0 5.0 0.5 60.0 inf inf 0.3"
                    )
                    lines.append(f"##ROUTE## {s} {arm} 1.0 2.0 0 0.3 2.0 100 {hv:.4f} {hv:.4f}")
                    tt = round(ttl[arm] * 10) + (i % 3 if ttl[arm] else 0)
                    row = (
                        f"##DROPID## {s} {arm} hopsMean={hv:.4f} hopsN=100 delivered=100 termMac=200 "
                        f"termRoute={600 - tt} termTtl={tt} termOther=0 termTx=100 termAtNode=0 unseen="
                    )
                    if dup == (name, arm, s):
                        lines.append(row + "3")
                    lines.append(row + ("3" if unseen == (name, arm, s) else "0"))
            lines.append(
                f"##PROV## commit=abc ref={ref or 'campaign/' + gen} image=img@sha256:0 "
                "base_tag=img:t modules=termite@abc"
            )
            with open(os.path.join(d, f"{name}-{gen}.txt"), "w", encoding="utf-8") as fh:
                fh.write("\n".join(lines) + "\n")
        cells, drops, _ = load_h1run(d, gen, bp)
        return "\n".join(read_h1run(cells, drops, su))


def _self_test_h1run(bp, su):
    # The shape of anchor-h1-5662a8a: both pass, B's TTL share falls 35 -> 6 %.
    text = _h1run_run(bp, su, 4.5)
    _has(
        text,
        [
            "##ROUTE## confirmed by ##DROPID## on 150 seed(s)",
            "TTL share on 150 seed(s)",
            "S endpoints: complete",
            "B (termite-ahn) hops gate, DiD of termite-ahn - aodv paired by seed (CI above 0): +4.500",
            "S rule, B (termite-ahn): PASS",
            "S rule, T (termite): PASS",
            "manipulation check, AODV PDR falls 25 -> 250 m/s with CI excluding 0: YES",
            "H1 clause 1 (on B: B misses, or passes with both TTL shares >= 40 % and the 250 - 25 m/s "
            "TTL-share CI containing 0): FAILS (B passes; TTL share 35.10 / 6.10 %, not both >= 40 %",
            "excludes 0)",
            "): HOLDS (T's TTL share at 25 m/s below B's)",
            "H1: NOT SUPPORTED (clause 1 fails)",
            "H1(a) (B misses, T passes, T - B TTL share at 25 m/s CI below 0): NOT SUPPORTED (B PASS, T PASS;",
            "s25 termite-ahn TTL-expiry share (##DROPID##): 35.10",
            "250 m/s pdr: -6.00",
        ],
        absent=(UNAVAILABLE, "NOT READ"),
    )
    # B misses, T passes with a lower TTL share: H1 and H1(a) supported.
    _has(
        _h1run_run(bp, su, 0.0),
        [
            "S rule, B (termite-ahn): MISS",
            "): HOLDS (B misses)",
            "): HOLDS (T PASS, B MISS; T's TTL share at 25 m/s below B's)",
            "H1: SUPPORTED (clauses 1 and 2 hold)",
            "CI below 0): SUPPORTED (B MISS, T PASS;",
        ],
    )
    # B passes with a flat TTL share >= 40 %; T's is higher: clause 1 holds, 2 fails.
    _has(
        _h1run_run(bp, su, 4.5, b_ttl=(45.0, 45.0), t_ttl=(50.0, 50.0)),
        [
            "): HOLDS (B passes; TTL share 45.10 / 45.10 %, both >= 40 %;",
            "contains 0)",
            "): FAILS (T PASS, B PASS; T - B TTL share at 25 m/s +5.00",
            "H1: NOT SUPPORTED (clause 2 fails)",
        ],
    )
    # B WRONG-WAY: clause 1 n/a, H1 not read; H1(a) is not supported.
    _has(
        _h1run_run(bp, su, -1.0),
        [
            "S rule, B (termite-ahn): WRONG-WAY",
            "): n/a: B is WRONG-WAY",
            "H1: NOT READ (clause 1: n/a",
            "CI below 0): NOT SUPPORTED (B WRONG-WAY, T PASS;",
        ],
    )
    # AODV flat: the manipulation check fails, nothing of H1 is read.
    _has(
        _h1run_run(bp, su, 4.5, aodv_falls=False),
        [
            "with CI excluding 0: NO",
            "H1 clause 1 (on B): NOT READ (manipulation check failed)",
            "H1(a): NOT READ (manipulation check failed)",
        ],
        absent=("SUPPORTED (",),
    )
    # A seed short: UNAVAILABLE, H1 not read.
    _has(
        _h1run_run(bp, su, 4.5, short=("s250", B_ARM)),
        [
            "s250 termite-ahn: seeds missing [25]",
            "S endpoints: INCOMPLETE, verdicts UNAVAILABLE",
            "S rule, B (termite-ahn): UNAVAILABLE",
            "manipulation check, AODV PDR falls 25 -> 250 m/s with CI excluding 0: UNAVAILABLE",
            "H1: NOT READ (incomplete sample)",
        ],
    )
    # An open partition stops the reading.
    try:
        _h1run_run(bp, su, 4.5, unseen=("s25", T_ARM, 7))
    except SystemExit as e:
        msg = str(e.code)
        assert "does not close on 1 seed(s)" in msg and "s25 termite seed 7: unseen=3" in msg, msg
    else:
        raise AssertionError("self-test: an open partition did not stop the reading")
    # A file that is not its cell stops the reading: the two exchanged, an
    # earlier duplicate ##DROPID## row, a cell of another campaign.
    for kw, want in (
        ({"swap": True}, "s25-selftest-h1run.txt is not cell s25 of selftest-h1run"),
        ({"swap": True}, "##CONFIG## speed 250, expected 25"),
        ({"dup": ("s250", T_ARM, 7)}, "##DROPID## termite seed 7 written more than once"),
        (
            {"ref": "campaign/other"},
            "##PROV## ref campaign/other, expected campaign/selftest-h1run",
        ),
    ):
        try:
            _h1run_run(bp, su, 4.5, **kw)
        except SystemExit as e:
            assert want in str(e.code), (kw, e.code)
        else:
            raise AssertionError(f"self-test: {kw} did not stop the reading")
    assert h1run_cell_faults("s25", 25, "g", "") == [
        "##CONFIG## speed absent, expected 25",
        "##PROV## ref absent, expected campaign/g",
    ]
    assert partition_faults({"x": {1: {"delivered": "1"}}})[0][2].startswith("no termMac")
    assert "not a count" in partition_faults({"x": {1: dict.fromkeys(TERMINAL, "-1")}})[0][2]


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
    _self_test_amend1(bp, su)
    _self_test_h1run(bp, su)
    print("anchor_miss_verdict self-test: OK")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--sim-tools", required=True, help="swarm-routing/sim-tools' python/ directory")
    ap.add_argument("--cells", help="the collected cells (ns3-campaign collect --out)")
    ap.add_argument(
        "--generation",
        help=f"default anchor-miss-609a069; with --amendment 1, {AMEND1_GENERATION}",
    )
    ap.add_argument(
        "--amendment",
        choices=["1"],
        help="read S's cells with #5's Amendment 1 hops gate (comment 7482678376); never stage 1",
    )
    ap.add_argument(
        "--h1",
        action="store_true",
        help="with --amendment 1: also score #5's H1 on #6's run (this repository's arm on S)",
    )
    ap.add_argument(
        "--h1-run",
        action="store_true",
        help=f"read run H1's cells (default generation {H1RUN_GENERATION}; #6, comment 7553291033)",
    )
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    if a.h1 and a.amendment != "1":
        ap.error("--h1 needs --amendment 1 (stage 1 prints its H1 lines already)")
    if a.h1_run and (a.amendment or a.h1):
        ap.error("--h1-run takes neither --amendment nor --h1")
    bp, su = load_readers(a.sim_tools)
    if a.self_test:
        self_test(bp, su)
        return 0
    if not a.cells:
        ap.error("--cells is required (or --self-test)")
    if a.h1_run:
        gen = a.generation or H1RUN_GENERATION
        cells, drops, provs = load_h1run(a.cells, gen, bp)
        print(
            f"run H1 reading, generation {gen} (#6, comment 7553291033, accepted in comment "
            "7557907607; S's rule under #5's Amendment 1)"
        )
        for line in prov_lines(provs):
            print(line)
        print("\n".join(read_h1run(cells, drops, su)))
        return 0
    if a.amendment == "1":
        gen = a.generation or AMEND1_GENERATION
        cells, drops, provs = load_amend1(a.cells, gen, bp)
        print(
            f"anchor-miss S reading under #5's Amendment 1, generation {gen} "
            "(comment 7482678376, accepted in comment 7484289895)"
        )
        for line in prov_lines(provs):
            print(line)
        print("\n".join(read_amend1(cells, drops, su, a.h1)))
        return 0
    a.generation = a.generation or "anchor-miss-609a069"
    cells, drops, provs, checks, jobs = load(a.cells, a.generation, bp)
    print(f"anchor-miss stage-1 reading, generation {a.generation} (#5's rule; #59)")
    for line in prov_lines(provs):
        print(line)
    print("\n".join(read(cells, drops, su, checks, jobs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
