# TRM-001: core calls libm exp and pow, so native and WebAssembly builds differ by 1 ULP

## Summary

| | |
|---|---|
| ID | TRM-001 |
| RCAPA ticket | [swarm-routing/Termite#259](https://github.com/swarm-routing/Termite/issues/259): `[rcapa] TRM-001 core: libm exp/pow make native and WebAssembly differ by 1 ULP` |
| Status | fixed (swarm-routing/Termite#262, swarm-routing/Termite#264) and released in v0.2.0; the consumer that found it runs green on that release |
| Releases | none affected: `git tag --contains f26e903` names no release before v0.2.0, which carries the fix (`git tag --contains bfda73e`). Introduced by `core/termite-router.cc` as first committed in `f26e903`; last commit without the fix: `eb5d620` |
| Found | 2026-11-29, in swarm-routing/Termite#259, by the site's audit of Termite `main` `eb5d620` (swarm-routing/swarm-routing.github.io#400) |
| Last checked | 2026-11-29: the tests below built and run on swarm-core v2.2.0 (glibc), mutated both ways |
| Impact | a consumer that builds `core/` natively and for WebAssembly (the site) gets pheromone decay factors and forwarding weights 1 ULP apart; its decision trace matches, its frame-byte comparison would not. No published version, no published number |
| Fixed in | swarm-routing/Termite#262 (switch, default off), swarm-routing/Termite#264 (default on); the preventive test is in the PR that adds this document. Release: [v0.2.0](https://github.com/swarm-routing/Termite/releases/tag/v0.2.0) ([doi:10.5281/zenodo.25576958](https://doi.org/10.5281/zenodo.25576958)) |

`core/termite-router.cc` called the C library's `std::exp` and `std::pow`
directly. glibc and Emscripten's musl round them differently, so the same
core on two platforms holds pheromone values and forwarding weights 1 ULP
apart. Both calls now go through swarm-core's `det::exp` and `det::pow`
(`swarm-det-math.h`, swarm-core v2.2.0) behind `Config::deterministicMath`,
on by default.

## Problem and detection

Found by the site's audit of Termite `main` `eb5d620`, which read
`core/termite-router.cc` and saw the two libm calls (swarm-routing/Termite#259,
body "Context"). The same class as swarm-routing/AntHocNet#1294 (AHN-001);
swarm-routing/swarm-core#113 (SWC-001) covers only swarm-core's own calls.
No consumer had yet failed a build or test: the finding is from a source read.

## Reproduction

The two functions disagree at some inputs; a build with `deterministicMath`
off calls the platform's, one with it on calls swarm-core's. On glibc, with
swarm-core v2.2.0 (`swarm-core-2.2.0.tar.gz`, SHA256 in `swarm-core.lock`),
a program that calls both on run-time values:

```bash
# swarm-core v2.2.0, from the release asset swarm-core.lock names
curl -fsSL -O https://github.com/swarm-routing/swarm-core/releases/download/v2.2.0/swarm-core-2.2.0.tar.gz
echo "f71ca2fe95fa285e36525bca461d1f510b8b4307b39ec6b0c4a684fb77859431  swarm-core-2.2.0.tar.gz" | sha256sum -c -
tar xzf swarm-core-2.2.0.tar.gz

cat > p.cc <<'EOF'
#include "swarm-det-math.h"
#include <cmath>
#include <cstdio>
int main() {
    // volatile: the compiler would fold constant std:: calls with its own maths
    const volatile double r = 0.4, s = 22.33, t = 0x1.624dd2f1a9fbfp-2;
    std::printf("pow(0.4, 22.33): det %.17g libm %.17g\n", swarm::core::det::pow(r, s),
                std::pow(r, s));
    std::printf("exp(-0.346):     det %.17g libm %.17g\n", swarm::core::det::exp(-t),
                std::exp(-t));
}
EOF
g++ -std=c++23 -I swarm-core/core p.cc swarm-core/core/swarm-det-math.cc -o p && ./p
```

- Release / commit: Termite `eb5d620` (calls at `core/termite-router.cc:54` and `:431`); swarm-core v2.2.0.
- Seed / run: none; pure functions.
- Expected: the same bits on every platform.
- Actual on glibc: `pow(0.4, 22.33)`: det `1.3001683995538913e-09`, libm `1.3001683995538911e-09`; `exp(-0x1.624dd2f1a9fbfp-2)`: det `0.70751248710650161`, libm `0.70751248710650172`. At the defaults (`decayRate` 0.105, `sensitivity` 2) both give libm's exact bits on glibc (swarm-routing/Termite#259, comment 7260761534), so the 1 ULP shows on other libms or at non-default parameters. A constant `std::exp` or `std::pow` in a test is folded by the compiler with its own maths, so the comparison must use run-time values (`volatile`).

The consumer's failing check (a frame-byte comparison of the WebAssembly and native cores on the site) is not in this repository and was not run.

## Root cause: five whys

1. **Why can native and WebAssembly builds hold values 1 ULP apart?** The core's decay factor and forwarding weights come from libm: `retainPerPeriod_(std::exp(-config.decayRate))` at `core/termite-router.cc:54` and `std::pow((e.value + config_.threshold) / best, config_.sensitivity)` at `:431`, both at `eb5d620`. glibc and musl round `exp` and `pow` differently, and the run above shows 1 ULP between libm and `det::` for inputs a Config can hold.
2. **Why does that reach what the router does?** The factor multiplies every pheromone cell each period (`std::max(e.value * retainPerPeriod_, floor)`, `core/termite-router.cc:505` at `eb5d620`), and the weights are the roulette's input, so a 1 ULP weight moves the draw's boundary (the preventive test finds a draw where the next hop differs).
3. **Why did the core call libm directly?** swarm-core had no deterministic `exp` and `pow` for it to call until v2.2.0 (swarm-routing/swarm-core#113), and the core's pin moved to v2.2.0 only in `083c295` (swarm-routing/Termite#261), the commit before the fix. The calls came with the first commit of the file (`f26e903`).
4. **Why was it not seen when the core was written?** The determinism rule covers randomness, wall-clock time and container order ("All randomness through the simulator's seeded streams ... never libc `rand()`", `AGENTS.md` golden rule 5); it names no maths function. That the review did not look at `<cmath>` calls is a hypothesis: no review record says either way.
5. **Why did our checks let it in?** Every check runs on one platform: `core.yml` runs on `ubuntu-24.04` only (`.github/workflows/core.yml:32`), and the `determinism:` gate runs `termite-grid --seed={seed}` twice on one binary (`.github/workflows/ns3.yml:71`), so a libm difference cannot show. Nothing was released with it: there is no Termite release and the port is unpublished, so the finding came from a consumer's audit before any release. The gap in the checks is the missing cross-libm case, which the preventive test below narrows to a bit comparison against `det::`.

## Diagrams

### Failing call chain

```mermaid
sequenceDiagram
    participant S as site, native and WebAssembly
    participant R as Router
    participant L as libm, glibc or musl
    S->>R: construct with decayRate
    R->>L: exp of minus decayRate
    L-->>R: factor, last bit per libm
    S->>R: data packet to a known destination
    R->>L: pow of ratio and sensitivity
    L-->>R: weight, last bit per libm
    R->>R: roulette over the weights
```

### Components involved

```mermaid
classDiagram
    class Config {
        deterministicMath
        decayRate
        sensitivity
    }
    class Router {
        retainPerPeriod_
        onReceive()
    }
    class det {
        exp()
        pow()
    }
    Config --> Router
    Router --> det : on
    Router --> libm : off
```

## Corrective actions

| Action | Where | Status |
|--------|-------|--------|
| `Config::deterministicMath` and the ns-3 attribute `DeterministicMath`, default off; `det::exp` and `det::pow` at the two calls | swarm-routing/Termite#262 | done |
| A/B before the default moved: 20 paired seeds, two families, all deltas +0.00 with zero-width CIs; the flag reached the attribute (`##ARGS##`, a misspelt probe is rejected) | swarm-routing/Termite#263, [comment](https://github.com/swarm-routing/Termite/issues/259#issuecomment-7260067702), [switch check](https://github.com/swarm-routing/Termite/issues/259#issuecomment-7260752958) | done |
| Default on (`Config` and the attribute), fidelity row updated | swarm-routing/Termite#264 | done |
| A release carries the fix, and the consumer that found it (the site) runs green on it | [v0.2.0](https://github.com/swarm-routing/Termite/releases/tag/v0.2.0) ([doi:10.5281/zenodo.25576958](https://doi.org/10.5281/zenodo.25576958)); the site at `dc30f5d` pins it (`protocols.lock`), and its [Pages run 52132502362](https://github.com/swarm-routing/swarm-routing.github.io/actions/runs/52132502362) compares Termite's native and WebAssembly traces and frame bytes on seeds 1, 2, 7 and 42 (`FRAMES_GATE=1 tools/protocol_parity.sh termite build/src/Termite 120 "1 2 7 42"`): `termite parity: PASS` | done |

## Preventive actions

| Action | Where | Status |
|--------|-------|--------|
| Core test `TestDeterministicMath` (`core/test/test-router.cc`): at a non-default decay rate (`0x1.624dd2f1a9fbfp-2`) and sensitivity (22.33), where `det::` and glibc differ, the decay factor and the roulette's pick equal the bits of `det::exp` and `det::pow` with the switch on, and of `std::exp` and `std::pow` with it off. It fails when either call is swapped for the other (checked by editing the router both ways) | the PR that adds this document | done |
| Platform-independence of the test: the expectations are computed from `det::` and `std::` at run time, so on a libm that agrees with `det::` the test still holds | same | done |

## Timeline

| Date | Event |
|------|-------|
| 2026-11-29 | Found by the site's audit of `eb5d620`; ticket opened (swarm-routing/Termite#259); maintainer decides to adopt `det::` behind a default-off switch |
| 2026-11-29 | Switch added, default off (swarm-routing/Termite#262, `ce1ade7`) |
| 2026-11-29 | A/B plan (swarm-routing/Termite#263, `fdc7ef4`) run: bit-identical; switch applied, checked from `##ARGS##` and a misspelt-attribute probe; `det::exp(-0.105) == std::exp(-0.105)` on glibc |
| 2026-11-29 | Default on (swarm-routing/Termite#264, `bfda73e`) |
| 2026-11-29 | This document and the preventive core test; release still open |
| 2026-12-23 | v0.2.0 released with the fix |
| 2026-12-27 | The site runs green on v0.2.0, frame bytes compared ([Pages run 52132502362](https://github.com/swarm-routing/swarm-routing.github.io/actions/runs/52132502362), `dc30f5d`) |

## Links

- [swarm-routing/Termite#259](https://github.com/swarm-routing/Termite/issues/259), the ticket and its logged steps
- swarm-routing/Termite#262, swarm-routing/Termite#263, swarm-routing/Termite#264
- swarm-routing/swarm-core#113 (SWC-001), swarm-routing/AntHocNet#1294 (AHN-001), swarm-routing/swarm-routing.github.io#400
- `docs/fidelity.md`, row "ch. 4: deterministic math"
