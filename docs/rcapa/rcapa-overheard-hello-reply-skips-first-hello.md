# TRM-002: a node that overhears a hello reply before its own hello skips it, so its neighbours never learn it

## Summary

| | |
|---|---|
| ID | TRM-002 |
| RCAPA ticket | [swarm-routing/Termite#260](https://github.com/swarm-routing/Termite/issues/260): `[rcapa] TRM-002 core: a node that overhears a hello reply before its own hello skips it, so its neighbours never learn it` |
| Status | investigated: **no defect against the fidelity sheet**; the behaviour is [R05] §4.2.6 as the sheet's row "ch. 4: hello" reads it. The maintainer kept the rule as written, no deviation (2026-12-02, [decision](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7346869521)) |
| Releases | none affected: the rule came with `14da45e` (swarm-routing/Termite#250), and the first release to contain it (`git tag --contains 14da45e`) is v0.2.0, which ships it as kept, with this record and the pinning test |
| Found | 2026-11-29, in swarm-routing/Termite#260, by the site worker running Termite's `core/` at `main` `eb5d620` in the browser simulator |
| Last checked | 2026-12-02: the core test below (50 seeds of the core's `Network` harness) and the sweep program, on the branch of swarm-routing/Termite#269 (from `main` `eff3c37`) on swarm-core v2.2.1 |
| Impact | on a quiet static network, some links are known one way only until seeds (one per node per 30 s period) or traffic cross them; route requests die one hop out meanwhile. The site's six-node line, one flow, 60 s: 12 of 117 delivered. No published number: no Termite release, no anchor yet |
| Fixed in | no code change: the preventive test pins the as-written rule and its bound. Release that carries the record and the test: [v0.2.0](https://github.com/swarm-routing/Termite/releases/tag/v0.2.0) ([doi:10.5281/zenodo.25576958](https://doi.org/10.5281/zenodo.25576958)) |

A hello reply is a unicast, and every node in range hears it (promiscuous
reception). Like every packet it deposits for its sender, so a node that
overhears a reply before its own first hello has a table that is not empty and,
by the sheet's rule, sends no hello. The node it overheard never hears from it
until a seed or other traffic, so that link is known one way only.

## Problem and detection

Reported on swarm-routing/Termite#260 ("Context"): a six-node static line
(0 to 5), one flow 0 to 5, 60 s, seed 1, in the site's simulator on Termite's
own `core/` at `eb5d620`. Only the end nodes 0 and 5 sent a hello; 1 and 4
replied by unicast; 2 and 3 overheard those replies and skipped their own
hello. Node 2 knew 1, node 1 never learnt 2, and node 0's RREQs reached 1 and
were dropped there (no neighbour but the arrival link) every 2 s until seeds
and later traffic laid trails: 12 of 117 delivered, 76 lost to the rreq
timeout. The ticket asked first whether [R05] intends this.

## Reproduction

```bash
# swarm-core v2.2.1 (the release swarm-core.lock names), as a local checkout
git clone --depth 1 --branch v2.2.1 https://github.com/swarm-routing/swarm-core ../swarm-core
make core-test SWARM_CORE_DIR=../swarm-core/core
# runs the whole core list (ctest has one case for it); this RCAPA's case is
# "hello: an overheard reply before the first hello (TRM-002)", and
# build/core-local/termite_core_tests prints one ok/FAIL line per case
```

The figures below come from a program on the same harness. It runs the
test's sweep and prints the counts the test asserts on; sampling every 0.05 s
finds the time at which every link is first known both ways:

```bash
cat > sweep.cc <<'EOF'
#include "termite-test-support.h"
#include <cstdio>
using namespace termite::core;
using namespace termite::core::test;
int main() {
    int oneWay = 0;
    double latest = 0;
    for (std::uint64_t seed = 1; seed <= 50; ++seed) {
        Network net(seed);
        for (int i = 0; i + 1 < 6; ++i) net.addLink(i, i + 1);
        net.start();
        net.events().runUntil(1.0);
        bool one = false;
        for (auto& [a, r] : net.routers())
            for (NodeAddress n : net.links(a)) one = one || r->knows(n) != net.node(n).knows(a);
        oneWay += one;
        double t = 1.0;
        for (;; t += 0.05) {
            net.events().runUntil(t);
            bool all = true;
            for (auto& [a, r] : net.routers())
                for (NodeAddress n : net.links(a)) all = all && r->knows(n);
            if (all || t > 60) break;
        }
        if (t > latest) latest = t;
        if (seed == 1) std::printf("seed 1: one way at 1 s %d, both ways at %.2f s\n", one, t);
    }
    std::printf("one way at 1 s: %d of 50; every link both ways by %.2f s at the latest\n",
                oneWay, latest);
}
EOF
g++ -std=c++23 -I core -I core/test -I ../swarm-core/core sweep.cc \
    build/core-local/libtermite_core.a build/core-local/swarm-core/libswarm_core.a -o sweep && ./sweep
```

- Release / commit: the issue was observed on Termite `main` `eff3c37`, which has no release carrying the hello rule. The test and this document were added in swarm-routing/Termite#269 (branch head `a9d9057` and later), so reproduce on its merge commit on `main` or later. swarm-core v2.2.1.
- Seed / run: the core's `Network` harness (`core/test/termite-test-support.h`): a six-node line with no traffic, seeds 1 to 50, every frame delivered (the harness loses none).
- Expected (the sheet's row "ch. 4: hello"): a node whose table is not empty sends no hello, "whatever made it so".
- Actual: as expected. In every one of the 50 seeds, fewer than 6 nodes send a hello in the first second; the scratch count was 2 or 3. At 1 s, some link is known one way only in 33 of the 50 seeds, seed 1 among them. Every link is known both ways by 29.5 s at the latest (seed 1: 22.9 s), after the seeds. This matches the site's report.

## Root cause: five whys

1. **Why does node 1 never learn node 2 from the hellos?** Node 2 sends no hello. Its table already holds node 1: `Router::onReceive` deposits for every packet heard and then `if (!table_.empty()) stopHello();` (`core/termite-router.cc:205` at `eff3c37`), and `helloTick` stops the run when the table is not empty (`:91`-`:96`). An overheard reply is not answered: a hello is answered only when `header.nextHop == kInvalidAddress` (`:258`), so 2 sends nothing to 1 either way.
2. **Why does an overheard reply fill node 2's table?** Every packet deposits for its source at every node that hears it, overhearers included: promiscuous reception, the sheet's row "ch. 4: hello" ("Like every packet a hello deposits, so the hearer learns its sender as a neighbour"), and eq. 4.1's deposit on every packet.
3. **Why does a node with a non-empty table not send its hello?** The sheet's row "ch. 4: hello" cites [R05] §4.2.6, p. 77 as "As written": an isolated node (empty table) broadcasts hellos until a reply, and "the run stops once the table is not empty, whatever made it so". swarm-routing/Termite#201 pre-registered the same as rule 1 before the code ([comment](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)). The code implements the rule as specified.
4. **Why does the one-way link last up to a seed period?** On a static network with no traffic the only packets a node sends once its table is not empty are seeds: one per seed period (30 s, [R05] Table 4.1), the first in U[0, 30 s) (sheet rows "seeds per period", "seed start phase"). The bound assumes the seed arrives: a seed is a unicast walk, not retransmitted, so each seed lost on the link adds one seed period to the wait. In the harness no frame is lost, and the sweep's longest wait, 29.5 s, is inside the bound. A lossy radio (ns-3, the site) can wait longer. Under traffic or mobility other packets cross the link sooner (the site's manet runs delivered 40/111, 30/109, 13/107).
5. **Why did our checks not show it?** They do not test a static line without traffic at the hello's time scale: `TestHelloSeedGrid` (`core/test/test-hello-seed.cc`) checks that every node learns its neighbours within 90 s, which seeds satisfy, and the ns-3 `RouteDiscoveryTestCase` lays trails by hand (swarm-routing/Termite#260, "Context"). Since the behaviour is the specified one, nothing let a defect through; what was missing was a test that states the consequence.

## Diagrams

### The exchange on the line

```mermaid
sequenceDiagram
    participant N0 as node 0
    participant N1 as node 1
    participant N2 as node 2
    N0->>N1: hello, broadcast, table empty
    N1->>N0: reply, unicast
    Note over N2: overhears the reply, deposits for node 1
    Note over N2: table not empty, so its first hello is skipped
    N0->>N1: RREQ for node 5
    Note over N1: no neighbour but the arrival link, RREQ dropped
    N2->>N1: a seed, up to 30 s later
    Note over N1: now knows node 2
```

### Components involved

```mermaid
classDiagram
    class Router {
        onReceive()
        helloTick()
        stopHello()
        replyHello()
    }
    class PheromoneTable {
        empty()
    }
    class Config {
        helloPeriod
        helloPhase
        seedPeriod
    }
    Router --> PheromoneTable : deposit on every packet heard
    Router --> Config
```

## Corrective actions

| Action | Where | Status |
|--------|-------|--------|
| None in the code: it does what the sheet's row "ch. 4: hello" and swarm-routing/Termite#201 rule 1 say | the PR that adds this document | done (no change) |
| The maintainer decides whether to keep [R05] §4.2.6 as written (recommended: Termite is a comparator arm, golden rule 11, and the effect lasts about one seed period when seeds arrive, one more for each seed lost) or to record a deviation on the sheet (for example: a node that has only overheard others still sends its first hello) | [swarm-routing/Termite#260](https://github.com/swarm-routing/Termite/issues/260) | done: kept as written, no deviation ([decision](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7346869521), 2026-12-02); the sheet's row "ch. 4: hello" records it |

## Preventive actions

| Action | Where | Status |
|--------|-------|--------|
| Core test `TestHelloOverheardReply` (`core/test/test-hello-seed.cc`): an overheard reply before the first hello leaves the node with no hello and its sender as a neighbour; on the six-node line, seeds 1 to 50, not every node sends a hello in any seed. At 1 s a link is known one way only, in seed 1 and in at least half the seeds. In every seed every link is known both ways at some time by 31 s; the harness loses no frame, and a neighbour row may decay away later. A change to the hello rule fails it, so a deviation has to update the test and the sheet together | the PR that adds this document | done |

## Timeline

| Date | Event |
|------|-------|
| 2026-11-28 | Hello and seed in the core (swarm-routing/Termite#250, `14da45e`), as pre-registered on swarm-routing/Termite#201 |
| 2026-11-29 | Seen by the site worker on `eb5d620`; RCAPA ticket opened (swarm-routing/Termite#260) |
| 2026-12-02 | Hypothesis, source, reproduction and verdict logged on the ticket ([hypothesis](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341957583), [source](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341959924), [reproduce](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341965751), [verdict](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341967616)) |
| 2026-12-02 | This document and the preventive core test (swarm-routing/Termite#269, `c8fe73a`) |
| 2026-12-02 | The maintainer keeps [R05] §4.2.6 as written, no deviation ([decision](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7346869521), [logged](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7346911219)) |
| 2026-12-23 | v0.2.0 released with the record and the test |
| 2026-12-27 | The site, which found it, runs green on v0.2.0 with the rule as kept ([Pages run 52132502362](https://github.com/swarm-routing/swarm-routing.github.io/actions/runs/52132502362), `dc30f5d`) |

## Links

- [swarm-routing/Termite#260](https://github.com/swarm-routing/Termite/issues/260), the ticket and its logged steps
- swarm-routing/Termite#201 (the pre-registration), swarm-routing/Termite#250 (the code)
- `docs/fidelity.md`, rows "ch. 4: hello", "hello period", "first hello phase", "seed period"
