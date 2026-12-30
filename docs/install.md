# Install Termite

Termite has two installable parts: `core/`, the simulator-free C++23 library
(CMake package `termite-core`, imported target `termite::core`), and the ns-3
contrib module `termite` in `ns3/`, which compiles `core/` inside ns-3. Each
section below says which part it covers. The commands are the ones CI runs
(`core.yml` for `core/`, the `ci` job of `ns3.yml` for the module); where this
page says a command was run by hand, it was run on Ubuntu 24.04.

## Supported platforms

| Part | Platform | Compiler, C++ standard | CMake | Simulator |
|------|----------|------------------------|-------|-----------|
| `core/` | Linux x64 (Ubuntu 24.04, as CI) | GCC 13 / Clang 18, C++23 | 3.20 or newer (CI: 3.28) | none |
| ns-3 module | Linux x64, inside the `ns3-dev` container image | GCC 13.3, C++23 (the image's) | 3.28 (the image's) | ns-3 3.49 |

## Linux through vcpkg (manifest mode)

Termite v0.1.0 shipped without a vcpkg port (swarm-routing/.github#881), so
`vcpkg install termite-core` does not exist yet; the port lands with v0.2.0
and this section then gets its `vcpkg.json` and registry entry. Until then
vcpkg supplies only what `core/` depends on: **swarm-core**, from the org's
registry [swarm-routing/vcpkg-registry](https://github.com/swarm-routing/vcpkg-registry),
and you build and install `core/` from this repository's source.

Install vcpkg once (CI pins the commit that `vcpkg-configuration.json` names
as the builtin baseline):

```bash
git clone https://github.com/microsoft/vcpkg.git "$HOME/vcpkg"
"$HOME/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$HOME/vcpkg"
```

Get the source (`vcpkg.json` and `vcpkg-configuration.json` at the repository
root already pin swarm-core's version and the registry baseline) and install
the CMake package, as `core.yml`'s package step does:

```bash
git clone https://github.com/swarm-routing/Termite.git
cd Termite
prefix="$PWD/build/prefix"
installed="$PWD/build/vcpkg_installed"
cmake -S core -B build/pkg -DCMAKE_BUILD_TYPE=Release -DTERMITE_CORE_INSTALL=ON -DTERMITE_CORE_TESTS=OFF \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_INSTALLED_DIR="$installed"
cmake --build build/pkg -j "$(nproc)"
cmake --install build/pkg --prefix "$prefix"
```

The install holds `lib/libtermite_core.a`, `include/termite-core/` and
`lib/cmake/termite-core/`. Use it from your own CMake project; the package
finds swarm-core through its own `find_dependency`, so both prefixes go on
`CMAKE_PREFIX_PATH`:

```cmake
cmake_minimum_required(VERSION 3.20)
project(my-simulation CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(termite-core CONFIG REQUIRED)
add_executable(my-simulation main.cc)
target_link_libraries(my-simulation PRIVATE termite::core)
```

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH="$prefix;$installed/x64-linux"
cmake --build build
```

`core/test/consumer-package/` is a complete consumer; its `consumer.cc`
includes `termite-router.h` and prints `consumer: ok`. The check that
`core/` builds and its tests pass, without installing:

```bash
make core-test VCPKG_ROOT="$VCPKG_ROOT"
```

## ns-3

The module builds on one ns-3 release: the one in the `ns3-dev` image that
`ns3.yml` uses (`ns3-versions: ["latest"]`, ns-3 3.49 today; `docs/development.md`).
Older releases (3.42 and newer) run only on demand, through the workflow's
`ns3-versions` dispatch input. Termite v0.1.0 does not ship a working module
(its release notes say so); build from `main`.

### ns-3.49

- **Required tools**: Docker (about 4 GB free for the debug image) and Git.
  Everything else (ns-3 3.49, GCC 13.3, CMake 3.28; `docs/development.md`) is in the
  image `ghcr.io/swarm-routing/ns3-dev:latest-debug`. The module also needs the
  ns-3 module `swarm-core` from swarm-routing/swarm-adapter-ns3, at the tag
  `dependencies:` of `.github/workflows/ns3.yml` names.
- **Optional tools**: the `latest-sanitized` image (ASan + UBSan, what the
  second CI leg uses; about 6 GB more), a checkout of swarm-routing/ns3-tools
  for the `routing-compare` harness arm (`docs/development.md`, "Run").
- **Install**: either `make test` (it runs `core-test` first, so it also needs
  host CMake and a C++23 compiler, and `VCPKG_ROOT` set to a vcpkg checkout or
  `SWARM_CORE_DIR` set to a swarm-core checkout's `core/`; it then runs the
  Docker build below), or by hand, with Docker and Git only (the commands of
  CI's `ci` job, `reusable-ns3-ci.yml`):

```bash
git clone https://github.com/swarm-routing/Termite.git
tag="$(sed -n 's#.*swarm-core=swarm-routing/swarm-adapter-ns3@\(v[^[:space:]]*\).*#\1#p' Termite/.github/workflows/ns3.yml | head -1)"
git clone --branch "$tag" https://github.com/swarm-routing/swarm-adapter-ns3.git
docker run --rm -v "$PWD/Termite:/src/termite:ro" -v "$PWD/swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --strict-warnings --quality-modules termite --test \
    swarm-core=/src/swarm-adapter-ns3 termite=/src/termite/ns3
```

  This builds the module, then runs `test.py -s termite`. The example
  `ns3/examples/termite-grid.cc` (a 4 x 4 grid that delivers) is the program
  CI's determinism gate runs, as `termite-grid --seed=1`.
- **Known bugs on this release**: see the register below.

## OMNeT++

Not supported yet: swarm-adapter-omnet adds it. This section gets one
subsection per OMNeT++ release once a release of this repository supports it.

## Known simulator bugs

<!-- org-sync:begin known-bugs -->
<!-- Generated from swarm-routing/sim-tools docs/ns3-bugs.md by swarm-routing/.github
     cmd/ns3-bugs (swarm-routing/.github#884); never edit by hand: a change goes to the register. -->
Upstream ns-3 defects our repositories meet, from the org's [ns-3 bug register](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-bugs.md).
Each ID links its RCAPA (the reproduction, the root cause, the upstream report).

| ID | What breaks | ns-3 versions | Status | Our fix or workaround |
|----|-------------|---------------|--------|-----------------------|
| [NS3-001](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-icmp-livelock.md) | AODV livelocks in a zero-time ICMP "net unreachable" storm | 3.49 and ns-3-dev `master` `8ec9b4a1` (run); not 3.48 | open upstream; reported, fix proposed (not ours); worked around | AODV-family arms on `ns3-dev:3.48` (AntHocNet CI) until the harness guard reaches them: `routing-bench` wraps the `aodv` arm in a guard ([swarm-routing/sim-tools#322](https://github.com/swarm-routing/sim-tools/pull/322)) applying [nsnam/ns-3-dev!3101](https://gitlab.com/nsnam/ns-3-dev/-/merge_requests/3101)'s rules (maintainer decision 2026-11-23, swarm-routing/sim-tools#238); strict XFAIL `3.49 sparse-aodv` in swarm-routing/sim-containers `test/known-failures.txt`; the patch `ns3/patches/NS3-001/` ([nsnam/ns-3-dev!3101](https://gitlab.com/nsnam/ns-3-dev/-/merge_requests/3101) at `d3fbcacb`; `apply.sh` applies it only to a source with the bug, [swarm-routing/sim-tools#378](https://github.com/swarm-routing/sim-tools/issues/378)), which the vcpkg `ns3` port applies by the same rule (maintainer decision 2026-11-25, [swarm-routing/vcpkg-registry#81](https://github.com/swarm-routing/vcpkg-registry/pull/81); its own copy until it takes the released asset, [swarm-routing/sim-tools#380](https://github.com/swarm-routing/sim-tools/issues/380)) |
| [NS3-002](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-socket-map-heap-order.md) | AODV and DSDV order per-interface sockets by heap address | 3.42, 3.48, 3.49 and ns-3-dev `master` `8ec9b4a1`, `a150de8f` (run); 3.42, 3.48, 3.49 (read) | open upstream; reported; worked around | `--isolateArms` (default since v1.1.0); AntHocNet: its own maps ordered, stock `aodv` in its own process, the order gate on `anthocnet` rows only |
| [NS3-003](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-dsdv-null-route.md) | DSDV sends on a route with a null output device (assert, or a silent SIGSEGV when optimized) | 3.36–3.48 and ns-3-dev 2026-08 (run); 3.49 (read) | open upstream; reported, fix proposed; worked around | AntHocNet's `isl-grid` refuses `dsdv` on multi-interface topologies, checked by its satellite arm smoke |
| [NS3-004](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-hello-restart.md) | AODV never restarts its hello timer when an interface comes back up (a restarted node sends no HELLO for the rest of the run) | 3.49 and ns-3-dev `master` `8a06b457` (run); 3.49, `master` (read) | open upstream; draft ready | none: `--failures` is opt-in; `ns3/routing-bench/README.md` "Scripted failures" names the limit ([swarm-routing/sim-tools#361](https://github.com/swarm-routing/sim-tools/pull/361), open) |
| [NS3-005](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-lifetime-overflow.md) | AODV route lifetime overflows int64 when an interface comes up after t=0 (`GetMaximumSimulationTime() + Now()`: UBSan aborts; undefined behaviour otherwise) | 3.49 and ns-3-dev `master` `d07400ba` (run); 3.7–3.49, `master` (read) | open upstream; reported; patch kept here and in the patched images | the patch `ns3/patches/NS3-005/` (`apply.sh` applies it only to a source with the bug), applied in swarm-routing/sim-containers `ns3-dev:3.49-{debug,sanitized}-patched-5c58dfa` (publish run 45712453689, the patch at sim-tools `1b36c739`); `--failures` AODV restarts ([swarm-routing/sim-tools#361](https://github.com/swarm-routing/sim-tools/pull/361)) abort on sanitized stock builds: the suite leaves them out where the source has the bug and runs them on the patched sanitized image (`ns3.yml` `failures-patched`) |
| [NS3-006](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-wifi-energy-early-off.md) | WifiRadioEnergyModel switches itself OFF before its BasicEnergySource depletes (the battery stops draining; the PHY never turns off) | 3.49 (run, read) | upstream not checked; worked around | `routing-bench --energySource` drains its `BasicEnergySource` with its own device energy model, never `WifiRadioEnergyModel` ([swarm-routing/sim-tools#482](https://github.com/swarm-routing/sim-tools/pull/482)) |
| [NS3-007](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-wifi-off-mid-tx.md) | `WifiPhy::SetOffMode` during a no-ack (broadcast) transmission: the frame exchange's end-of-TX lambda dereferences a null MPDU | 3.49 (run, read) | upstream not checked; worked around | `routing-bench --energySource` turns a depleted radio off only outside a transmission ([swarm-routing/sim-tools#482](https://github.com/swarm-routing/sim-tools/pull/482)) |
| [NS3-008](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-icmp-flood.md) | No-route ICMP errors flood route discoveries under AODV: a relay's no-route drop of another host's data gets an RFC 1812 net unreachable on top of AODV's RERR, each needing a route back to the source (26 pp PDR, 3.4× NRL on a near-static cell) | 3.49 (run, read); not 3.48 (run); ns-3-dev `master` not checked | upstream not checked; draft in progress; worked around | `routing-bench`'s `aodv` arm vetoes every no-route ICMP error (`IcmpNoRouteMode::VetoAll`, named on `##CONFIG##` as `routing-bench::aodv::IcmpNoRoute=veto-all`; ns-3.48 and earlier unchanged); RFC 3561 6.11 (AODV reports by RERR); maintainer decision 2026-12-10 on [swarm-routing/sim-tools#510](https://github.com/swarm-routing/sim-tools/issues/510) |
| [NS3-009](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-queued-source.md) | AODV and DSDV rewrite a queued packet's source address when its route is found: on a node with several interfaces UDP loses the packet and TCP never connects when checksums are on, and FlowMonitor never counts the delivery | 3.42, 3.48, 3.49 and `master` `da109f02` (run); 3.19, 3.36, 3.42, 3.48, 3.49 and `master` `da109f02` (read); not 3.10 (read) | open upstream; worked around | `isl-grid` and `leo-walker` report the skipped deliveries to FlowMonitor (`CountRewrittenSources`); `routing-compare`'s nodes have one interface |
| [NS3-010](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-reply-seqno.md) | AODV's destination raises its sequence number only for a request exactly one ahead: suspected refused replies, which cannot occur in stock `aodv` | 3.49 and `master` `da109f02` (run); 3.42, 3.48, 3.49 and the same `master` (read) | **not a bug**: no request is ever ahead (0 of 26,495 on 3.49, 0 of 26,524 on `master`); RFC 3561 6.1 and 6.6.1 contradict each other, ns-3 follows 6.6.1 | none needed |
| [NS3-011](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-stale-route.md) | AODV does not raise a lost destination's sequence number when a route breaks (RFC 3561 6.11, step 1), so a node can accept a stale route and a loop can close | 3.49 and `master` `da109f02` (run); 3.20, 3.30, 3.42, 3.48, 3.49 and the same `master` (read) | open upstream | none; step 1 gives the `aodv` arm about 4 points more PDR at less than half the routing load (20 seeds, two cells) |
| [NS3-012](https://github.com/swarm-routing/sim-tools/blob/main/docs/ns3-rcapa/ns3-rcapa-aodv-bound-queue.md) | AODV stops sending the packets queued for a destination at the first one bound to another interface than the route's; those behind it wait for the next route discovery or are lost | 3.49 and `master` `da109f02` (run); since 3.8 (`git tag --contains`) | open upstream | none needed: `routing-compare`'s nodes have one interface |

Fixed upstream, but present in an older ns-3 release you may still pin:

| What breaks | ns-3 versions | Fixed in | Our fix or workaround |
|-------------|---------------|----------|-----------------------|
| 802.11b HR/DSSS (5.5, 11 Mb/s) frames dropped as an unsupported modulation: `GetModulationClassForStandard(WIFI_STANDARD_80211b)` returns `WIFI_MOD_CLASS_DSSS`, and since 3.41 `WifiPhy::StartReceivePreamble` refuses any class above it | 3.42 (run); 3.41, 3.42 (read); not 3.40 or earlier (no gate, read) | 3.43 (`da9fcebe`) | strict XFAIL `3.41`/`3.42` `dsdv-manet`, `dense-{aodv,olsr,dsdv}` (`no-packets-delivered`) in swarm-routing/sim-containers `test/known-failures.txt` ([swarm-routing/sim-containers#250](https://github.com/swarm-routing/sim-containers/pull/250)); [swarm-routing/AntHocNet#923](https://github.com/swarm-routing/AntHocNet/issues/923) to check for 802.11b above 2 Mb/s on 3.42 |
| Four wifi unit suites (`wifi-txop`, `wifi-mlo`, `wifi-gcr`, `wifi-emlsr-basic-exchanges`) fail when `test-runner` is built without the `test` module: the tests match frames by packet UID, which needs packet metadata on, and 3.48 turns it on only through `src/test`'s `ns3tcp` suites (a test bug; `wifi-txop` then reads past its frame list) | 3.48 (run) | 3.49 (the tests use the MPDU's own UID) | strict XFAIL `3.48 unit:<suite>` in swarm-routing/sim-containers `test/known-failures.txt` |
<!-- org-sync:end known-bugs -->

## Troubleshooting

- **`vcpkg install termite-core` finds no port**: there is none until v0.2.0;
  build `core/` from source as above.
- **`find_package(termite-core)` cannot find swarm-core**: put the vcpkg
  install prefix (`$installed/x64-linux`) on `CMAKE_PREFIX_PATH` beside the
  prefix you installed `core/` to.
- **vcpkg fails to resolve `swarm-core`**: keep the repository's
  `vcpkg.json` and `vcpkg-configuration.json` together; the baseline in the
  second names the registry commit that holds the version the first pins.
  Do not bump either by hand (`AGENTS.md`).
- **`C++23` errors**: GCC 13 or Clang 17+ is needed; Ubuntu 24.04's `g++` is GCC 13.3.
- **`ns3-build-contrib` cannot find `swarm-core`**: the `swarm-core=` checkout
  must be at the tag `ns3.yml` names; `make test` clones it there and warns
  when an existing checkout is at another tag.
