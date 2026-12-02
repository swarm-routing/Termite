# Configuration

Every parameter of Termite: its default, its unit, where the default comes
from and how to change it. For someone reproducing a result or tuning a
scenario.

## How to set a parameter

Each field of `core::Config` ([`core/termite-config.h`](../core/termite-config.h))
is an ns-3 attribute of `ns3::termite::RoutingProtocol` of the same name in
CamelCase ([#100](https://github.com/swarm-routing/Termite/issues/100)). Its
default is read from `core::Config{}`, so the core holds the one copy of
every value and `ns3/` repeats none:

```text
# in a script
ns3::Config::SetDefault("ns3::termite::RoutingProtocol::Sensitivity", DoubleValue(10.0));
# or through the helper, before Install
TermiteHelper termite;
termite.Set("Sensitivity", DoubleValue(10.0));
# or on the command line of a program that calls CommandLine::Parse
--ns3::termite::RoutingProtocol::Sensitivity=10
```

Each attribute's checker refuses a value out of its range. The router is
built from the values at `DoInitialize`, which aborts with a message on a
combination it cannot run with (`RoutingProtocol::ConfigError`): `PheromoneFloor`
+ `Threshold` must be > 0 (eq. 4.3 divides by the best weight), and
`PheromoneFloor` <= `InitialPheromone` <= `PheromoneCeiling`. Held data waits
in swarm-core's deferred queue (`ns3::DeferredPacketQueue`, the base's
`DeferredQueue`), so `HeldCapacity` <= its `MaxPackets` (64) and `RreqTimeout`
< its `MaxAge` (30 s); raise those to go beyond. `core/` alone takes a
`core::Config` in `core::Router`'s constructor.

## Parameters

Each row's long form (the paper's wording, readings, deviations) is its row in
[`docs/fidelity.md`](fidelity.md) "Parameters".

