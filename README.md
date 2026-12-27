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

Termite (Roth & Wicker, 2003/2005) as a standalone swarm routing protocol for MANETs: routing state rides inside data packets (stigmergy), with no control ants and randomised multipath forwarding. A simulator-agnostic `core/` plus the ns-3 contrib module `termite` on [`swarm-core`](https://github.com/swarm-routing/ns3-swarm-core).

**Status:** the org's Phase 5 ([.github#51](https://github.com/swarm-routing/.github/issues/51)); `core/` runs in ns-3 as the module `termite` (header codec, adapter, helper, `test.py -s termite`, and the `termite` arm of ns3-tools' `routing-compare`); it carries the data path, route requests and replies, hello, seed and next-hop failure (#6). The anchor is run S, §4.4's speed trend scaled to the harness field: it passed under #5's Amendment 1 on 2026-12-09 ([verdict](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7540105464), #295, [docs/fidelity.md](docs/fidelity.md) "Anchor of record"). See [AGENTS.md](AGENTS.md) for the plan. To install it, see [docs/install.md](docs/install.md).

**Release status:** from v0.2.0 on, releases clear the three gates of org golden rule 6 (fidelity sheet, per-PR delivery smoke, anchor), the anchor under #5's Amendment 1, and ship `core/`, the ns-3 module `termite` and `docs/`. v0.1.0 came before the gates (maintainer decision 2026-11-10), and no number from it counts as a benchmark result. Releases are cut by [`release.yml`](https://github.com/swarm-routing/Termite/blob/main/.github/workflows/release.yml) and listed under [Releases](https://github.com/swarm-routing/Termite/releases).

**Known cost:** Termite needs traffic in both directions. Only packets from a destination refresh the trail towards it, so one-way flows lose about half their packets even when no node moves: 53.44 % delivered on `static-mesh` against AODV's 94.64 % (v0.2.0, 20 seeds, swarm-routing/benchmarks#243). With a return flow added to each pair, the same flows deliver 98.72 %. The cause and the split of the losses are in [docs/fidelity.md](docs/fidelity.md#delivery-cost-under-one-way-traffic).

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
| [#141](https://github.com/swarm-routing/Termite/issues/141) developer experience: a newcomer can build, test and contribute from the docs alone | In progress | 1 / 2 |

<!-- epics:end -->

## Licence

See [LICENSING.md](LICENSING.md).
