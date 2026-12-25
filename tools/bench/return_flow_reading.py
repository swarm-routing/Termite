#!/usr/bin/env python3
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The reading of the return-flow run (#334), fixed before the run.

The claim under test: Termite loses its packets on a static network because
the flows are one-way, so nothing refreshes the trail towards a destination
(docs/fidelity.md, eq. 4.1). Four cells, each with termite, aodv and olsr:
{static-mesh, grid-rwp} x {oneway, return}. The return cells add to each of the
same 20 flows its reverse, at the same rate, 0.25 s later.

Per seed, FORWARD PDR = the delivered share of the 20 original flows alone:

- delivered: the per-flow counts of the last `# series` line (--diag
  --seriesEvery=299.5), every flow of a one-way cell, the even ones of a return
  cell (tools/bench/fixtures/return-flow.flows alternates forward, return);
- offered: the packets the one-way cell offered at that seed (its ##DROPID##
  partition). The forward flows are the same rows in both fixtures.

A seed is rejected, with its reason, when a line is missing, when the per-flow
counts do not add up to ##DROPID## `delivered`, or when the partition does not
name every packet (`unseen` not 0). Any rejected or missing seed makes the
verdict INCOMPLETE: nothing is scored on part of the seeds.

AMENDMENT (2026-12-25, accepted by the maintainer on #334), made after the
cells were collected and before any result was computed: 7 of the 240 rows, all
on grid-rwp, differ by one packet because the two counts are taken differently.
On grid-rwp, which is reported and not gated, a one-packet difference is kept
and listed under the table when the row itself explains it: one short with
hopsN = delivered and no duplicate (it arrived after the last sample), or one
over with one duplicate arrival (hopsDup=1). On static-mesh, the gate, nothing
changed: any difference is rejected. The gate, its threshold and the seeds are
the pre-registered ones.

Gate: static-mesh, termite, paired by seed, 95 % t intervals. With
gain = forward PDR(return) - forward PDR(oneway), loss = 100 - forward PDR(oneway):

- CONFIRMED: the interval of (gain - loss / 2) is above 0: the return flow
  recovers more than half of what one-way traffic loses, so the missing return
  traffic is the main cause;
- PARTIAL: only the interval of gain is above 0: a cause, not the main one;
- NOT CONFIRMED: anything else.

Reported, not gated: the same on grid-rwp, where moving nodes lose packets for
other reasons too; the other arms' gains; and termite minus each arm inside one
traffic form. A return cell offers twice the load, so PDR is never compared
between the two forms as protocol quality.

    python3 -I tools/bench/return_flow_reading.py --sim-tools ../sim-tools/python \\
        --cells DIR --generation G [--seeds 21-40]
    python3 -I tools/bench/return_flow_reading.py --sim-tools ../sim-tools/python --self-test
"""

import argparse
import os
import re
import sys

ARMS = ("termite", "aodv", "olsr")
FAMILIES = ("static-mesh", "grid-rwp")
FLOWS = 20
SERIES = re.compile(r"^# series (\S+) seed=(\d+) t=\S+ .*\brx=([\d,]*)$")
FATES = ("delivered", "termMac", "termRoute", "termTtl", "termOther", "termTx", "termAtNode")


def load_tools(path):
    path = os.path.abspath(path)
    if not os.path.isfile(os.path.join(path, "ns3_tool", "bench_parse.py")):
        sys.exit(f"return_flow_reading: no ns3_tool/bench_parse.py under {path}")
    sys.path.insert(0, path)
    from ns3_tool import bench_parse, stats_util

    return bench_parse, stats_util


def explained(total, fields):
    """Why the row itself explains a one-packet difference, or "" (the amendment)."""
    delivered = int(fields["delivered"])
    hops, dup = int(fields.get("hopsN", -1)), int(fields.get("hopsDup", -1))
    if delivered - total == 1 and hops == delivered and dup == 0:
        return "one arrival after the last sample"
    if total - delivered == 1 and hops == total and dup == 1:
        return "one duplicate arrival"
    return ""


def read_cell(text, bp, flows, gated=True):
    """({(arm, seed): (per-flow deliveries, offered)}, {(arm, seed): why rejected},
    {(arm, seed): the explained difference kept, never on a gated cell})."""
    rx, good, bad, kept = {}, {}, {}, {}
    for line in text.splitlines():
        m = SERIES.match(line)
        if m:
            rx[m.group(1), int(m.group(2))] = [int(x) for x in m.group(3).split(",") if x]
    for arm, seeds in bp.parse_dropid(text).items():
        for seed, fields in seeds.items():
            key, counts = (arm, seed), rx.get((arm, seed))
            missing = [k for k in (*FATES, "unseen") if k not in fields]
            if missing:
                bad[key] = "##DROPID## has no " + ", ".join(missing)
            elif counts is None:
                bad[key] = "no # series line"
            elif len(counts) != flows:
                bad[key] = f"{len(counts)} flows, not {flows}"
            elif sum(counts) != int(fields["delivered"]) and (
                gated or not explained(sum(counts), fields)
            ):
                bad[key] = f"flows add up to {sum(counts)}, delivered={fields['delivered']}"
            elif int(fields["unseen"]) != 0:
                bad[key] = f"unseen={fields['unseen']}"
            else:
                good[key] = (counts, sum(int(fields[k]) for k in FATES))
                if sum(counts) != int(fields["delivered"]):
                    kept[key] = (
                        f"flows add up to {sum(counts)}, delivered={fields['delivered']}: "
                        + explained(sum(counts), fields)
                    )
    return good, bad, kept


def forward_pdr(oneway, ret, arm, seeds):
    """[(one-way, return)] forward PDR in %, one pair per seed."""
    pairs = []
    for s in seeds:
        counts, offered = oneway[arm, s]
        pairs.append((100.0 * sum(counts) / offered, 100.0 * sum(ret[arm, s][0][::2]) / offered))
    return pairs


def interval(xs, su):
    m = sum(xs) / len(xs)
    h = su.t_halfwidth(su.sample_sd(xs), len(xs))
    return m, m - h, m + h


def verdict(pairs, su):
    gain = [r - o for o, r in pairs]
    if interval([g - (100.0 - o) / 2 for g, (o, _) in zip(gain, pairs)], su)[1] > 0:
        return "CONFIRMED"
    return "PARTIAL" if interval(gain, su)[1] > 0 else "NOT CONFIRMED"


def show(w):
    return f"{w[0]:+.2f} [{w[1]:+.2f}, {w[2]:+.2f}] pp"


def read(texts, seeds, bp, su):
    """The report's lines, from {(family, form): cell text}."""
    out, cells, faults, notes = [], {}, [], []
    for fam in FAMILIES:
        for form, flows in (("oneway", FLOWS), ("return", 2 * FLOWS)):
            good, bad, kept = read_cell(
                texts.get((fam, form), ""), bp, flows, gated=fam == "static-mesh"
            )
            notes += [f"  kept: {fam}-{form} {a} seed {s}: {w}" for (a, s), w in kept.items()]
            cells[fam, form] = good
            for arm in ARMS:
                for s in seeds:
                    if (arm, s) not in good:
                        why = bad.get((arm, s), "no ##DROPID## line")
                        faults.append(f"{fam}-{form} {arm} seed {s}: {why}")
    if notes:
        notes.insert(0, "one-packet differences on grid-rwp, kept (the amendment):")
    if faults:
        return [
            *faults,
            *notes,
            f"VERDICT INCOMPLETE: {len(faults)} (cell, arm, seed) missing or rejected",
        ]
    for fam in FAMILIES:
        one, ret = cells[fam, "oneway"], cells[fam, "return"]
        out.append(f"{fam}, n = {len(seeds)} seeds")
        for arm in ARMS:
            pairs = forward_pdr(one, ret, arm, seeds)
            n = len(pairs)
            gain = interval([r - o for o, r in pairs], su)
            half = interval([r - o - (100.0 - o) / 2 for o, r in pairs], su)
            out.append(
                f"  {arm}: forward PDR one-way {sum(o for o, _ in pairs) / n:.2f} %, "
                f"with return flow {sum(r for _, r in pairs) / n:.2f} %, gain {show(gain)}, "
                f"gain - loss/2 {show(half)}"
            )
        for form in ("oneway", "return"):
            c = cells[fam, form]

            def pdr(arm, s, c=c):
                counts, offered = c[arm, s]
                return 100.0 * sum(counts) / offered

            for ref in ARMS[1:]:
                d = interval([pdr("termite", s) - pdr(ref, s) for s in seeds], su)
                out.append(f"  {form}, all flows: termite - {ref} {show(d)} (reported, not gated)")
    out += notes
    gate = forward_pdr(
        cells["static-mesh", "oneway"], cells["static-mesh", "return"], "termite", seeds
    )
    out.append(f"VERDICT {verdict(gate, su)} (static-mesh, termite, forward PDR)")
    return out


def synthetic(seeds, oneway_pdr, return_pdr):
    """Cells of 100 packets per flow at the given forward PDRs (varied by seed)."""
    texts = {}
    for fam in FAMILIES:
        for form, flows, pdr in (("oneway", FLOWS, oneway_pdr), ("return", 2 * FLOWS, return_pdr)):
            lines = []
            for s in seeds:
                for arm in ARMS:
                    # a return flow delivers all: reading it as forward would show
                    rx = [100 if flows > FLOWS and i % 2 else pdr + s % 3 for i in range(flows)]
                    lines.append(
                        f"# series {arm} seed={s} t=299.5 ctrl=1 ant=0 rx=" + ",".join(map(str, rx))
                    )
                    lines.append(
                        f"##DROPID## {s} {arm} delivered={sum(rx)} termMac=0 "
                        f"termRoute={100 * flows - sum(rx)} termTtl=0 termOther=0 termTx=0 "
                        "termAtNode=0 unseen=0"
                    )
            texts[fam, form] = "\n".join(lines)
    return texts


def self_test(bp, su):
    seeds = range(1, 7)
    for one, ret, want in (
        (50, 95, "VERDICT CONFIRMED"),
        (50, 60, "VERDICT PARTIAL"),
        (50, 50, "VERDICT NOT CONFIRMED"),
        (50, 40, "VERDICT NOT CONFIRMED"),
    ):
        got = read(synthetic(seeds, one, ret), seeds, bp, su)
        assert got[-1].startswith(want), (one, ret, got[-1])
        assert f"with return flow {ret + 1:.2f} %" in got[1], got[1]  # forward flows only
    key = ("static-mesh", "return")
    for old, new, why in (
        ("seed=3 ", "seed=93 ", "no # series line"),
        ("delivered=", "delivered=1", "add up to"),
        ("unseen=0", "unseen=2", "unseen=2"),
        (" termMac=0", "", "has no termMac"),
    ):
        texts = synthetic(seeds, 50, 95)
        texts[key] = texts[key].replace(old, new)
        got = read(texts, seeds, bp, su)
        assert got[-1].startswith("VERDICT INCOMPLETE") and why in got[0], (why, got)
    # The amendment: an explained one-packet difference is kept on grid-rwp only.
    for fam, change, hops, ok in (
        ("grid-rwp", +1, "hopsN={d} hopsDup=0", True),
        ("grid-rwp", -1, "hopsN={t} hopsDup=1", True),
        ("grid-rwp", +1, "hopsN={t} hopsDup=0", False),
        ("grid-rwp", -1, "hopsN={d} hopsDup=0", False),
        ("grid-rwp", +2, "hopsN={d} hopsDup=0", False),
        ("static-mesh", +1, "hopsN={d} hopsDup=0", False),
        ("static-mesh", -1, "hopsN={t} hopsDup=1", False),
    ):
        texts = synthetic(seeds, 50, 95)
        line = next(x for x in texts[fam, "oneway"].splitlines() if "##DROPID## 1 termite" in x)
        t = int(re.search(r"delivered=(\d+)", line).group(1))
        new = line.replace(f"delivered={t}", f"delivered={t + change}")
        texts[fam, "oneway"] = texts[fam, "oneway"].replace(
            line, new + " " + hops.format(d=t + change, t=t)
        )
        got = read(texts, seeds, bp, su)
        assert got[-1].startswith("VERDICT CONFIRMED" if ok else "VERDICT INCOMPLETE"), (fam, got)
        assert any("  kept: " in x for x in got) == ok, (fam, change, hops, got)
        if ok:  # an incomplete report still lists what was kept
            del texts["static-mesh", "return"]
            got = read(texts, seeds, bp, su)
            assert got[-1].startswith("VERDICT INCOMPLETE"), got[-1]
            assert any("  kept: " in x for x in got), got
    got = read(synthetic(range(1, 6), 50, 95), seeds, bp, su)
    assert got[-1].startswith("VERDICT INCOMPLETE") and "no ##DROPID## line" in got[0], got
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fixtures")
    rows = {}
    for name in ("one-way", "return-flow"):
        with open(os.path.join(here, name + ".flows"), encoding="utf-8") as f:
            rows[name] = [ln.split() for ln in f if ln.strip() and not ln.startswith("#")]
    assert len(rows["one-way"]) == FLOWS and rows["return-flow"][::2] == rows["one-way"]
    for fwd, back in zip(rows["one-way"], rows["return-flow"][1::2]):
        assert back[:2] == fwd[1::-1] and back[3:] == fwd[3:], (fwd, back)
        assert abs(float(back[2]) - float(fwd[2]) - 0.25) < 1e-9, (fwd, back)
    print("return_flow_reading self-test: ok")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n", maxsplit=1)[0])
    ap.add_argument("--sim-tools", required=True, help="swarm-routing/sim-tools' python/ directory")
    ap.add_argument("--cells", help="where `ns3-campaign collect` wrote the cells")
    ap.add_argument("--generation")
    ap.add_argument("--seeds", default="21-40", help="first-last")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    bp, su = load_tools(a.sim_tools)
    if a.self_test:
        return self_test(bp, su)
    if not (a.cells and a.generation):
        ap.error("--cells and --generation are required")
    m = re.fullmatch(r"(\d+)-(\d+)", a.seeds)
    if not m or int(m.group(1)) >= int(m.group(2)):
        ap.error("--seeds takes first-last, at least two seeds: an interval needs them")
    first, last = int(m.group(1)), int(m.group(2))
    texts = {}
    for fam in FAMILIES:
        for form in ("oneway", "return"):
            path = os.path.join(a.cells, f"{fam}-{form}-{a.generation}.txt")
            if os.path.isfile(path):
                with open(path, encoding="utf-8") as f:
                    texts[fam, form] = f.read()
    print("\n".join(read(texts, range(first, last + 1), bp, su)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
