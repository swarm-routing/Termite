# TRM-002: a node that overhears a hello reply before its own hello skips it, so its neighbours never learn it

## Summary

| | |
|---|---|
| ID | TRM-002 |
| RCAPA ticket | [swarm-routing/Termite#260](https://github.com/swarm-routing/Termite/issues/260): `[rcapa] TRM-002 core: a node that overhears a hello reply before its own hello skips it, so its neighbours never learn it` |
| Status | investigated: **no defect against the fidelity sheet**; the behaviour is [R05] §4.2.6 as the sheet's row "ch. 4: hello" reads it. Open on the maintainer's decision whether to keep the rule as written (recommended) or record a deviation |
| Releases | none affected: the rule came with `14da45e` (swarm-routing/Termite#250), and `git tag --contains 14da45e` prints nothing (the one tag, `v0.1.0`, is `a114db4`, 2026-11-11). The `termite-core` vcpkg port is not published |
| Found | 2026-11-29, in swarm-routing/Termite#260, by the site worker running Termite's `core/` at `main` `eb5d620` in the browser simulator |
| Last checked | 2026-12-02: the core test below and a 50-seed sweep of the core's `Network` harness, at `main` `eff3c37` on swarm-core v2.2.1 |
| Impact | on a quiet static network, some links are known one way only until seeds (one per node per 30 s period) or traffic cross them; route requests die one hop out meanwhile. The site's six-node line, one flow, 60 s: 12 of 117 delivered. No published number: no Termite release, no anchor yet |
| Fixed in | no code change: the preventive test pins the as-written rule and its bound |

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
# the case: "hello: an overheard reply before the first hello (TRM-002)"
```

- Release / commit: Termite `main` `eff3c37` (no release carries the hello rule); swarm-core v2.2.1.
- Seed / run: the core's `Network` harness (`core/test/termite-test-support.h`), seed 1, six-node line, no traffic; a scratch sweep of seeds 1 to 50 with the same harness.
- Expected (the sheet's row "ch. 4: hello"): a node whose table is not empty sends no hello, "whatever made it so".
- Actual: as expected. Every one of 50 seeds: only 2 or 3 of the 6 nodes send a hello in the first second. 33 of 50 seeds: some link is known one way only for more than 1 s; every link is known both ways by 29.5 s at the latest (seed 1: 22.9 s), after the seeds. This matches the site's report.

## Root cause: five whys

1. **Why does node 1 never learn node 2 from the hellos?** Node 2 sends no hello. Its table already holds node 1: `Router::onReceive` deposits for every packet heard and then `if (!table_.empty()) stopHello();` (`core/termite-router.cc:205` at `eff3c37`), and `helloTick` stops the run when the table is not empty (`:91`-`:96`). An overheard reply is not answered: a hello is answered only when `header.nextHop == kInvalidAddress` (`:258`), so 2 sends nothing to 1 either way.
2. **Why does an overheard reply fill node 2's table?** Every packet deposits for its source at every node that hears it, overhearers included: promiscuous reception, the sheet's row "ch. 4: hello" ("Like every packet a hello deposits, so the hearer learns its sender as a neighbour"), and eq. 4.1's deposit on every packet.
3. **Why does a node with a non-empty table not send its hello?** The sheet's row "ch. 4: hello" cites [R05] §4.2.6, p. 77 as "As written": an isolated node (empty table) broadcasts hellos until a reply, and "the run stops once the table is not empty, whatever made it so". swarm-routing/Termite#201 pre-registered the same as rule 1 before the code ([comment](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)). The code implements the rule as specified.
4. **Why does the one-way link last up to a seed period?** On a static network with no traffic the only packets a node sends once its table is not empty are seeds: one per seed period (30 s, [R05] Table 4.1), the first in U[0, 30 s) (sheet rows "seeds per period", "seed start phase"). The sweep's longest wait, 29.5 s, is inside that bound; under traffic or mobility other packets cross the link sooner (the site's manet runs delivered 40/111, 30/109, 13/107).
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
| The maintainer decides whether to keep [R05] §4.2.6 as written (recommended: Termite is a comparator arm, golden rule 11, and the effect is bounded by the seed period) or to record a deviation on the sheet (for example: a node that has only overheard others still sends its first hello) | [swarm-routing/Termite#260](https://github.com/swarm-routing/Termite/issues/260) | open |

## Preventive actions

| Action | Where | Status |
|--------|-------|--------|
| Core test `TestHelloOverheardReply` (`core/test/test-hello-seed.cc`): an overheard reply before the first hello leaves the node with no hello and its sender as a neighbour; on the six-node line (seed 1) not every node sends a hello, a link is known one way only at 1 s, and every link is known both ways by 31 s. A change to the hello rule fails it, so a deviation has to update the test and the sheet together | the PR that adds this document | done |

## Timeline

| Date | Event |
|------|-------|
| 2026-11-28 | Hello and seed in the core (swarm-routing/Termite#250, `14da45e`), as pre-registered on swarm-routing/Termite#201 |
| 2026-11-29 | Seen by the site worker on `eb5d620`; RCAPA ticket opened (swarm-routing/Termite#260) |
| 2026-12-02 | Hypothesis, source, reproduction and verdict logged on the ticket ([hypothesis](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341957583), [source](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341959924), [reproduce](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341965751), [verdict](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7341967616)) |
| 2026-12-02 | This document and the preventive core test; the maintainer's decision open |

## Links

- [swarm-routing/Termite#260](https://github.com/swarm-routing/Termite/issues/260), the ticket and its logged steps
- swarm-routing/Termite#201 (the pre-registration), swarm-routing/Termite#250 (the code)
- `docs/fidelity.md`, rows "ch. 4: hello", "hello period", "first hello phase", "seed period"
