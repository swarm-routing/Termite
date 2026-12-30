# AGENTS.md — guide for AI coding agents

Operational guide for LLM agents working in `swarm-routing/termite`. Read this
before changing anything. Org-wide conventions:
[`swarm-routing/.github` CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md). Shape and rules mirror
[AntHocNet's AGENTS.md](https://github.com/swarm-routing/AntHocNet/blob/main/AGENTS.md), the source repository.

## What this repo is

**Status: `core/` and `ns3/` in progress (Phase 5, #6).** The core's first slice, the data path of ch. 4 (eq. 4.1 deposit on every packet, promiscuous reception, the forwarded-ID duplicate list, eq. 4.3 forwarding, the dead-end drop (the bounce a default-off option), periodic decay, the versioned header), builds and tests on its own and inside ns-3 as the contrib module `termite`, whose adapter carries it out on swarm-core's `SwarmRoutingBase` with the header on every data packet. It started once the fidelity sheet (#4) and the anchor-miss pre-registration ([#5](https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757193490), accepted 2026-11-10) were in: golden rule 12 is met. Route requests and replies are in `core/` and the adapter (#200: RREQ walks, the answer rule, the RREP, held data released or dropped at the rreq timeout, through the `IRouterOutput` port; in ns-3 the held data waits in the base's deferred queue and every RREQ and RREP goes one hop on swarm-core's control sockets, #156). Hello and seed are in both too (#201: hellos while a table is empty, a unicast reply per hello, one seed walk of TTL 4 per seed period), so a fresh network delivers: `ns3/examples/termite-grid.cc` (a 4 x 4 grid, no trail laid) is the `determinism:` program of `ns3.yml`. A data packet the MAC could not deliver is resent on another neighbour (#202, [R05] §4.3.4: `Router::onUndelivered` through swarm-core's `OnDataUndelivered`, resent with `ForwardData`). A node that shuts down or crashes forgets what it learned and sends nothing, and a restart begins as a fresh node does (#92: `Router::reset`, called by the `SwarmRoutingBase` lifecycle hooks). The anchor is run S (#5's Amendment 1, PASS on 2026-12-09; [verdict](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7540105464), #295, `docs/fidelity.md` "Anchor of record"). H1 is not supported on run H1, `anchor-h1-5662a8a` (#317, dfea2df: clause 1 fails; [recorded on #6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7898043865), verdict accepted by the maintainer 2026-12-21); run S stays the anchor of record. Update this file in the PR that adds each part.

Termite (Roth & Wicker; GLOBECOM 2003, SIDM 2005, Roth's 2005 Cornell dissertation) as a standalone hexagonal protocol: routing by stigmergy, where routing state rides inside **data** packets, there are no control ants, and forwarding is randomised multipath over a pheromone table. A simulator-agnostic `core/` and an ns-3 `ns3/` adapter (contrib module `termite`) linking against `swarm-core`. It replaces AntHocNet's `termite` comparator arm, whose v2.5.0 anchor **missed** (swarm-routing/AntHocNet#587).

```
core/       simulator-agnostic algorithm + unit tests (no ns-3 headers; MIT OR GPL-2.0-only, core/LICENSE),
            on swarm-core's dual-licensed core/ primitives (its vcpkg port, at the release swarm-core.lock names; swarm-routing/.github#489)
  termite-config.h    the ch. 4 constants, each citing its docs/fidelity.md row
  termite-packet.*    the packet header (six fields of §4.2.6 + type) and its versioned wire format
  termite-router.*    per-node pheromone table and data decisions (ports in, RouteDecisions out); reports through swarm-core's IRouterObserver (docs/observer.md)
  test/               the core tests (plain CMake + ctest; the ns-3 suite runs the same list); test/consumer-package/: a find_package(termite-core) consumer
                      test/test-contract.cc: swarm-core's protocol contract suite (testbench/swarm-contract-tests.h), its own ctest case, core only (#185)
                      test/test-trends.cc: trends of the algorithm on swarm-core's discrete-event testbench (testbench/swarm-testbench.h), its own ctest case, core only (#121)
  termite-coreConfig.cmake.in   the CMake package termite-core (TERMITE_CORE_INSTALL, on swarm-core's package; #135)
ns3/        contrib module `termite` (GPL-2.0-only), compiling core/ on swarm-core
  model/termite-header.*            the core's header as an ns3::Header, right after the UDP header of every data packet (in front of any other transport header; #95)
  model/termite-routing-protocol.*  the adapter: SwarmRoutingBase carrying out the core's decisions, promiscuous reception;
                                    every core::Config field an attribute, its default read from core::Config{} (#100; docs/configuration.md)
  helper/termite-helper.*           TermiteHelper (swarm-core's SwarmRoutingHelper)
  helper/termite-bench-arms.cc      the `termite` arm of ns3-tools' routing-compare (built only beside routing-bench)
  examples/termite-grid.cc          a fresh 4 x 4 grid that delivers (hello, seed, route discovery); the `determinism:` program
  test/termite-test-suite.cc        `test.py -s termite`: the core tests, header roundtrip and fuzz, the adapter on static topologies, determinism
  test/termite-bench-test.*         the harness arm's report in the same suite (built only beside routing-bench; #347)
docs/       fidelity sheet (dissertation section -> implementation), parameters with sources, the anchor-miss analysis; observer.md (what the core reports, how data headers are counted)
.devcontainer/  devcontainer.json (ns3-dev:latest-debug, pinned by digest) and post-create.sh: clones ns3.yml's dependencies beside the checkout, builds termite, runs its suite (#146)
.github/workflows/core.yml   core/ alone: strict warnings, tests, the same in Release with -fPIC (as the vcpkg port is built), ASan + UBSan, clang-tidy (org .clang-tidy, findings as errors), clang-format (check `core`)
.github/workflows/ns3.yml    ns3/ in ns3-dev on the swarm-core release in swarm-core.lock, with routing-bench at a release; canary on main
.github/workflows/benchmark-cell.yml   one benchmark cell at a pinned source_sha (reusable-benchmark-cell.yml, build mode); dispatched by ns3-campaign
.github/workflows/campaign-tag.yml     creates a frozen campaign's campaign/<generation> tag on a commit of main (dispatch only)
tools/bench/campaigns/   campaign plans: smoke.yaml (the change-test smoke against the base)
```

## Build & verify

`core/` builds and tests alone, with no ns-3 tree (CI: `.github/workflows/core.yml`):

```bash
make core-test VCPKG_ROOT=/path/to/vcpkg   # cmake -S core -B build/core -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake, build, ctest
cmake -S core -B build/asan -DTERMITE_CORE_SANITIZE=ON -DSWARM_CORE_DIR=/path/to/ns3-swarm-core/core   # a local swarm-core
```

swarm-core comes from its vcpkg port (swarm-routing/.github#489), in manifest
mode: `vcpkg.json` pins its version and port-version (`overrides`: the version
`swarm-core.lock` names), `vcpkg-configuration.json` the
swarm-routing/vcpkg-registry baseline commit (the port's version and the
SHA512 of its release asset), and `core/CMakeLists.txt` finds it with
`find_package(swarm-core CONFIG REQUIRED)`; CI sets vcpkg up with
swarm-routing/.github's `setup-vcpkg` action (a pinned vcpkg; its binary
cache stays off for the protocol cores, swarm-routing/.github#489).
`SWARM_CORE_DIR` names a checkout's `core/` instead (development against an
unreleased swarm-core). `swarm-core.lock` stays the record of the release the
ns-3 build uses (tag, commit, version, and the SHA256 of
`swarm-core-<ver>.tar.gz` from the release's `SHA256SUMS`;
swarm-routing/ns3-swarm-core#134). The `Makefile`'s `SWARM_CORE_REF` and the ns-3
build's `swarm-core=` dependency name the lock's tag; `core-deps` in
`.github/workflows/licence.yml` and `.github/workflows/ns3.yml` (the licence
boundary is pinned by commit, golden rule 2) and the `swarm-core=` line of
`.github/workflows/benchmark-cell.yml` (a cell's build mode takes a commit)
name the commit the tag names. Never bump by hand: the
`swarm-core / pin` check (`swarm-core-pin.yml`, swarm-routing/.github
`check-swarm-core-pin.py` in vcpkg mode) verifies the lock against the
release, that the vcpkg override and registry baseline name the same version,
and fails when a newer swarm-core release is out; org-bot's `swarm-core-pin`
task then opens the bump PR with the lock written from that release, the
override and the baseline moved with it. The ns-3 CI builds on released swarm-core and ns3-tools tags; its
`canary-dependencies` leg builds on their `main` on push, schedule and
dispatch, never on a PR, and never fails the run (swarm-routing/.github#411).
`[review] moving_refs = "fail"` in `.github/org-sync.toml` makes the
`protocol-review` check fail on a new dependency on a moving ref.

CI for `ns3/` is [`reusable-ns3-ci.yml`](https://github.com/swarm-routing/.github/blob/main/.github/workflows/reusable-ns3-ci.yml) (`.github/workflows/ns3.yml`): the module builds inside `ghcr.io/swarm-routing/ns3-dev:latest-{debug,sanitized}` with strict warnings, coverage and SonarQube Cloud, and runs `test.py -s termite`. Locally:

```bash
make help    # the org's standard target names: build, test, lint, format, check, clean, shell, ci
make check   # everything CI gates on
docker run --rm -v "$PWD:/src/termite:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --strict-warnings --quality-modules termite --test \
    swarm-core=/src/swarm-adapter-ns3 termite=/src/termite/ns3
```

(`make test` does the same on swarm-routing/swarm-adapter-ns3, which ships the
ns-3 module `swarm-core`, at `SWARM_ADAPTER_REF`, the tag of the
`swarm-core=` line in ns3.yml's `dependencies:` (read from it); it clones that
tag into `SWARM_ADAPTER_NS3`, default `../swarm-adapter-ns3`, when no checkout
is there, and builds on an existing checkout as it is, warning when it is not
at the tag). To build the harness arm and run it in the same
container, also mount `swarm-routing/ns3-tools` at `/src/ns3-tools`, add
`routing-bench=/src/ns3-tools/ns3/routing-bench` before `termite=`, and pass
`--run "routing-compare --scenario=paper --nNodes=20 --time=30 --runs=1
--protocols=termite"` to `ns3-build-contrib`. CI passes `dependencies:
swarm-core=swarm-routing/swarm-adapter-ns3@<a swarm-adapter-ns3 release>` and
`routing-bench=swarm-routing/ns3-tools@<an ns3-tools release>:ns3/routing-bench` (releases; the same at `@main` in `canary-dependencies`, a non-blocking leg outside PRs) and runs that
`routing-compare` line as the smoke; it checks that the arm registers and
runs clean. The determinism gate (`determinism:` in ns3.yml) runs
`termite-grid --seed={seed}` (`ns3/examples/`): seed 1 twice byte-identical,
seed 2 different.

Benchmarks (#31, swarm-routing/.github#156): change tests and the anchor
run here, released versions in swarm-routing/benchmarks (its ADR-0002).
`.github/workflows/benchmark-cell.yml` is a thin caller of
swarm-routing/.github's `reusable-benchmark-cell.yml` in build mode: each cell
checks out its `source_sha`, builds `termite` with swarm-core at
the commit `swarm-core.lock` names and routing-bench at a pinned ns3-tools commit on the ns3-dev
image given by digest, and runs `routing-compare`. Campaign plans live in
`tools/bench/campaigns/` and run through `ns3-campaign` (swarm-routing/ns3-tools
`python/ns3_tool/change_plan.py`; its docstring is the plan format).
`smoke.yaml` is the change-test smoke: Termite at a PR's head against its base,
two families (`grid-rwp`, `static-mesh`), 20 paired seeds. For a PR that
changes `core/` or `ns3/`, copy it with a new `generation` and the PR's base
and head commits in `pins`, then:

```bash
pip install pyyaml                                    # a YAML plan needs PyYAML
C="python3 ../ns3-tools/python/ns3_tool/campaign.py"   # or ns3-campaign (pip install ../ns3-tools/python)
$C plan P.yaml                                        # every job; dispatches nothing
$C dispatch P.yaml --cap 4                            # resumable: re-run until every label is logged
$C status P.yaml --brief                              # poll lightly (15 min)
G=$(python3 -c 'import sys,yaml; print(yaml.safe_load(open(sys.argv[1]))["generation"])' P.yaml)
$C collect P.yaml --out ".campaign/$G/cells"          # rejects a cell whose ##PROV## is not its pin or the campaign's one dependency set
$C verdicts P.yaml --dir ".campaign/$G/cells"         # head minus base, paired 95 % CI per cell
```

and put the `verdicts` lines in the PR (no hand numbers, ns3-tools rule 13).
The dependency commits come from `benchmark-cell.yml` at the dispatch ref
(`main`), not from the plan, and `collect` (ns3-tools v0.2.0 or later,
swarm-routing/ns3-tools#148) also rejects a cell whose `##PROV## modules=`
dependency commits are not the one set the campaign's cells recorded first: do
not merge a change to that file's `dependencies` while a campaign is in
flight, or its later cells are rejected.
State lives in `.campaign/<generation>/` (git-ignored); a cell's artifact is
kept 7 days. A frozen campaign (`freeze: true`) pins its source at the tag
`campaign/<generation>`. Agent sessions cannot push tags, so the tag comes
from `.github/workflows/campaign-tag.yml`, dispatched with `generation` and
`ref` (a commit on `main`). It refuses an existing tag at another commit
(#270).

`core/` builds at C++23, the C++ standard of the ns-3 release the org
supports (ns-3's `CMAKE_CXX_STANDARD_MINIMUM`, C++23 from ns-3.46), the same
standard the ns-3 module compiles at inside ns-3 and the one swarm-core's
`core/` targets (swarm-routing/ns3-swarm-core#141, its `docs/api-policy.md`
"C++ standard"). `swarm::core` passes C++23 on as a compile feature from
swarm-routing/ns3-swarm-core#142 on; a swarm-core commit or release before it
(v0.3.0 included) builds swarm-core's own sources at C++20 and passes on
`cxx_std_20`, so `core/CMakeLists.txt` sets the standard here itself either
way.
When ns-3 raises its minimum, `core/CMakeLists.txt`'s `CMAKE_CXX_STANDARD`
follows.

<!-- org-sync:begin dependencies -->
## How this repository gets swarm-core and ns3-tools

- **swarm-core's `core/`**: through vcpkg in manifest mode (swarm-routing/.github#489),
  so CI builds against the published port. `vcpkg.json` depends on `swarm-core`
  and pins its version and port-version with an `overrides` entry;
  `vcpkg-configuration.json` takes the port from
  [swarm-routing/vcpkg-registry](https://github.com/swarm-routing/vcpkg-registry)
  at a `baseline` commit (the port's version and the SHA512 of its release
  asset) and vcpkg's helper ports from the builtin registry.
  `core/CMakeLists.txt` calls `find_package(swarm-core CONFIG REQUIRED)`
  (imported target `swarm::core`); configure it with the vcpkg toolchain,
  `-DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"`.
  The core CI job sets vcpkg up with swarm-routing/.github's `setup-vcpkg`
  action (the tool at a pinned commit, the binary cache on the org's GitHub
  Packages NuGet feed; the job needs `packages: write`).
- **The ns-3 build and the lock**: vcpkg has no ns-3 port, so the ns-3 build
  keeps the release tag. `swarm-core.lock` names that release (repository,
  tag, the commit the tag names, version, and the SHA256 of
  `swarm-core-<ver>.tar.gz` from the release's `SHA256SUMS`); the `Makefile`
  and the ns-3 dependency name its tag; `core-deps` (the licence boundary is
  pinned by commit, org rule 2) and a benchmark cell's dependency (its build
  mode takes a commit) name the commit the tag names.
- **One version**: the `swarm-core / pin` check (swarm-routing/.github
  `tools/checks/check-swarm-core-pin.py`, vcpkg mode) verifies the lock against
  the release, that the override pins the lock's version, and that the
  registry baseline is a commit on the registry's `main` holding exactly that
  version and port-version; it reports a newer swarm-core release
  (swarm-routing/.github#586: a warning on a PR or a merge group, red on
  `main` only while org-bot's bump PR is open).
- **Bumping**: never by hand. org-bot's `swarm-core-pin` task opens one PR
  (`org-bot/swarm-core-pin`) that writes the lock from the new release, moves
  the tag and its commit on every line above, the override, and the registry
  baseline to the registry's `main`, once that `main` holds the release (its
  port PR merged; until then it waits). Between releases nothing moves.
- **The ns-3 canary**: `dependencies` of `reusable-ns3-ci.yml` names release
  tags; `canary-dependencies` names `@main`, one non-blocking leg on push,
  schedule and dispatch, never on a PR (swarm-routing/.github#411). A red
  canary on `main` means the next release of a dependency needs work here.
- **Working against an unreleased swarm-core**: `-DSWARM_CORE_DIR=<checkout>/core`
  builds `core/` on a local checkout instead of the port (development only).
<!-- org-sync:end dependencies -->

## Golden rules (invariants — do not break)

Org-wide (1–9), then this repo's own.

<!-- org-sync:begin org-rules -->
1. **Licensing per directory, as AntHocNet** ([`LICENSING.md`](LICENSING.md);
   AntHocNet [LICENSING.md](https://github.com/swarm-routing/AntHocNet/blob/main/LICENSING.md),
   [ADR-0028](https://github.com/swarm-routing/AntHocNet/blob/main/docs/adr/0028-core-is-dual-licensed.md)). A
   simulator-free `core/` and the standalone tooling are `MIT OR GPL-2.0-only`;
   ns-3 modules, the site, docs and data are `GPL-2.0-only`. Every original
   `.h`/`.hpp`/`.cc`/`.cpp`/`.go`/`.py`/`.sh` starts with
   `// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)` +
   `// SPDX-License-Identifier: <MIT OR GPL-2.0-only | GPL-2.0-only>` (`#`
   comments where needed), matching its directory in `LICENSING.md`; an
   outside contributor may add their own `Copyright (c) <year> <Name>` line
   beneath the org line, never replace it, and signs off every commit (DCO,
   CONTRIBUTING "Outside contributions"). CI (`reusable-licence-check.yml`)
   checks the SPDX line, and the org line's place when a header names more
   than one holder; a header with a single, other holder (a replaced org line,
   or third-party code) passes it, so review catches that. A new directory
   gets its row in `LICENSING.md` in the same PR.
2. **The licence boundary only goes one way.** GPL code may use the dual
   parts; dual code never pulls GPL-only code in: a `core/` file includes only
   the C++ standard library, other `core/` files and the dual-licensed `core/`
   of a dependency pinned by commit and declared as the `core-deps` input of
   every workflow that runs the licence check (one calling
   `reusable-licence-check.yml`, or one calling `reusable-ns3-ci.yml`, which
   forwards it; workflow file names differ per repo), each with the same pin,
   with `core-roots` naming the repo's own `core/`
   (without it the check skips core includes; a protocol's `core/` on
   swarm-core's; CI checks it, `check-headers --core-dep`), and a dual script imports no GPL-only code. Code coming from AntHocNet keeps its
   licence: its `core/`/`tools/` (dual) may land in dual or GPL paths here; its
   `ns3/` modules and `web/` (GPL-2.0-only) only in GPL paths. Third-party code
   (AntHocNet's vendored `aomdv`/`gpsr`, IITP RAS) lands only in GPL paths with
   its provenance recorded. Write clean implementations against public ns-3
   interfaces rather than copying ns-3's `src/aodv`/`src/olsr`.
3. **Wire formats are POD + versioned.** Control headers are
   simulator-independent POD structs with bounds-checked little-endian
   readers/writers, a leading version byte, and deterministic roundtrip + fuzz
   tests. Changing a field or its units bumps the version byte.
4. **No contrib module named `core`** (collides with ns-3's `src/core`). The
   shared module is `swarm-core` (`#include "ns3/swarm-core-module.h"`), and
   every protocol builds on it, AntHocNet included: `core/` on its `core/`, the
   ns-3 adapter on `SwarmRoutingBase` (swarm-routing/swarm-adapter-ns3#14).
5. **Determinism.** A fixed `--seed=<N>` gives byte-identical output. All
   randomness through the simulator's seeded streams or an injected RNG port;
   never libc `rand()`, wall-clock time, or unordered-container iteration order
   in anything that reaches an output.
6. **Comparisons are paired.** Per-seed deltas across >= 20 seeds, emitting the
   canonical `##CONFIG##`, `##RUN##`, `##BENCH##`, `##DIAG##` lines. A
   comparator arm (a protocol we did not design) counts only after its three
   gates: a fidelity sheet from its paper, the per-PR delivery smoke, and an
   anchor reproducing the paper's own trend. Non-paper mechanisms ship
   default-off (CONTRIBUTING invariant 9).
7. **Keep bounded structures bounded** (visited paths, dedup histories, queues
   carry a configured cap).
8. **CI hygiene.** Actions pinned by full commit SHA with a `# vX.Y.Z` comment;
   buildx caches scoped per profile; transient artifacts `retention-days` <= 7.
   Every job that runs steps has a `timeout-minutes` cap (a job that only
   calls a reusable workflow cannot take one: the called workflow's jobs carry it), and every apt, npm or installer step
   its own, sized from recent green runs; `apt-get update` runs with
   `--error-on=any` inside a shell retry. Ubuntu mirror outages are the usual
   cause of a red run.
9. **Nothing shipped depends on `.claude/`.** Skills hold procedures; scripts
   that anything shipped needs live in `tools/` (AntHocNet ADR-0014).
<!-- org-sync:end org-rules -->
10. **`core/` never includes a simulator header**; the adapter only converts headers, executes `RouteDecision`s and owns timers/queues (AntHocNet golden rules 1–2).
11. **Paper fidelity is written down.** Every parameter default cites its dissertation or paper section or is marked a repo choice / unknown; deviations live in `docs/fidelity.md`.
12. **Explain the anchor miss before code.** AntHocNet's arm passed the delivery smoke but missed its anchor (v2.5.0: trend right, CIs span zero). Whether that was the arm, the scenario or power is pre-registered in an issue, with its evidence, before `core/` is written.
13. **Mind the licence split when promoting AntHocNet's `termite` arm** (GPL-2.0-only): its ns-3 code may land in `ns3/` as-is with provenance; the algorithm in `core/` (dual) is written fresh or carries a recorded dual-licence grant (AntHocNet ADR-0028's provenance gate). Paper copies stay in a private paper store the maintainer keeps, never in this public repository.

## Conventions

<!-- org-sync:begin conventions -->
- Issues follow the org taxonomy ([CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md#issues), from
  [AntHocNet ADR-0013](https://github.com/swarm-routing/AntHocNet/blob/main/docs/adr/0013-track-bugs-and-findings-as-issues.md)): one type label
  (`bug`/`enhancement`/`chore`/`documentation`/`verification`, plus `epic` for
  umbrellas), area label(s) (`protocol`/`adapter`/`ns3`/`benchmark`/
  `observability`/`packaging`/`ci`/`learn-site`/`literature`), one `model:*`
  suggestion (a model on the Claude Pro plan), one `priority:P1|P2|P3` on
  non-epic issues (none on an epic), and a `release:vX.Y.Z` label only when
  a release in the repository's ladder (`docs/roadmap.md`, else the org
  ROADMAP's release train) gates the issue: that label set is the version's
  scope, released when its issues are done (CONTRIBUTING "Cutting a
  release"). Labels come from `.github`'s `labels.json`, applied to every
  repository as soon as it changes (never deleting one); a release version
  it lacks is added there (and to CONTRIBUTING's label table), or, in a
  repository that keeps its own release labels (AntHocNet), created with
  `gh label create release:vX.Y.Z`.
- Issue bodies: **Context** (evidence, numbers, links) · **Scope** ·
  **Acceptance criteria** (checkboxes) · **Depends on** (cross-repo form
  `swarm-routing/<repo>#N`) · **References**. Children of an epic say "Part of
  #N" and are linked as sub-issues. Comments you post end with the Claude Code
  footer.
- Issues migrated from AntHocNet carry `migrated` and start with *Migrated from
  `danieljoppi/AntHocNet#N`*.
- Epics are listed in a public repository's README `## Epics` and the org
  [ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md#epics),
  generated from the `epic` issues by `.github`'s `tools/epics/epics.py`. An
  open epic is Planned (no sub-issue closed) or In progress (some closed); it
  is Done or Dropped only once the epic itself is closed (completed or not
  planned). The lists follow the issues with no hand step: an issue change
  that can move them makes the org-managed `epics-changed.yml` run org-bot's
  `epics` task, which opens the refresh PRs. Never edit a generated section
  by hand; private repositories keep none.
<!-- org-sync:end conventions -->

## Git workflow

<!-- org-sync:begin git-workflow -->
- Branch from `main` (`claude/<short-topic>`), one focused change per PR.
- **Always open a PR to `main`** once the branch is pushed — every change is
  tracked through one.
- **PRs are squash-merged** (the only merge method enabled). The PR title is
  the commit on `main`: a lowercase Conventional Commit, `type(scope)!:
  subject`, type one of `feat fix docs style refactor perf test build ci
  chore revert`, subject starting lowercase.
- Push with `git push -u origin <branch>`; merge when CI is green.
- **`main` takes no direct push**, in any repo: its ruleset requires a PR and
  the required checks, not an up-to-date branch. Bots push `bot/<name>`
  branches and open PRs; a release is the bump PR from `bot/release`, tagged
  after it merges (CONTRIBUTING "Cutting a release").
- A PR behind `main` may merge as it is. Update it
  (`gh api -X PUT "repos/<owner>/<repo>/pulls/<n>/update-branch"`, the PR's
  base repository) only when `main` changed what it touches (a template, a
  workflow, a required check), then merge after its CI. Never update a
  merge-queue PR by hand: enable auto-merge and the queue tests it on the
  latest `main` (CONTRIBUTING "Merge when CI is green"). Never force-push a
  branch someone else pushed. A behind `bot/release` PR: dispatch the release
  `bump` again.
- **Settings are code.** Settings, rulesets, required checks and the Actions
  allowlist change only by a PR to the repo's `[settings]` in
  `.github/org-sync.toml` or to `templates/rulesets/` in
  `swarm-routing/.github`, never in the UI or by a direct API write. A
  rulesets change applies on merge, a `[settings]` change on its push through
  the org-managed `settings-apply.yml` (swarm-routing/.github#569). A required
  check runs on every PR (no `paths:` filter; skip work inside a gate job) and
  is named exactly as its check run. A new third-party action goes into
  `defaults.json` `selected_actions` (`templates/rulesets/`) in swarm-routing/.github
  before or with the workflow that uses it, or `repo-settings` refuses the repo.
<!-- org-sync:end git-workflow -->

<!-- org-sync:begin skills -->
## Agent skills

The org's procedures ship as the Claude Code plugin **`swarm-routing`**
([`swarm-routing/skills`](https://github.com/swarm-routing/skills)), which this
repository's `.claude/settings.json` enables; other agents install the same
skills with `npx skills add swarm-routing/skills` ([skills.sh](https://skills.sh)).
A skill is the procedure; its script does the work without it (golden rule 9),
so an agent without the skill starts from the script. Plugin missing? Run
`claude plugin marketplace update swarm-routing` and start a new session.

| Task | Script (any agent; in `swarm-routing/.github` unless named) | Skill |
|---|---|---|
| Bring a repository onto the org templates, or fix drift | `tools/org-sync/org_sync.py` | `org-repo` |
| Write or review a protocol's paper-fidelity sheet (`docs/fidelity.md`) | `tools/fidelity/fidelity.py` | `fidelity-sheet` |
| Check a diff against the org golden rules before a PR or review | `tools/protocol-review/check_invariants.py` | `protocol-review` |
| Bring the README, AGENTS/CLAUDE/CONTEXT and docs/ to the org standard | `tools/docs-review/check_docs.py` | `docs-review` |
| Find new papers on a topic, or confirm a reference (free sources only) | `tools/lit-search/lit_search.py` | `lit-search` |
| Write or review docs/references.bib (every paper and org release relied on, confirmed from its record) | `tools/fidelity/fidelity.py` (bib), `tools/zenodo/zenodo.py` | `references` |
| Take open pull requests from review to merge | `tools/pr-status/pr_status.py` | `pr-shepherd` |
| Measure what the agent files cost a session, or where its tokens went | `swarm-routing/skills` `tools/token-audit/token_audit.py` | `token-audit` |
| Register for the OpenSSF Best Practices badge, or check the answers | `cmd/bestpractices` (Go) | `bestpractices` |
| Check or bump the release a repository builds on (`swarm-core.lock`, `ns3-tools.lock`) | `tools/checks/release_lock.py`, `tools/checks/check-swarm-core-pin.py` | `dependency-bump` |
| Repair or add a port of the org's vcpkg registry | `swarm-routing/vcpkg-registry` `tools/port_bump.py` | `vcpkg-port` |
| Cut a release on the maintainer's request, and its aftercare | `tools/release/release_check.py`, `tools/zenodo/zenodo.py` | `release` |
| Run a benchmark campaign from a plan | `swarm-routing/sim-tools` `python/ns3_tool/campaign.py` | `ns3-campaign` |
| Record a reviewed SonarQube Cloud false positive or accepted finding | `tools/sonar-triage/sonar_triage.py` | `sonar-triage` |
| Coordinate workers across repositories (tickets, PRs, handoffs) | `tools/issues/handoff.py`, `tools/status/status.py`, `tools/issues/criteria.py` | `orchestrate` |

A skill only this repository uses lives in its own `.claude/skills/`; one two
repositories need moves to the plugin. Skills that file, cite and extract
papers stay in the maintainer's private library; a public skill may point to
them, never carry their content.
<!-- org-sync:end skills -->

<!-- org-sync:begin agent-defaults -->
## Working defaults

Condensed from [andrej-karpathy-skills](https://github.com/forrestchang/andrej-karpathy-skills).

- **Assumptions:** state the ones that matter. Ask only when the choice
  belongs to the maintainer (a default, a published number, a cell, the
  scope), with your recommendation and its reason, never the options alone.
  Otherwise pick the sensible option, say which, and keep going: long
  unattended runs, like campaigns, depend on that.
- **Simplicity:** the least code that solves the task. No speculative
  features, configurability or abstractions for one use.
- **Surgical diffs:** every changed line traces to the request. Match the
  surrounding style. Mention unrelated dead code rather than deleting it, and
  remove only the orphans your own change created. Update the doc or ADR of a
  documented decision you change.
- **Verifiable goals:** a bug gets a reproducing test first; a refactor passes
  before and after. Finish when the check passes, not when the code looks right.

## Session habits

- **Handoffs are always a ticket**: work in flight at a session's end, or a
  handoff asked for, is an issue from the *Handoff* template (label
  `handoff`), never a file in the repo; a session continuing a handoff
  updates that issue. Continued work starts from the newest open `handoff`
  issue for it, a new task from the request; close the issue, and any older
  one it superseded, when its work is done ([AntHocNet ADR-0013](https://github.com/swarm-routing/AntHocNet/blob/main/docs/adr/0013-track-bugs-and-findings-as-issues.md) item 5).
- **Attach only the repositories the task needs**: every request loads each
  attached repository's agent files.
- **Start from the record, not from memory:** the matching `handoff` issue,
  then the issue's acceptance criteria, then `main`. Check a claim against its
  source before it goes into an issue or a PR.
- **Script what repeats**: a check or lookup run more than a few times
  becomes a script in `tools/` that prints a summary; read the verdict, not
  the raw data (AntHocNet ADR-0014).
- **Automate what can be automated** (org CONTRIBUTING invariant 8): a step
  stays manual only when no API or permission exists for it, or the
  maintainer reserves the decision; list it in swarm-routing/.github#568.
- **Measure before cutting or adding agent text** with the `token-audit`
  skill (`swarm-routing/skills` `tools/token-audit/token_audit.py`). MCP
  servers, plugins, token habits and the long form of each pitfall below:
  [`docs/agents.md`](https://github.com/swarm-routing/.github/blob/main/docs/agents.md)
  in swarm-routing/.github (ADR-0005).

## Response style — caveman (token economy)

Answer in tight, low-filler prose: no hedging, pleasantries or preamble; same
information, fewer output tokens. **The record stays full:** code, commands,
paths, error text and benchmark numbers byte-for-byte, and commit messages,
PR bodies, ADRs, `docs/` and issue threads detailed (AntHocNet's AC_BE_NQOS /
A2 investigation was recoverable only from thorough threads). Caveman the
chat, not the record.

## Agent pitfalls

- **Before every push, run `make check`** (none: the "Build & verify"
  commands; `make pre-push TITLE='…'` where it exists) **and check the PR
  title** (Git workflow): a skipped step costs a CI round
  (swarm-routing/.github#586).
- `gh api … -F body=@file` reads the file; `-f body=@file` posts the literal
  text `@file`.
- When the permission system refuses a command (a merge, say), stop and report
  it. Never retry it another way, and never ask another agent to run it.
- Edit files with the editor tools, never a shell heredoc or `sed -i`, and
  touch one repository per command (swarm-routing/.github#578).
- Stage files by name, never `git add -A`; keep build output in `.gitignore`
  (swarm-routing/.github#644).
- A Go test reads only files under `cmd/` or `internal/` (`testdata/`)
  (swarm-routing/.github#587).
- Clean up only your own directory, never a shared one
  (swarm-routing/.github#644).
- Search an output the harness saved to a file (`grep`, `head`, `sed -n`),
  never read it whole; wait on a PR with `pr_status.py wait` or `wait
  --merged`, not by subscribing to its activity (swarm-routing/.github#794).
- A PR body's `Closes #N` closes the issue on merge; write `Part of #N` while
  acceptance criteria remain open.
- Before saying a tool or check is missing, look at `main` (`git fetch`,
  `origin/main`), not a stale local checkout.
- Write another repository's issue in full, `swarm-routing/<repo>#N`, also in
  a list or range: a bare `#N` links to the repository the text is in
  (swarm-routing/.github#277). An ns-3 item is its GitLab URL (or link text
  `nsnam/ns-3-dev#N`); text bound for ns-3's GitLab names ours by full GitHub
  URL (CONTRIBUTING "ns-3 bugs (RCAPA)").
- An issue called done in `ROADMAP.md` or an AGENTS.md is not evidence: read
  its acceptance criteria (swarm-routing/.github#274).
- Change text inside `org-sync:begin/end` markers only through
  `swarm-routing/.github` `templates/`, then org-bot's refresh PRs; never add
  such commits to an unrelated PR (swarm-routing/.github#236).
- With a merge queue, merge by enabling auto-merge (squash); a direct merge is
  refused (HTTP 405). Only the required checks (`rules/branches/main`) gate
  a merge; a report-only check (`codecov/patch`, Sonar) is triaged, not
  waited on. Merge an outside contributor's PR only after `dco` passed on its
  head, and never push to it (swarm-routing/.github#288; CONTRIBUTING "Merge
  when CI is green").
- `review / coderabbit` is required (swarm-routing/.github#294), so
  auto-merge may go on (outsiders: after `dco`); verify each thread, then
  fix or answer it, then resolve (CONTRIBUTING "AI review
  findings"). Thread-free: `pulls/N/comments` and the reviews show none.
  Where not required, wait with `pr_status.py gate REPO#N`
  (swarm-routing/.github#238).
- Never add a `Signed-off-by` trailer, for the maintainer or anyone else.
- Never delete a stale branch or ask the maintainer to: org-bot's daily
  `branch-sweep` does (swarm-routing/.github#595).
- Releases are cut on request only, once the version's `release:vX.Y.Z`
  issues and its ladder exit criteria are done; never approve a gated publish;
  recover a failed publish with "Re-run all jobs"; read a DOI from Zenodo,
  never type it; never dispatch the site's `release-sync.yml` by hand
  (swarm-routing/.github#571).
- Cite a paper by its `https://doi.org/<DOI>` link, read from its record
  (`lit-search`), or a DOI-less work by its publisher's page; never point into
  or name the private paper library.
- Never dismiss a security alert or handle a leaked secret: both are the
  maintainer's; review `security-autofix.yml`'s PRs like any other
  (swarm-routing/.github#629).
- A suspected bug gets its RCAPA ticket before any investigation, pausing
  other work: ns-3 in swarm-routing/sim-tools, a published-library
  regression in its repository. Open it with swarm-routing/.github
  `tools/rcapa/rcapa.py open` (the API sets no form labels), log each step
  (`rcapa.py log`). Workarounds link the ID; upstream reports go only through
  swarm-routing/ns3-upstream-report; `git tag --contains` decides, never
  memory (CONTRIBUTING "RCAPA"; swarm-routing/.github#952).
- Coordination (swarm-routing/.github#1140): tags by `campaign-tag.yml`
  (maintainer; orchestrator: reviewed frozen plans), no REST `git/refs`
  write (use `git push`); say "needs <repo>" first; reply to `@parent`;
  tick boxes, then close; a post-merge review: a normal "do not merge" PR.
<!-- org-sync:end agent-defaults -->

## Where to look

| You want to… | Go to |
|--------------|-------|
| Know which release a piece of work serves, or why something is not planned | [`docs/roadmap.md`](docs/roadmap.md) (the release ladder, adopted 2026-11-11; issues carry `release:` labels) |
| The org's invariants, labels, issue shape | [`swarm-routing/.github` CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md) |
| The arm being promoted (GPL-2.0-only) | AntHocNet `ns3/baselines/adaptive/model/termite-routing-protocol.{h,cc}`, its README fidelity notes, `ns3/tools/fixtures/termite/termite-anchor.flows`; swarm-routing/AntHocNet#587 |
| The v2.5.0 result and the anchor miss | AntHocNet `docs/benchmarks/v2.5.0-comparators.md` |
| The plan and exit criteria | swarm-routing/.github#51, org ROADMAP "Phase 5: Termite" |
| Shared primitives (pheromone table, evaporation, roulette) | `swarm-routing/ns3-swarm-core` |
| Benchmark against AODV/OLSR/AntHocNet/ARA | `swarm-routing/ns3-tools` arenas, results into `swarm-routing/benchmarks` |
| Record an architecture decision | [`docs/adr/`](docs/adr/) (`0000-template.md`) |
| Pick up open work | this repo's issues — highest open `priority:P*` first; newest open `handoff` issue for work in flight |