| Name | Type | Default | Unit | Range | Source | Set by |
|---|---|---|---|---|---|---|
| `InitialPheromone` ([`core::Config::initialPheromone`](../core/termite-config.h)) | `double` | `1` | none | [PheromoneFloor, PheromoneCeiling] | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::InitialPheromone` |
| `PheromoneCeiling` ([`core::Config::pheromoneCeiling`](../core/termite-config.h)) | `double` | `10000` | none | >= PheromoneFloor | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::PheromoneCeiling` |
| `PheromoneFloor` ([`core::Config::pheromoneFloor`](../core/termite-config.h)) | `double` | `0.1` | none | >= 0; PheromoneFloor + Threshold > 0 | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::PheromoneFloor` |
| `DecayRate` ([`core::Config::decayRate`](../core/termite-config.h)) | `double` | `0.105` | per decay period | >= 0 | [R05] Table 4.1, p. 84 (eq. 4.2) | `ns3::termite::RoutingProtocol::DecayRate` |
| `DecayPeriod` ([`core::Config::decayPeriod`](../core/termite-config.h)) | `double` | `1` | s | >= 0 (0: no decay) | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::DecayPeriod` |
| `Threshold` ([`core::Config::threshold`](../core/termite-config.h)) | `double` | `0` | none | >= 0 | [R05] §4.2.5, p. 74 (K, eq. 4.3) | `ns3::termite::RoutingProtocol::Threshold` |
| `Sensitivity` ([`core::Config::sensitivity`](../core/termite-config.h)) | `double` | `2` | none | >= 0 | [RW03] eq. 3 (F, eq. 4.3); [#6](https://github.com/swarm-routing/Termite/issues/6) | `ns3::termite::RoutingProtocol::Sensitivity` |
| `Deposit` ([`core::Config::deposit`](../core/termite-config.h)) | `double` | `1` | none | > 0 | [RW03] eq. 1 (γc, eq. 4.1); [#4](https://github.com/swarm-routing/Termite/issues/4), [#6](https://github.com/swarm-routing/Termite/issues/6) | `ns3::termite::RoutingProtocol::Deposit` |
| `DeadEndBounce` ([`core::Config::deadEndBounce`](../core/termite-config.h)) | `bool` | `false` | none | true, false | implementation choice: a default-off mechanism beyond the paper ([#4](https://github.com/swarm-routing/Termite/issues/4), [#6](https://github.com/swarm-routing/Termite/issues/6)) | `ns3::termite::RoutingProtocol::DeadEndBounce` |
| `DataTtl` ([`core::Config::dataTtl`](../core/termite-config.h)) | `uint8` | `32` | hops | 1–255 | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::DataTtl` |
| `RreqTimeout` ([`core::Config::rreqTimeout`](../core/termite-config.h)) | `double` | `2` | s | > 0, < the deferred queue's `MaxAge` | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::RreqTimeout` |
| `RreqsPerRequest` ([`core::Config::rreqsPerRequest`](../core/termite-config.h)) | `uint32` | `2` | none | >= 1 | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::RreqsPerRequest` |
| `RreqTtl` ([`core::Config::rreqTtl`](../core/termite-config.h)) | `uint8` | `32` | hops | 1–255 | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::RreqTtl` |
| `RrepTtl` ([`core::Config::rrepTtl`](../core/termite-config.h)) | `uint8` | `32` | hops | 1–255 | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::RrepTtl` |
| `HelloPeriod` ([`core::Config::helloPeriod`](../core/termite-config.h)) | `double` | `1` | s | >= 0 (0: no hello) | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::HelloPeriod` |
| `HelloPhase` ([`core::Config::helloPhase`](../core/termite-config.h)) | `double` | `0.1` | s | >= 0 | implementation choice: as AntHocNet's arm ([#201](https://github.com/swarm-routing/Termite/issues/201)) | `ns3::termite::RoutingProtocol::HelloPhase` |
| `HelloReplyJitter` ([`core::Config::helloReplyJitter`](../core/termite-config.h)) | `double` | `0.01` | s | >= 0 | implementation choice: as AntHocNet's arm ([#201](https://github.com/swarm-routing/Termite/issues/201)) | `ns3::termite::RoutingProtocol::HelloReplyJitter` |
| `SeedPeriod` ([`core::Config::seedPeriod`](../core/termite-config.h)) | `double` | `30` | s | >= 0 (0: no seed) | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::SeedPeriod` |
| `SeedTtl` ([`core::Config::seedTtl`](../core/termite-config.h)) | `uint8` | `4` | hops | 1–255 | [R05] Table 4.1, p. 84 | `ns3::termite::RoutingProtocol::SeedTtl` |
| `HeldCapacity` ([`core::Config::heldCapacity`](../core/termite-config.h)) | `uint32` | `64` | packets | >= 1, <= the deferred queue's `MaxPackets` | implementation choice: the arm's shared queue size, org rule 7 ([#200](https://github.com/swarm-routing/Termite/issues/200)) | `ns3::termite::RoutingProtocol::HeldCapacity` |
| `DuplicateListSize` ([`core::Config::duplicateListSize`](../core/termite-config.h)) | `uint32` | `64` | entries | >= 1 | implementation choice: org rule 7 ([#4](https://github.com/swarm-routing/Termite/issues/4)) | `ns3::termite::RoutingProtocol::DuplicateListSize` |
| `DepositRecordSize` ([`core::Config::depositRecordSize`](../core/termite-config.h)) | `uint32` | `256` | entries | >= 1 | implementation choice: four times the duplicate list, org rule 7 ([#6](https://github.com/swarm-routing/Termite/issues/6)) | `ns3::termite::RoutingProtocol::DepositRecordSize` |
| `TableCapacity` ([`core::Config::tableCapacity`](../core/termite-config.h)) | `uint32` | `4096` | cells | >= 1 | implementation choice: 100 destinations over 40 neighbours, org rule 7 ([#6](https://github.com/swarm-routing/Termite/issues/6)) | `ns3::termite::RoutingProtocol::TableCapacity` |
| `DeterministicMath` ([`core::Config::deterministicMath`](../core/termite-config.h)) | `bool` | `true` | none | true, false | implementation choice: the same bits on every platform ([#259](https://github.com/swarm-routing/Termite/issues/259), TRM-001) | `ns3::termite::RoutingProtocol::DeterministicMath` |

## Changing a default

A default changes in `core/termite-config.h` only, with the source for the new
value, the paired benchmark that shows its effect (golden rule 6), and its row
in `docs/fidelity.md` (golden rule 11; a value that leaves the paper is a
deviation there). Setting an attribute in a run changes nothing in the
repository: a campaign cell carries it in its `args`.
