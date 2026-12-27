# Documentation map

Where to find things in `docs/`. One directory up: [`README.md`](../README.md)
(what this is and a quick start), [`CONTEXT.md`](../CONTEXT.md) (orientation
and the glossary), [`AGENTS.md`](../AGENTS.md) (build, verify, the rules).

## Understand

| Page | What it answers |
|---|---|
| [architecture.md](architecture.md) | The layers and ports, which class in which file does what, and a packet's way through them. |
| [configuration.md](configuration.md) | Every parameter: its default, unit, range and source. |
| [fidelity.md](fidelity.md) | Every mechanism and parameter against its dissertation section, every deviation, and the anchor. |
| [observer.md](observer.md) | What the core reports to swarm-core's router observer, and how data headers are counted. |
| [roadmap.md](roadmap.md) | The release ladder, what blocks what, and each release's exit criteria. |
| [references.bib](references.bib) | The works this repository relies on; the fidelity sheet's Sources table is generated from it. |
| [adr/](adr/README.md) | The decisions, one file each. |

## Build and extend

| Page | What it answers |
|---|---|
| [install.md](install.md) | Installing it, per platform and simulator release. |
| [development.md](development.md) | Building, testing, running and linting it; the CI map. |
| [Class documentation](https://swarm-routing.github.io/Termite/api/) | Every public class, port and function. |
| [rcapa/](rcapa/README.md) | Regressions: root cause, corrective and preventive actions. |

## Measure and reproduce

| Page | What it answers |
|---|---|
| [fidelity.md, "Anchor of record"](fidelity.md#anchor-of-record-run-s) | The run Termite's anchor rests on: its cells, seeds, and the gates of Amendment 1 it passed (delivery falls with speed; path length rises relative to AODV's). |
| [development.md, "Run"](development.md#run) | The example, the comparison harness, and where campaigns run. |
