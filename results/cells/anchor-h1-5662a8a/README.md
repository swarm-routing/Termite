# Run H1: `anchor-h1-5662a8a`

#5's H1 on #6's arm, scored against AntHocNet's arm as the baseline. The run
was pre-registered on [#6](https://github.com/swarm-routing/Termite/issues/6):

- the draft is comment
  [7553291033](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7553291033);
- it was accepted with four recommendations in comment
  [7557907607](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7557907607).

H1's clauses are #5's
([comment 6757193490](https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757193490)).
S's rule is Amendment 1's
([comment 7482678376](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7482678376)).

The plan is
[`tools/bench/campaigns/anchor-h1-5662a8a.yaml`](../../../tools/bench/campaigns/anchor-h1-5662a8a.yaml)
(#314). Its header fixed the arms, the cells, the pins and the reading before
dispatch.

## Result

**H1: NOT SUPPORTED (clause 1 fails).** **H1(a): NOT SUPPORTED.** The lines
below are copied from [`reading.txt`](reading.txt), the output of
`anchor_miss_verdict.py --h1-run` on these cells, verbatim. Nothing on this
page is computed by hand.

```
  S rule, B (termite-ahn): PASS
  S rule, T (termite): PASS
  manipulation check, AODV PDR falls 25 -> 250 m/s with CI excluding 0: YES (-30.47 [-31.88, -29.06] (df 34.2) pp)
  H1 clause 1 (on B: B misses, or passes with both TTL shares >= 40 % and the 250 - 25 m/s TTL-share CI containing 0): FAILS (B passes; TTL share 35.11 / 6.24 %, not both >= 40 %; Δ -28.87 [-29.28, -28.45] (df 25.4) pp, excludes 0)
  H1 clause 2 (T passes where B does not, or T's TTL share at 25 m/s is below B's, CI of T - B below 0): HOLDS (T's TTL share at 25 m/s below B's)
  H1: NOT SUPPORTED (clause 1 fails)
  H1(a) (B misses, T passes, T - B TTL share at 25 m/s CI below 0): NOT SUPPORTED (B PASS, T PASS; T - B TTL share at 25 m/s -35.11 [-35.52, -34.70] (df 24.0) pp)
```

- **B** is AntHocNet's `termite-ahn`; **T** is this repository's `termite`.
- **AntHocNet's arm passes S** in these cells, under Amendment 1's rule.
  H1's premise is that the v2.5.0 miss came from that arm's TTL expiries.
- **B's TTL-expiry share is not flat and not above the floor.** It falls
  sharply from 25 to 250 m/s and is below 40 % at both speeds, so clause 1
  fails on both counts.
- **T passes S again**, as in run S (`anchor-s-amend1-a554afe`, #295).
- **H1(b)** is not part of this run: B and T differ in F, the duplicate list
  and the TTL all at once.

### Reported, not gated

The MAC shares, T − B paired by seed at each speed, and each arm's own hops
contrast are in `reading.txt`.

**T's TTL share is 0.00 on every seed.** `termTtl` is 0 on all 50 `termite`
rows, and the job-level `# drops termite … ttl=0.00` lines agree. So T's arm
booked no data packet dropped at the end of its TTL. #309 verified that this
booking fires, in a smoke run that dropped packets on the TTL.

T's TTL share only moves clause 2 and H1(a). Neither decides H1 here: clause 1
fails on B's share alone.

## Files

| File | What |
|------|------|
| `s25-…`, `s250-…-anchor-h1-5662a8a.txt` | the two cells as `ns3-campaign collect` wrote them: seeds 1..25 in five jobs each, all three arms per job (`--protocols=termite,termite-ahn,aodv`) |
| [`reading.txt`](reading.txt) | `anchor_miss_verdict.py --h1-run` on those cells, verbatim |

No `runs.tsv` or `verdicts.txt` is committed: the run log stayed with the
session that dispatched the campaign. The cells hold everything the reading
uses.

## Provenance

- 10 of 10 jobs ran from the tag `campaign/anchor-h1-5662a8a` (`freeze: true`).
- `##PROV##` gives one set across all 10 jobs (see the first lines of
  `reading.txt`):
  - commit 5662a8a;
  - image `ghcr.io/swarm-routing/ns3-dev@sha256:3217557e…`;
  - swarm-core@8181a491, routing-bench@c0b32385 (swarm-routing/sim-tools
    v1.3.0), adaptive@91875f76 (swarm-routing/AntHocNet), termite@5662a8a.
- hopsMean: `##ROUTE##` agrees with `##DROPID##` on all 150
  seed × arm × speed rows.
- The terminal-fate partition closes with `unseen=0` on every row.

## Reproduce

With swarm-routing/sim-tools at v1.3.0 checked out next to this repository:

```bash
python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python \
    --h1-run --cells results/cells/anchor-h1-5662a8a
```
