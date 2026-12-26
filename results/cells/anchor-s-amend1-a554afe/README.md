# Run S under #5's Amendment 1: `anchor-s-amend1-a554afe`

Stage 2 of the anchor-miss pre-registration
([#5](https://github.com/swarm-routing/Termite/issues/5)), Amendment 1
(proposed in comment
[7482678376](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7482678376),
accepted in comment
[7484289895](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7484289895)).
The plan is
[`tools/bench/campaigns/anchor-s-amend1-a554afe.yaml`](../../../tools/bench/campaigns/anchor-s-amend1-a554afe.yaml)
(#291). Its header holds the cells, the pins and the reading rule, all fixed
before dispatch. It replaces `anchor-s-amend1-af48768`, which was withdrawn
unread on 2026-12-08 when every protocol moved to one ns-3.49 image.

## Result

**S under Amendment 1: PASS.** Both gates pass:

- **PDR gate:** termite's 250 − 25 m/s contrast has its CI below 0.
- **Hops gate:** the termite − AODV difference-in-differences has its CI
  above 0.

The manipulation check also holds: AODV's PDR falls from 25 to 250 m/s with
its CI excluding 0. P's stage-1 PASS stands, so #5's outcome table gives
**H3**: the v2.5.0 miss was power, and S becomes the Termite anchor (H1 is
still scored on #6's run). The numbers are in [`reading.txt`](reading.txt),
the script's output verbatim. Nothing on this page is computed by hand.

### Correction: termite's `# drops` values

The `# drops termite` lines of these cells, and the termite "job-level
`# drops mac=`" means [`reading.txt`](reading.txt) and [`h1.txt`](h1.txt) quote
from them (27.91 % at 25 m/s, 50.36 % at 250 m/s), count MAC loss events, not
packets: a packet that is resent and lost again counts twice, so the causes sum
to 127 to 152 % ([#347](https://github.com/swarm-routing/Termite/issues/347)).
Do not read them as shares of the packets. The same runs with per-packet fates
are in run H1 (the 25 and 250 m/s termite `##RUN##` rows are identical), whose
[`reading.txt`](../anchor-h1-5662a8a/reading.txt) gives the MAC share as #5
defines it, `termMac + termTx`: 59.26 % at 25 m/s and 86.49 % at 250 m/s.

No verdict changes: the MAC shares are reported, not gated, and the gates read
PDR and hops. The files stay as they were collected.

## Files

| File | What |
|------|------|
| `s25-…`, `s50-…`, `s125-…`, `s250-…-anchor-s-amend1-a554afe.txt` | the four cells as `ns3-campaign collect` wrote them: seeds 1..25 in five jobs each, both arms per job (`--protocols=termite,aodv`) |
| [`reading.txt`](reading.txt) | `anchor_miss_verdict.py --amendment 1` on those cells, verbatim |
| [`h1.txt`](h1.txt) | the same reading with `--h1`, verbatim: #5's H1 scored on #6's run (this repository's arm on S). H1 is NOT DECIDED: no AntHocNet-arm S cell, and no per-seed TTL share for this arm |
| [`verdicts.txt`](verdicts.txt) | `ns3-campaign verdicts` on the plan, verbatim (single-arm plan: `##PERF##` cost lines only, no paired verdict) |
| [`runs.tsv`](runs.tsv) | label → GitHub Actions run id, one line per job |

## Provenance

- 20 of 20 jobs succeeded. All of them ran from the tag
  `campaign/anchor-s-amend1-a554afe`, which names
  `a554afeac5154c97f2ed8b4ae2eed15cc9eb1567` (`freeze: true`).
- `##PROV##`: one set across all 20 jobs (`reading.txt`, first lines):
  - commit a554afe;
  - image `ghcr.io/swarm-routing/ns3-dev@sha256:adf4c856…`
    (`3.49-optimized-9d86ec5`);
  - swarm-core@8181a491, routing-bench@5c2e6b93 (swarm-routing/sim-tools),
    termite@a554afe.
- `collect` rejected no cell.
- hopsMean: `##ROUTE##` was confirmed by `##DROPID##` on all 200
  seed × arm × speed rows, with 0 disagreeing.

## Reproduce

With swarm-routing/sim-tools at 5c2e6b9 checked out next to this repository:

```bash
G=anchor-s-amend1-a554afe
export NS3_CAMPAIGN_DISPATCHER=rest
C="python3 ../sim-tools/python/ns3_tool/campaign.py"
mkdir -p .campaign/$G && cp results/cells/$G/runs.tsv .campaign/$G/   # the run log
$C collect tools/bench/campaigns/$G.yaml --out .campaign/$G/cells     # while the artifacts last (7 days)
python3 -I tools/bench/anchor_miss_verdict.py --sim-tools ../sim-tools/python \
    --amendment 1 --generation $G --cells results/cells/$G
```

The reading runs on the committed cells alone. `collect` is needed only to
fetch them again.
