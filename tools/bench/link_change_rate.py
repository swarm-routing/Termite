#!/usr/bin/env python3
# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The link-state-change manipulation check of #5's run S, from seed 1's trace.

#5's pre-registration (https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757193490,
H2 "Manipulation check") reads the link-state-change rate per node per second
from `--dumpTrace` of seed 1 at each S speed (geometry at 250 m), against
[R05] Table 4.2, p. 89 (docs/fidelity.md): 1.18, 2.41, 5.88 and 11.25 at
1, 2, 5 and 10 m/s, i.e. at 25, 50, 125 and 250 m/s on S's 25x scale.
It is reported, and a gap of more than 25 % is flagged. Stage 2 runs it
(maintainer decision on #5, 2026-12-07; plan linkchange-609a069.yaml).

Input: the collected cells of that plan (`ns3-campaign collect --out`), one
per speed, each a routing-compare results.txt that also holds the ns-2
setdest trace routing-bench writes with `--dumpTrace=/dev/stdout`
(`$node_(i) set X_ ...` and `$ns_ at t "$node_(i) setdest x y speed"`, every
leg written when it ends, and each leg still under way at the stop written
then, to its position at `--time`, by the writer's own end-of-run step; 17
significant digits), and its `##ARGS##` line,
from which the field time (`--time`) and the range (`--range`) are read.

A link is a node pair within the range (`--propagation=range`: the
transmission range is a disc). Each node's track is piecewise linear, so the
pair distance is solved exactly on every interval where both tracks are
linear, and every crossing of the range is one link-state change (the state
at t = 0 is not a change). Over E changes, N nodes and T seconds:

- rate = E / (N T): each change of a link counted once (the reading used
  for the check, fixed before any trace was read: on Table 4.2's own
  scenario, 100 nodes, 50 x 50 m, 10 m range, 1 m/s, the steady-state rate of
  new links per node in isotropic constant-speed motion, 8 rho r v / pi,
  is 1.02; links also break at that rate, and each link has two ends, so
  the changes counted once per link come to 1.02 per node per second, near
  the table's 1.18, while counting each change at both ends would give 2.04);
- 2E / (N T): each change counted at both of the link's nodes, reported too.

    python3 -I tools/bench/link_change_rate.py --cells DIR [--generation G]
    python3 -I tools/bench/link_change_rate.py --self-test
"""

import argparse
import math
import os
import re
import shlex
import sys

GENERATION = "linkchange-609a069"
# [R05] Table 4.2, p. 89, at 1, 2, 5, 10 m/s; S's cells at 25x that speed.
TABLE_4_2 = (("lc25", 25, 1.18), ("lc50", 50, 2.41), ("lc125", 125, 5.88), ("lc250", 250, 11.25))
FLAG_GAP = 0.25  # #5: a gap of more than 25 % is flagged

SET_RE = re.compile(r"^\$node_\((\d+)\) set ([XYZ])_ (\S+)$")
LEG_RE = re.compile(r'^\$ns_ at (\S+) "\$node_\((\d+)\) setdest (\S+) (\S+) (\S+)"$')


def parse(text):
    """(start positions {i: [x, y]}, legs {i: [(t, x, y, speed)]}, ##ARGS## argv or None)."""
    start, legs, args = {}, {}, None
    for line in text.splitlines():
        line = line.strip()
        m = SET_RE.match(line)
        if m:
            i, axis, v = int(m.group(1)), m.group(2), float(m.group(3))
            if axis != "Z":
                start.setdefault(i, [None, None])["XY".index(axis)] = v
            continue
        m = LEG_RE.match(line)
        if m:
            t, i = float(m.group(1)), int(m.group(2))
            legs.setdefault(i, []).append(
                (t, float(m.group(3)), float(m.group(4)), float(m.group(5)))
            )
            continue
        if line.startswith("##ARGS## "):
            args = shlex.split(line[len("##ARGS## ") :])
    return start, legs, args


def arg(argv, name):
    for a in argv or ():
        if a.startswith(f"--{name}="):
            return a.split("=", 1)[1]
    return None


def track(p0, legs, t_end):
    """Segments (t0, t1, x0, y0, vx, vy) covering [0, t_end] for one node."""
    segs, (x, y), tc = [], p0, 0.0
    for t, tx, ty, speed in sorted(legs):
        if t > tc:
            segs.append((tc, t, x, y, 0.0, 0.0))
        d = math.hypot(tx - x, ty - y)
        dur = d / speed if speed > 0 else 0.0
        if dur > 0:
            segs.append((t, t + dur, x, y, (tx - x) / dur, (ty - y) / dur))
        x, y, tc = tx, ty, max(tc, t + dur)
    if tc < t_end:
        segs.append((tc, t_end, x, y, 0.0, 0.0))
    return segs


def crossings(a, b, rng, t_end):
    """Range crossings of two tracks' distance over (0, t_end]."""
    r2, n, i, j, t, state = rng * rng, 0, 0, 0, 0.0, None
    while i < len(a) and j < len(b) and t < t_end:
        sa, sb = a[i], b[j]
        t1 = min(sa[1], sb[1], t_end)
        if t1 > t:
            dx = (sa[2] + sa[4] * (t - sa[0])) - (sb[2] + sb[4] * (t - sb[0]))
            dy = (sa[3] + sa[5] * (t - sa[0])) - (sb[3] + sb[5] * (t - sb[0]))
            vx, vy = sa[4] - sb[4], sa[5] - sb[5]
            qa, qb, qc = vx * vx + vy * vy, 2 * (dx * vx + dy * vy), dx * dx + dy * dy - r2
            disc = qb * qb - 4 * qa * qc
            cuts = [0.0]
            if qa > 0 and disc > 0:
                s = math.sqrt(disc)
                cuts += sorted(
                    r for r in ((-qb - s) / (2 * qa), (-qb + s) / (2 * qa)) if 0 < r < t1 - t
                )
            cuts.append(t1 - t)
            # The link's state on each piece between roots, read at its midpoint: a change is
            # a state that differs from the one before, so a touch of the range (a tangent
            # pass, or a waypoint exactly on it) changes nothing.
            for lo, hi in zip(cuts, cuts[1:]):
                if hi > lo:
                    m = (lo + hi) / 2
                    now = qa * m * m + qb * m + qc < 0
                    if state is not None and now != state:
                        n += 1
                    state = now
            t = t1
        if sa[1] <= t:
            i += 1
        if sb[1] <= t:
            j += 1
    return n


def changes(start, legs, rng, t_end):
    """(N, E) for one trace."""
    nodes = sorted(start)
    if not nodes or nodes != list(range(len(nodes))) or any(None in start[k] for k in nodes):
        raise ValueError("trace: node start positions missing or not 0..N-1")
    tracks = [track(start[k], legs.get(k, []), t_end) for k in nodes]
    e = 0
    for p in range(len(tracks)):
        for q in range(p + 1, len(tracks)):
            e += crossings(tracks[p], tracks[q], rng, t_end)
    return len(nodes), e


def read_cell(path):
    with open(path, encoding="utf-8") as fh:
        start, legs, argv = parse(fh.read())
    if argv is None:
        raise ValueError(f"{path}: no ##ARGS## line")
    t_end, rng = arg(argv, "time"), arg(argv, "range")
    if t_end is None or rng is None or arg(argv, "firstRun") != "1" or arg(argv, "runs") != "1":
        raise ValueError(f"{path}: ##ARGS## must name --time, --range, --firstRun=1 and --runs=1")
    n, e = changes(start, legs, float(rng), float(t_end))
    return n, e, float(t_end), float(rng), arg(argv, "speed")


def report(cells, generation):
    out = [f"link-state-change manipulation check, generation {generation} (#5 H2; seed 1)"]
    for name, speed, table in TABLE_4_2:
        path = os.path.join(cells, f"{name}-{generation}.txt")
        if not os.path.isfile(path):
            out.append(f"  {name}: MISSING ({path})")
            continue
        n, e, t_end, rng, spd = read_cell(path)
        if spd != str(speed):
            raise ValueError(f"{path}: --speed={spd}, expected {speed}")
        rate = e / (n * t_end)
        gap = (rate - table) / table
        flag = "FLAGGED (gap > 25 %)" if abs(gap) > FLAG_GAP else "within 25 %"
        out.append(
            f"  {speed:>3} m/s: N={n} T={t_end:g} s range={rng:g} m changes E={e}; "
            f"E/(N T) = {rate:.3f} /node/s against Table 4.2's {table} ({gap:+.1%}): {flag}; "
            f"2E/(N T) = {2 * rate:.3f}"
        )
    return out


def self_test():
    # One node still at the origin, one crossing it at 100 m/s along x from -500 to 500 m:
    # in range (250 m) from t = 2.5 to 7.5 s: two changes.
    text = "\n".join(
        [
            "$node_(0) set X_ 0", "$node_(0) set Y_ 0", "$node_(0) set Z_ 0",
            "$node_(1) set X_ -500", "$node_(1) set Y_ 0", "$node_(1) set Z_ 0",
            '$ns_ at 0 "$node_(1) setdest 500 0 100"',
            "##RUN## 1 aodv 1 2 3",
            "##ARGS## routing-compare --runs=1 --firstRun=1 --time=20 --range=250 --speed=100",
        ]
    )  # fmt: skip
    start, legs, argv = parse(text)
    assert arg(argv, "time") == "20" and arg(argv, "range") == "250"
    assert changes(start, legs, 250.0, 20.0) == (2, 2)
    # A tangent pass (closest approach exactly at the range) changes nothing; a pass at 200 m: 2.
    tangent = {0: [0.0, 0.0], 1: [-500.0, 250.0]}
    assert changes(tangent, {1: [(0.0, 500.0, 250.0, 100.0)]}, 250.0, 20.0) == (2, 0)
    near = {0: [0.0, 0.0], 1: [-500.0, 200.0]}
    assert changes(near, {1: [(0.0, 500.0, 200.0, 100.0)]}, 250.0, 20.0) == (2, 2)
    # In range at t = 0 and leaving: one change (the initial state is not one); a pause then a
    # return leg: in again, so two.
    back = {0: [0.0, 0.0], 1: [100.0, 0.0]}
    legs2 = {1: [(0.0, 400.0, 0.0, 100.0), (5.0, 100.0, 0.0, 100.0)]}
    assert changes(back, legs2, 250.0, 20.0) == (2, 2), changes(back, legs2, 250.0, 20.0)
    assert changes(back, {1: [(0.0, 400.0, 0.0, 100.0)]}, 250.0, 20.0) == (2, 1)
    # A waypoint exactly on the range, then back: never out of range, no change (#286 review).
    touch = {0: [0.0, 0.0], 1: [100.0, 0.0]}
    legs3 = {1: [(0.0, 250.0, 0.0, 100.0), (1.5, 100.0, 0.0, 100.0)]}
    assert changes(touch, legs3, 250.0, 20.0) == (2, 0), changes(touch, legs3, 250.0, 20.0)
    # The trace cut at t_end: a crossing after it is not counted.
    assert changes(start, legs, 250.0, 5.0) == (2, 1)
    # Steady-state sanity on the check's own reading: 8 rho r v / pi on Table 4.2's scenario.
    assert abs(8 * (100 / 50**2) * 10 * 1 / math.pi - 1.0186) < 1e-3
    try:
        changes({1: [0.0, 0.0]}, {}, 250.0, 1.0)
    except ValueError:
        pass
    else:
        raise AssertionError("a trace without node 0 is refused")
    print("link_change_rate self-test: OK")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--cells", help="the collected cells (ns3-campaign collect --out)")
    ap.add_argument("--generation", default=GENERATION)
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    if a.self_test:
        self_test()
        return 0
    if not a.cells:
        ap.error("--cells is required (or --self-test)")
    try:
        print("\n".join(report(a.cells, a.generation)))
    except ValueError as e:
        sys.exit(f"link_change_rate: {e}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
