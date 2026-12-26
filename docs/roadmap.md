# Roadmap

The plan in one page. The live plan is this page plus the `release:` labels
below; issue state is always truer than a checked-in diagram. The release
ladder was adopted by the maintainer on 2026-11-11 ("adopt the release ladder
and replace the phase-targets rule"), after the model of
[AntHocNet's roadmap](https://github.com/swarm-routing/AntHocNet/blob/main/docs/roadmap.md).
Termite was a Phase 5 target of the org ROADMAP; it now has versions instead.

## How this plan is tracked

Each issue a release gates carries a **`release:` label**, so every row of
this plan is a live query rather than a diagram that drifts:

| Release | Board |
|---|---|
| v0.2.0 | [`release:v0.2.0`](https://github.com/swarm-routing/Termite/issues?q=is%3Aopen+label%3A%22release%3Av0.2.0%22) |
| v0.3.0 | [`release:v0.3.0`](https://github.com/swarm-routing/Termite/issues?q=is%3Aopen+label%3A%22release%3Av0.3.0%22) |
| v1.0.0 | [`release:v1.0.0`](https://github.com/swarm-routing/Termite/issues?q=is%3Aopen+label%3A%22release%3Av1.0.0%22) |
| all epics | [`epic`](https://github.com/swarm-routing/Termite/issues?q=is%3Aopen+label%3Aepic) |

Only issues a release actually gates are labelled. Majors are reserved for
breaking changes; v1.0.0 is the stability promise (wire format and `core/`
API frozen, paper-faithful with the deviations documented, the three gates
passed, green on the supported ns-3 release).

## Release ladder

```mermaid
flowchart LR
    V01["<b>v0.1.0</b><br/>first release<br/>(ungated)"]
    V02["<b>v0.2.0</b><br/>gated"]
    V03["<b>v0.3.0</b><br/>reviewed"]
    V10["<b>v1.0.0</b><br/>wire + core/ API<br/>frozen"]

    V01 --> V02 --> V03 --> V10

    style V01 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V02 fill:#e2f0ed,stroke:#0f7f70,stroke-width:2px
    style V03 fill:#fff8e6,stroke:#c48f00,stroke-dasharray:4 3
    style V10 fill:#f6dede,stroke:#c0392b,stroke-width:2px
```

Green is shipped, amber is planned. v0.1.0 shipped on 2026-11-11
([release v0.1.0](https://github.com/swarm-routing/Termite/releases/tag/v0.1.0)),
v0.2.0 on 2026-12-23
([release v0.2.0](https://github.com/swarm-routing/Termite/releases/tag/v0.2.0)).

## What blocks what

Solid arrows are hard dependencies; dashed are "informs". Cross-repository
dependencies are named `swarm-routing/<repo>#N`.

```mermaid
flowchart TB
    I200["#200 route requests<br/>and replies"]
    I201["#201 hello and seed"]
    I202["#202 resend on<br/>next-hop failure"]
    I100["#100 Config as ns-3<br/>attributes (F)"]
    I59["#59 anchor-miss cells<br/>(pre-registration #5)"]
    I6["#6 core/ + ns-3 module<br/>through the three gates"]
    I4["#4 fidelity sheet<br/>last criterion"]
    I22["#22 review against<br/>GLOBECOM 2003, SIDM 2006, ABC"]
    I42["#42 perf follow-ups"]
    I43["#43 hot-path pheromone reads"]
    I80["#80 v1.0.0: wire format<br/>and core/ API frozen"]

    SC47["ns3-swarm-core#47"]
    SC10["ns3-swarm-core v1.0.0"]

    I200 --> I59
    I201 --> I59
    I202 --> I59
    I100 --> I59
    I200 --> I6
    I202 --> I6
    I59 --> I6
    I6 --> I42
    SC47 -.-> I43
    I22 -.-> I4
    I6 --> I80
    I4 --> I80
    I22 --> I80
    I42 --> I80
    I43 --> I80
    SC10 --> I80

    style I6 fill:#e8e6f8,stroke:#5b4fc4,stroke-width:2px
```

**The sequencing rule worth memorising:** the anchor miss is explained before
the anchor is claimed. AntHocNet's arm passed the delivery smoke but missed its
anchor in v2.5.0 (trend right, confidence intervals span zero, danieljoppi/AntHocNet#587);
the pre-registration on [#5](https://github.com/swarm-routing/Termite/issues/5) (closed 2026-11-11) chose the cells, and [#59](https://github.com/swarm-routing/Termite/issues/59) runs them and applies the decision rule. Its outcome (2026-12-09): run S passes under #5's Amendment 1, the miss was power (H3), and S is the Termite anchor ([#5's verdict](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7540105464), #295).

No longer in the picture, all closed: the router observer [#41](https://github.com/swarm-routing/Termite/issues/41) (2026-11-11, [`observer.md`](observer.md)); [#95](https://github.com/swarm-routing/Termite/issues/95), the data header moved after the UDP header so routing-bench counts data as data (2026-11-13); and the benchmark pipeline [#31](https://github.com/swarm-routing/Termite/issues/31) (2026-11-16, smoke `smoke-63ce049-334b76c`, a pipeline proof until the protocol delivers).

**The control plane was the critical path, and it is in.** With the ch. 4 data path alone a node never learned a destination it had not heard from, so a fresh network delivered nothing (PDR 0). Route requests and replies ([#200](https://github.com/swarm-routing/Termite/issues/200)) brought the first example that delivers, `ns3/examples/termite-grid.cc`, and with it the determinism gate of #6; hello and seed ([#201](https://github.com/swarm-routing/Termite/issues/201)) fill an empty table; the resend on next-hop failure ([#202](https://github.com/swarm-routing/Termite/issues/202)) is ch. 4's answer to mobility. The anchor cells of #59 ran on mobile scenarios, so all three landed before them (found by reading the code against the tickets, [#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7089702569) / #192, 2026-11-23).

## What each release must show to ship

| Release | Exit criteria |
|---|---|
| **v0.1.0** | **Shipped 2026-11-11, ungated.** `core/` on swarm-core's primitives (the ch. 4 data path) and `docs/` (the fidelity sheet, [#4](https://github.com/swarm-routing/Termite/issues/4)) as they stood at the release commit. The `termite` contrib module was not in the release ([#37](https://github.com/swarm-routing/Termite/issues/37) closed later the same day), and the anchor was pending. |
| **v0.2.0** | **Gated.** The module is green on `debug` and `sanitized` with the determinism gate; the router observer is adopted; the protocol has its own benchmark pipeline; the protocol delivers (route discovery, hello and seed, resend on next-hop failure); the `termite-core` vcpkg port renders and builds from the release dry run's asset (**met 2026-12-23**, [#223](https://github.com/swarm-routing/Termite/issues/223#issuecomment-7978977589)), and landing it in swarm-routing/vcpkg-registry is the release's aftercare (every C++ release has a vcpkg port, maintainer decision 2026-11-24, swarm-routing/.github#881); the anchor has a verdict (PASS, or a written infeasibility verdict): **met 2026-12-09**, run S passes under #5's Amendment 1 and is the Termite anchor ([#5's verdict](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7540105464), recorded in [#295](https://github.com/swarm-routing/Termite/pull/295); [`fidelity.md`](fidelity.md) "Anchor of record"); the fidelity open items that the anchor depends on are settled. Done: the router observer ([#41](https://github.com/swarm-routing/Termite/issues/41), closed 2026-11-11); the data header after the UDP header ([#95](https://github.com/swarm-routing/Termite/issues/95), closed 2026-11-13); the benchmark pipeline ([#31](https://github.com/swarm-routing/Termite/issues/31), closed 2026-11-16); route requests and replies, with the example that delivers and `determinism:` in `ns3.yml` ([#200](https://github.com/swarm-routing/Termite/issues/200), closed 2026-11-28); hello and seed packets ([#201](https://github.com/swarm-routing/Termite/issues/201), closed 2026-11-28); the resend of an undelivered data packet on another neighbour, §4.3.4 ([#202](https://github.com/swarm-routing/Termite/issues/202), closed 2026-11-29); `core::Config` as ns-3 attributes ([#100](https://github.com/swarm-routing/Termite/issues/100), closed 2026-12-02); the pre-registered anchor-miss cells from [#5](https://github.com/swarm-routing/Termite/issues/5) and its decision rule ([#59](https://github.com/swarm-routing/Termite/issues/59), closed 2026-12-23): stage 1 (S WRONG-WAY, P PASS), then S under Amendment 1, PASS: H3, S is the anchor; H1 on #6's run is not supported (run H1, [#317](https://github.com/swarm-routing/Termite/pull/317), accepted 2026-12-21). Open, in order:<br/>• [#6](https://github.com/swarm-routing/Termite/issues/6): the protocol issue's remaining acceptance criteria (gates recorded in `benchmarks`; AntHocNet's arm removed with the byte-identical check; "green with the determinism gate" was accepted on 2026-12-21). Its two placeholders were decided on 2026-11-24: F = 2 and γc = 1, the 2003 paper's nominal values, with one F = 10 cell added to #59.<br/>• [#223](https://github.com/swarm-routing/Termite/issues/223): the `termite-core` vcpkg port. Before the cut: done 2026-12-23, rendered from the registry's templates (a new port: v0.1.0 has none) and built from the release dry run's asset, by hand, since the dry run skips the vcpkg job. After the publish, as aftercare: the org bot's port PR lands in swarm-routing/vcpkg-registry, and #223 closes then. `core/` already installs as the CMake package (#135). |
| **v0.3.0** | **Reviewed.** The paper-review issues, the performance follow-ups and default-off A/Bs. Done: the fidelity sheet's last criterion ([#4](https://github.com/swarm-routing/Termite/issues/4), closed 2026-12-23).<br/>• [#22](https://github.com/swarm-routing/Termite/issues/22): review the sheet against GLOBECOM 2003, SIDM 2006 and ABC once they are in hand.<br/>• [#42](https://github.com/swarm-routing/Termite/issues/42): zero-copy overhear, cached ipv4, one-pass decay.<br/>• [#43](https://github.com/swarm-routing/Termite/issues/43): hot-path pheromone reads off `entries()` (swarm-routing/ns3-swarm-core#47). |
| **v1.0.0** | **Stable.** Wire format and `core/` API frozen; a released run recorded in the `benchmarks` global suite.<br/>• [#80](https://github.com/swarm-routing/Termite/issues/80): freeze the wire format and the `core/` API, with the gates passed (after v0.2.0, v0.3.0 and ns3-swarm-core v1.0.0). |

Not gating, so not labelled: the epic [#3](https://github.com/swarm-routing/Termite/issues/3) and the handoff [#7](https://github.com/swarm-routing/Termite/issues/7). Not in v0.2.0, since the anchor does not depend on them: the lifecycle hooks ([#92](https://github.com/swarm-routing/Termite/issues/92)), the fragment loss ([#98](https://github.com/swarm-routing/Termite/issues/98)) and the trend tests ([#121](https://github.com/swarm-routing/Termite/issues/121)); the ttl-1 control-socket check ([#156](https://github.com/swarm-routing/Termite/issues/156)) is one of #200's criteria. One of them joins the release only if the work above comes to depend on it.

## Infrastructure track

CI, org-template and settings work rides along with whichever release is next
and never gates one, so it carries no `release:` label and is never an exit
criterion. No item is scheduled yet.

## Deliberate non-goals

- **A v1.0.0 before the gates.** v1.0.0 promises a frozen wire format and
  `core/` API; it waits for v0.2.0 (anchor verdict) and v0.3.0 (paper review).
- **Mechanisms beyond the papers by default.** Any addition ships as a
  default-off mechanism with its own A/B on identical seeds, as in AntHocNet.
- **Nothing is deferred past 1.0 yet.** Work found later is filed and labelled
  into a release only when that release depends on it.

## See also

- The org [ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md): the cross-repository release train.
- [CONTRIBUTING](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md): labels and issue shape.
- [AntHocNet's roadmap](https://github.com/swarm-routing/AntHocNet/blob/main/docs/roadmap.md): the model for this page.
- [`fidelity.md`](fidelity.md) and [`observer.md`](observer.md).

## Shipped releases

Every published release with its Zenodo version DOI, read from Zenodo by swarm-routing/.github `tools/zenodo/zenodo.py shipped` (org-bot's `release-aftercare` task); never edit the block by hand.

<!-- releases:shipped:begin (zenodo.py shipped --write; never edit by hand) -->
- **v0.2.0** shipped 2026-12-23 ([release](https://github.com/swarm-routing/Termite/releases/tag/v0.2.0), Zenodo version DOI [10.5281/zenodo.25576958](https://doi.org/10.5281/zenodo.25576958))
- **v0.1.0** shipped 2026-11-11 ([release](https://github.com/swarm-routing/Termite/releases/tag/v0.1.0), Zenodo version DOI [10.5281/zenodo.24124723](https://doi.org/10.5281/zenodo.24124723))
<!-- releases:shipped:end -->
