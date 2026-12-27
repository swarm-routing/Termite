# Architecture

How Termite is built: its layers, the ports between them, and which class
does what. For someone about to read or change the code. Where it sits in
the org: [the org's architecture](https://github.com/swarm-routing/.github/blob/main/docs/architecture.md).

[R05] is Roth's 2005 dissertation; the full reference is in
[`references.bib`](references.bib), and each mechanism's long form in
[`fidelity.md`](fidelity.md).

## Layers

```mermaid
flowchart TB
    ns3["ns-3: IPv4, Wi-Fi, the event queue"]
    adapter["ns3/ adapter<br/>RoutingProtocol on SwarmRoutingBase"]
    core["core/<br/>Router, PacketHeader, Config"]
    shared["swarm-core core/<br/>PheromoneTable, rouletteSelect, wire helpers"]

    ns3 -->|"packets, frames, link failures"| adapter
    adapter -->|"headers: originate, onReceive, onUndelivered, onLinkLost"| core
    core -->|"RouteDecision, IRouterOutput, IRouterObserver"| adapter
    adapter -.->|"IRng, ITimerScheduler"| core
    core --> shared
```

- **`core/`** owns the algorithm: the table, every routing decision, the
  timers' meaning and the wire format. It sees headers and addresses, never a
  packet. It includes only the C++ standard library and swarm-core's `core/`
  (golden rules 2 and 10), so it builds and tests with no simulator.
- **`ns3/`** owns the packets. It turns IPv4 packets and frames into calls on
  the router, and the router's decisions into sends, deliveries and drops. It
  holds no protocol constant: each attribute's default is read from
  `core::Config{}`.
- **swarm-core** owns what the org's protocols share: the table, the
  selection, the ports, and the ns-3 base class.

The licences follow the layers: `core/` is `MIT OR GPL-2.0-only`, `ns3/` is
`GPL-2.0-only` ([`LICENSING.md`](../LICENSING.md)).

## Classes and ports

`core::` is `termite::core::`.

| Class or port | File | What it does | Concept |
|---|---|---|---|
| [`core::Router`](https://swarm-routing.github.io/Termite/api/classtermite_1_1core_1_1Router.html) | [`core/termite-router.h`](../core/termite-router.h) | One node: its pheromone table and every decision (`originate`, `onReceive`, `onUndelivered`, `onLinkLost`, `decay`) | [stigmergic routing](https://doi.org/10.1109/glocom.2003.1258772); [[R05]](https://hdl.handle.net/1813/240) §4.2, §4.3 |
| [`core::Config`](https://swarm-routing.github.io/Termite/api/structtermite_1_1core_1_1Config.html) | [`core/termite-config.h`](../core/termite-config.h) | The protocol constants, each with its source | [R05] Table 4.1 |
| [`core::PacketHeader`](https://swarm-routing.github.io/Termite/api/structtermite_1_1core_1_1PacketHeader.html) | [`core/termite-packet.h`](../core/termite-packet.h) | The header every packet carries, its codec (`writePacket`, `encodePacket`, `decodePacket`) and the five packet types | [R05] §4.2.6 |
| [`core::PacketKey`](https://swarm-routing.github.io/Termite/api/structtermite_1_1core_1_1PacketKey.html) | [`core/termite-router.h`](../core/termite-router.h) | What identifies one packet: source, destination, message ID | repo choice (`fidelity.md`, "RREP message ID") |
| [`core::ForwardedList`](https://swarm-routing.github.io/Termite/api/classtermite_1_1core_1_1ForwardedList.html) | [`core/termite-router.h`](../core/termite-router.h) | The bounded list of packets this node forwarded; a copy that comes back is dropped | [R05] §4.3.2 |
| [`core::DepositRecord`](https://swarm-routing.github.io/Termite/api/classtermite_1_1core_1_1DepositRecord.html) | [`core/termite-router.h`](../core/termite-router.h) | The bounded record that makes a packet deposit once per node | repo choice (`fidelity.md`, "deposited-ID record size") |
| [`core::FailedHops`](https://swarm-routing.github.io/Termite/api/classtermite_1_1core_1_1FailedHops.html) | [`core/termite-router.h`](../core/termite-router.h) | The neighbours a packet could not be delivered to, so a resend picks another | [R05] §4.3.4 |
| [`core::IRouterOutput`](https://swarm-routing.github.io/Termite/api/classtermite_1_1core_1_1IRouterOutput.html) | [`core/termite-router.h`](../core/termite-router.h) | **Port out:** control packets to send, held data to release or discard | [R05] §4.2.6 |
| [`ns3::termite::RoutingProtocol`](https://swarm-routing.github.io/Termite/api/classns3_1_1termite_1_1RoutingProtocol.html) | [`ns3/model/termite-routing-protocol.h`](../ns3/model/termite-routing-protocol.h) | The ns-3 adapter: one `core::Router` per node, its decisions carried out; every `core::Config` field an attribute | golden rule 10 |
| [`ns3::termite::TermiteHeader`](https://swarm-routing.github.io/Termite/api/classns3_1_1termite_1_1TermiteHeader.html) | [`ns3/model/termite-header.h`](../ns3/model/termite-header.h) | The core's header as an `ns3::Header`, and the functions that add, read and strip it | golden rule 3 |
| [`ns3::TermiteHelper`](https://swarm-routing.github.io/Termite/api/classns3_1_1TermiteHelper.html) | [`ns3/helper/termite-helper.h`](../ns3/helper/termite-helper.h) | Installs Termite on nodes | swarm-core's `SwarmRoutingHelper` |

From swarm-core:

| Class or port | What Termite uses it for |
|---|---|
| [`swarm::core::PheromoneTable`](https://swarm-routing.github.io/swarm-core/api/classswarm_1_1core_1_1PheromoneTable.html) | the table, keyed (destination, neighbour) |
| [`swarm::core::RouteDecision`](https://swarm-routing.github.io/swarm-core/api/structswarm_1_1core_1_1RouteDecision.html) | what the router returns: an action, a next hop and the header to send |
| [`swarm::core::IRng`](https://swarm-routing.github.io/swarm-core/api/classswarm_1_1core_1_1IRng.html) | **port in:** every random draw; ns-3 gives it a seeded stream |
| [`swarm::core::ITimerScheduler`](https://swarm-routing.github.io/swarm-core/api/classswarm_1_1core_1_1ITimerScheduler.html) | **port in:** decay, hello, seed and request timers; ns-3 schedules them as events |
| [`swarm::core::IRouterObserver`](https://swarm-routing.github.io/swarm-core/api/classswarm_1_1core_1_1IRouterObserver.html) | **port out:** what the router reports, read-only ([observer.md](observer.md)) |
| [`ns3::SwarmRoutingBase`](https://swarm-routing.github.io/swarm-adapter-ns3/api/classns3_1_1SwarmRoutingBase.html) | the base of the adapter: control sockets, the deferred queue, link monitors |

## Data flow

One data packet from its source over a relay, with a route already known:

```mermaid
sequenceDiagram
    participant App as Transport (UDP)
    participant SA as RoutingProtocol (source)
    participant SR as core::Router (source)
    participant RA as RoutingProtocol (relay)
    participant RR as core::Router (relay)
    App->>SA: packet, over the loopback device
    SA->>SR: originate(destination)
    SR-->>SA: Unicast, next hop, header
    SA->>RA: packet with the header
    RA->>RR: onReceive(header)
    Note over RR: deposit (eq. 4.1), then draw (eq. 4.3)
    RR-->>RA: Unicast, next hop, new header
    RA->>RA: replace the header, send on
```

`RouteOutput` runs before the transport header is on, so the adapter sends a
packet it originates through the loopback device to `RouteInput`, where the
header can be placed. What `onReceive` returns decides the rest:

| Decision | The adapter |
|---|---|
| `Unicast` | sends the packet on with the core's new header |
| `Deliver` | takes the header off and hands the packet to the local transport |
| `Queue` | holds the packet in the base's deferred queue; the core has started a route request |
| `Drop` | drops it through ns-3's error callback |
| `None` | does nothing: the frame was overheard, or control ends here |

**Unknown destination.** `originate` or `onReceive` returns `Queue` and the
core sends its route requests through `IRouterOutput::sendControl`. As soon as
any packet from the destination is heard, `IRouterOutput::release` gives each
held packet its header; at the request timeout `IRouterOutput::discard` drops
them.

**Overheard frames.** The adapter also reads frames addressed to other nodes
and hands their headers to `onReceive`, which deposits and returns `None`.

**Failed next hop.** The MAC reports it: `onLinkLost` removes the neighbour's
row, and `onUndelivered` picks another neighbour for the packet, or drops it.

**Timers.** `Router::start` runs the decay every period, hellos while the table
is empty, and one seed per seed period.

**Node down and up.** A shutdown or a crash calls `Router::reset`, which
forgets what the node learned and sends nothing; a start calls `Router::start`
again, as on a fresh node.

**A datagram above the MTU.** The source cuts it into IPv4 fragments before the
header goes on, and each fragment is a packet of its own to the core
(`fidelity.md`, "ch. 4: a datagram above the MTU").

## Wire format

One fixed header of 23 bytes (`kPacketWireSize`), little-endian, the same for
data and control ([`core/termite-packet.h`](../core/termite-packet.h)):

| Bytes | Field |
|---|---|
| 0 | wire version, `kPacketWireVersion` (1) |
| 1 | type: 1 data, 2 hello, 3 seed, 4 RREQ, 5 RREP |
| 2–5 | source |
| 6–9 | destination |
| 10–13 | previous hop |
| 14–17 | next hop |
| 18–21 | message ID |
| 22 | TTL |

On a data packet it rides right after the UDP header, or in front of any other
transport header, and at the front of the IPv4 payload in a fragment that is
not the first; a control packet is the header alone, as the UDP payload on
port 5542. `decodePacket` refuses a wrong version, an unknown type, a short
buffer and trailing bytes. A changed field or unit bumps the version byte
(golden rule 3).

## Decisions

The protocol's design decisions are not ADRs: each is a row of
[`fidelity.md`](fidelity.md), marked as written, a reading, a `repo choice` or a
deviation, with the issue that decided it. The ADRs so far:

- [0001](adr/0001-record-architecture-decisions.md): record architecture decisions.
