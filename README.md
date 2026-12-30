# Termite

<!-- org-sync:begin badges -->
| Group | Badges |
| --- | --- |
| Build | [![CI](https://github.com/swarm-routing/Termite/actions/workflows/ns3.yml/badge.svg)](https://github.com/swarm-routing/Termite/actions/workflows/ns3.yml) [![Built on: ns3-dev](https://img.shields.io/badge/built%20on-ns3--dev%20image-blue?logo=docker)](https://github.com/orgs/swarm-routing/packages/container/package/ns3-dev) |
| Quality | [![Quality Gate Status](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_Termite&metric=alert_status)](https://sonarcloud.io/summary/new_code?id=swarm-routing_Termite) [![Bugs](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_Termite&metric=bugs)](https://sonarcloud.io/summary/new_code?id=swarm-routing_Termite) [![Security Rating](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_Termite&metric=security_rating)](https://sonarcloud.io/summary/new_code?id=swarm-routing_Termite) [![Maintainability Rating](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_Termite&metric=sqale_rating)](https://sonarcloud.io/summary/new_code?id=swarm-routing_Termite) [![codecov](https://codecov.io/gh/swarm-routing/Termite/branch/main/graph/badge.svg)](https://codecov.io/gh/swarm-routing/Termite/tree/main) [![CodeRabbit Pull Request Reviews](https://img.shields.io/coderabbit/prs/github/swarm-routing/Termite?utm_source=oss&utm_medium=github&utm_campaign=swarm-routing%2FTermite&labelColor=171717&color=FF570A&link=https%3A%2F%2Fcoderabbit.ai&label=CodeRabbit+Reviews)](https://coderabbit.ai) |
| Release | [![Release](https://img.shields.io/github/v/release/swarm-routing/Termite?sort=semver&cacheSeconds=1800)](https://github.com/swarm-routing/Termite/releases) [![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.24124722.svg)](https://doi.org/10.5281/zenodo.24124722) [![Cite](https://img.shields.io/badge/cite-CITATION.cff-blue)](CITATION.cff) [![Licence: GPL-2.0-only, core/ MIT OR GPL-2.0-only](https://img.shields.io/badge/licence-GPL--2.0--only%2C%20core%2F%20MIT%20OR%20GPL--2.0--only-blue)](LICENSING.md) |
| Trust | [![OpenSSF Scorecard](https://api.securityscorecards.dev/projects/github.com/swarm-routing/Termite/badge)](https://scorecard.dev/viewer/?uri=github.com/swarm-routing/Termite) [![OpenSSF Best Practices](https://www.bestpractices.dev/projects/16814/badge)](https://www.bestpractices.dev/projects/16814) |
| Stack | [![C++23](https://img.shields.io/badge/C%2B%2B-23-blue?logo=cplusplus)](AGENTS.md) [![Runs on ns-3](https://img.shields.io/badge/runs%20on-ns--3-informational)](https://www.nsnam.org) |
| Community & docs | [![Colony Arena: Termite](https://img.shields.io/badge/Colony%20Arena-project%20page-orange)](https://swarm-routing.github.io/projects/Termite/) [![Open RCAPA](https://img.shields.io/github/issues/swarm-routing/Termite/rcapa?label=open%20RCAPA&color=blue)](https://github.com/swarm-routing/Termite/blob/main/docs/rcapa/README.md) [![Conventional Commits](https://img.shields.io/badge/Conventional%20Commits-1.0.0-yellow)](https://www.conventionalcommits.org) |
<!-- org-sync:end badges -->

Termite is a routing protocol for mobile ad-hoc networks by stigmergy, from [Roth and Wicker, 2003](https://doi.org/10.1109/glocom.2003.1258772) and Roth's [2005 dissertation](https://hdl.handle.net/1813/240): the routing state rides inside the data packets, there are no control ants, and each packet draws its next hop at random from a pheromone table.
This repository implements the dissertation's ch. 4 version as a simulator-free `core/` (C++23) and the ns-3 contrib module `termite`, on [`swarm-core`](https://github.com/swarm-routing/swarm-core).
It is for researchers who compare ad-hoc routing protocols, and for anyone who wants to run or embed the algorithm without a simulator.

## Status

- **Released:** v0.2.0 (2026-12-23), the first release to clear the org's three gates: the [fidelity sheet](docs/fidelity.md), the delivery smoke on every pull request, and the anchor, §4.4's speed scenario at a scaled field, which passed both gates of Amendment 1 of its pre-registration: from the lowest to the highest speed, delivery falls by 19.92 percentage points, and the path length of delivered data rises by 0.764 hops relative to AODV's on the same seeds. Termite's own path length does not rise with speed, as the dissertation's does ([verdict](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7540105464), [docs/fidelity.md](docs/fidelity.md) "Anchor of record"). v0.1.0 came before the gates: no number from it counts as a benchmark result.
- **Works:** the ch. 4 data path, route requests and replies, hello, seed, and the resend of a packet whose next hop failed; on `main` since v0.2.0, node shutdown, crash and restart, and datagrams above the MTU.
- **Known cost:** Termite needs traffic in both directions. Only packets from a destination refresh the trail towards it, so one-way flows lose about half their packets even when no node moves: 53.44 % delivered on `static-mesh` against AODV's 94.64 % (v0.2.0, 20 seeds, swarm-routing/benchmarks#243). With a return flow added to each pair, the same flows deliver 98.72 %. The cause and the split of the losses: [docs/fidelity.md](docs/fidelity.md#delivery-cost-under-one-way-traffic).
- **Not yet:** the wire format and the `core/` API are not frozen; that is v1.0.0.

The plan: [docs/roadmap.md](docs/roadmap.md).

## Quick start

With `git`, `make` and Docker, run three flows across a fresh 4 x 4 grid in ns-3:

```bash
git clone https://github.com/swarm-routing/Termite.git && cd Termite
make swarm-adapter   # clones the ns-3 module swarm-core next to this checkout, at the pinned release
docker run --rm -v "$PWD:/src/termite:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "termite-grid --seed=1" \
    swarm-core=/src/swarm-adapter-ns3 termite=/src/termite/ns3
```

After the build it prints the packets sent and received per flow, and a hash of every routing decision, the same on every run with the same seed:

```text
##FLOW## src=0 dst=15 sent=144 received=142
##FLOW## src=15 dst=0 sent=144 received=144
##FLOW## src=4 dst=7 sent=144 received=78
##TRACE## decisions=3066 fnv=a7524c2f42e7e88f
```

Installing it, `core/` without ns-3 included: [docs/install.md](docs/install.md). Building, testing and the comparison harness: [docs/development.md](docs/development.md). The repository also opens as a dev container (GitHub Codespaces, VS Code) that builds the module and runs its tests ([how](docs/development.md#docker-and-dev-containers)).

## How it works

```mermaid
sequenceDiagram
    participant S as Source
    participant A as Relay A
    participant B as Neighbour B
    participant D as Destination
    S->>A: RREQ, a random walk
    A->>D: RREQ
    D-->>A: RREP
    A-->>S: RREP, lays the trail to D
    S->>A: data + 23-byte header
    A->>D: data, header rewritten for this hop
    A-)B: the same frame, overheard: B learns the way to S
    D->>A: data back to S
    A->>S: refreshes the trail to D
```

Each node keeps a table of pheromone per neighbour and destination. The first copy of a packet it receives or overhears from source *s* through neighbour *r* adds pheromone for "*s* through *r*" (eq. 4.1); later copies add none while the node still remembers the packet, among its last 256. Every second all pheromone decays by a constant factor (eq. 4.2). So traffic lays and refreshes the trail back to its own source, and trails nobody uses fade.

The next hop of a data packet or a route reply is drawn at random, never back to the neighbour it came from (eq. 4.3). A neighbour's weight is (pheromone for the destination + `Threshold`) ^ `Sensitivity`: with the defaults, 0 and 2, twice the pheromone is four times the weight. Several paths carry traffic at once, the stronger ones more of it. Route requests and seeds ignore the pheromone: they walk to any other neighbour with equal chance.

Control packets only fill gaps: a node with an empty table sends hellos, every node sends a seed that walks 4 hops every 30 s, and data for an unknown destination is held while two route requests walk the network. In full: [docs/architecture.md](docs/architecture.md).

## Configuration

Every field of `core::Config` is an ns-3 attribute. The ones a first user changes:

- `Sensitivity` (default `2`): the exponent of the next-hop draw; higher favours the strongest trail more.
- `DecayRate` (default `0.105` per decay period): how fast unused trails fade.
- `DataTtl` (default `32` hops): how far a data packet may travel.
- `SeedPeriod` (default `30` s): how often a node advertises itself; `0` sends no seeds.

Any program that calls `CommandLine::Parse` takes them as arguments. The quick start's grid with a stronger preference for the best trail, from the same directory:

```bash
docker run --rm -v "$PWD:/src/termite:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "termite-grid --seed=1 --ns3::termite::RoutingProtocol::Sensitivity=10" \
    swarm-core=/src/swarm-adapter-ns3 termite=/src/termite/ns3
```

Every parameter, its default, unit, range and source: [docs/configuration.md](docs/configuration.md).

## Documentation

| Page | What it answers |
|---|---|
| [docs/README.md](docs/README.md) | The map of every page. |
| [docs/architecture.md](docs/architecture.md) | The layers and ports, each class with its file. |
| [docs/configuration.md](docs/configuration.md) | Every parameter: default, unit, source. |
| [docs/fidelity.md](docs/fidelity.md) | What matches the paper, and every deviation. |
| [docs/install.md](docs/install.md) | Installing it, per platform and simulator release. |
| [Class documentation](https://swarm-routing.github.io/Termite/api/) | Every public class, port and function. |
| [Project page](https://swarm-routing.github.io/projects/Termite/) | The project on the org's site. |

<!-- org-sync:begin citing -->
## Releases & citing

Versions follow [SemVer](https://semver.org) ([CHANGELOG.md](CHANGELOG.md)). Each release is listed under [Releases](https://github.com/swarm-routing/Termite/releases), built by the org's release workflow and archived on [Zenodo](https://zenodo.org) with its own DOI.

To cite this repository, use the “Cite this repository” button (from [CITATION.cff](CITATION.cff)):

| DOI | resolves to |
|---|---|
| [`10.5281/zenodo.24124722`](https://doi.org/10.5281/zenodo.24124722) | **concept DOI**: always the latest release. This is the badge above, and the right citation when you mean this project. |

Each release also has its own **version DOI**, listed on [its Zenodo record](https://doi.org/10.5281/zenodo.24124722): cite that one when you reproduce a number measured at that release.

Please also cite the work it builds on:

- M. Roth, *Termite: A Swarm Intelligent Routing Algorithm For Mobile Wireless Ad-Hoc Networks*, Cornell University, 2005, <https://hdl.handle.net/1813/240> (no DOI: none registered). Roth's dissertation, as deposited in Cornell eCommons: the primary source this repository implements (ch. 4); docs/fidelity.md maps it to the code. Degree and school from the dissertation's title page; the eCommons record names neither.
- D. H. Joppi, *ns3-swarm-core*, 2026, [doi:10.5281/zenodo.24138628](https://doi.org/10.5281/zenodo.24138628). The shared primitives core/ builds on (pinned by release: swarm-core.lock) and the ns-3 base the adapter derives from (SwarmRoutingBase).

What this implementation reproduces from its sources, and every deliberate deviation, is in [docs/fidelity.md](docs/fidelity.md).

Using it in your work? Contributions are welcome, and citing the DOI helps just as much.
<!-- org-sync:end citing -->

<!-- org-sync:begin develop -->
## Develop

New here? [docs/development.md](docs/development.md) is the developer guide:
the tools to install, how to get the code and its dependencies, how to
build, test, run and lint it, the Docker images, what CI checks and how to
read a red run. How changes are proposed, reviewed and released is the org's
[CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md).
Where this repository sits among the org's layers and hosts:
[the org's architecture](https://github.com/swarm-routing/.github/blob/main/docs/architecture.md).
Whether a regression here gets an RCAPA (root cause analysis with corrective
and preventive actions), and how: [docs/rcapa/README.md](docs/rcapa/README.md).
<!-- org-sync:end develop -->

## Epics

<!-- epics:begin -->
<!-- Generated by swarm-routing/.github tools/epics/epics.py from the issues labelled `epic`; edit the issues, then re-run it. -->

What is planned and in progress here: the issues labelled [`epic`](https://github.com/swarm-routing/Termite/issues?q=label%3Aepic). An epic's open sub-issues carry a `priority:*` and a `model:*` label, so a contributor or an AI agent can pick one up ([how issues work](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md#issues)). The whole org's plan: the [roadmap](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md#epics).

| Epic | Status | Sub-issues closed |
|------|--------|-------------------|
| [#3](https://github.com/swarm-routing/Termite/issues/3) Termite as a standalone hexagonal protocol (Phase 5) | In progress | 4 / 4 |

<details><summary>Closed: 1 epic</summary>

| Epic | Closed |
|------|--------|
| [#141](https://github.com/swarm-routing/Termite/issues/141) developer experience: a newcomer can build, test and contribute from the docs alone | Done 2026-12-28 |

</details>

<!-- epics:end -->

## Licence

See [LICENSING.md](LICENSING.md).
