# What the core reports to swarm-core's router observer

Added by swarm-routing/Termite#41 (closed 2026-11-11; the swarm-core side is
swarm-routing/ns3-swarm-core#42 and swarm-routing/ns3-swarm-core#44). The
`Router` takes an optional `swarm::core::IRouterObserver*`
(`Router::setObserver`; null, the default, is one pointer check per event). An
observer only reads: no decision, random draw or table change depends on it
(org rule 5; `TestObserverIsReadOnly` runs the same seed with and without one
and compares the traces).

## Events

| Callback | When | Notes |
|----------|------|-------|
| `onControlReceived(kind, bytes)` | `onReceive` is handed a non-data packet (hello, seed, RREQ, RREP), addressed or overheard | `kind` is the wire type byte, `bytes` is `kPacketWireSize` (23) |
| `onControlSent(kind, broadcast, bytes)` | a control packet this node sends: each RREQ a new route request originates, a RREQ walked on, the RREP that answers a RREQ, a RREP routed on (#200); a hello of an empty table, a hello reply, each seed hop it originates or walks on (#201) | `kind` is the wire type byte (2 hello, 3 seed, 4 RREQ, 5 RREP), `broadcast` true for a hello of an empty table (a link broadcast) and false for the rest (each goes to one neighbour), `bytes` `kPacketWireSize`. Termite has no control ants |
| `onRouteChanged(dest, nextHop, added)` | a pheromone cell `(dest, neighbour)` appears (new neighbour's row, new column, first deposit) or disappears (decay to the floor, lost link) | a deposit on an existing cell, and decay of a live cell, are not route changes |
| `onDataDecision(dest, action)` | each data packet originated or received: Unicast (forwarded), Queue (held for a route request), Drop, Deliver; and each held packet again when it is released (Unicast or Drop); and a data packet its next hop could not receive, again when it is resent or dropped (`onUndelivered`, #202). A held packet dropped at the rreq timeout is reported to the output port (`IRouterOutput::discard`), not here | an overheard frame (`None`) and control packets are not data decisions |
| `onStateSize(entries, bytes)` | after `onReceive`, `decay` and `onLinkLost`, when the cell count changed | `bytes = entries * kStateBytesPerEntry` (16: two addresses and a double) |

## Calling the router from a report

A sink must not call the router from inside a report: an observer only reads.
One that needs to send or deliver a packet, or to take a link down, schedules
it instead. The exception is the node's lifecycle: a sink may call `Shutdown`,
`Crash` and `Start` directly (`Router::reset` and `Router::start` in the core).
They take effect when the call that reported ends. The router then sends no
more control (`IRouterOutput::sendControl`), but a data decision it still hands
out can be of the old life: one that `onReceive`, `originate` or
`onUndelivered` returns, or those for held packets that come through
`IRouterOutput::release`. A host that uses the core directly must drop them.
The ns-3 adapter does, so there a packet reported in that call is not sent,
also when the node is up again at once (`DownFromSinkTestCase` in the ns-3
suite, for each of the five trace sources).

If a sink makes another call anyway, memory and the table stay sound. A report
goes out only after the change it describes is complete: the router finishes
writing the table and the neighbour set, then sends the `onRouteChanged`
events, in the order of the changes. No report leaves from inside a walk over
the router's own state (#368; `TestReportReentry`, and at random from every
report and output call `TestReportReentryRandom`). Two things do not hold then
(#370):

- The events of nested changes are not an ordered record. The nested call's
  events come before the rest of the outer batch, so the last event about a
  cell can say the opposite of what the table holds.
- The decision a call returns can be out of date. If the nested call makes the
  router release the packet that `originate` or `onReceive` is holding,
  `release` comes first and the call still returns Queue. The ns-3 adapter then
  defers a packet the core no longer holds.

## How the pheromone is counted

Termite's state rides inside **data** packets: the header of a data packet
(`kPacketWireSize` bytes) is data overhead, never reported as control, so a
Termite run shows no control traffic except the hello/seed/RREQ/RREP packets
of later slices. The cost readers compare to other arms is therefore the data
header's constant size, known from `kPacketWireSize`, not a counter.

## Kind names

`kPacketKindNames` (`termite-packet.h`) names the type bytes (`DATA`, `HELLO`,
`SEED`, `RREQ`, `RREP`). The ns-3 adapter registers the table itself (next
section), so a scenario does not call `SwarmRoutingHelper::SetKindNames` for
Termite; a table set through it later replaces this one.

## The ns-3 half

The adapter (`ns3/model/termite-routing-protocol.cc`) does two things and adds
no observer code of its own:

- `RoutingProtocol::GetTypeId()` registers the kind names once, with the
  TypeId: `SwarmRoutingBase::SetKindNames(tid, core::kPacketKindNames)`.
- `DoInitialize()` hands the core swarm-core's observer:
  `m_router->setObserver(&Observer())`.

From there the events above reach swarm-core's `SwarmRoutingBase`
(`model/swarm-routing-base.h` in swarm-routing/ns3-swarm-core): its trace
sources `ControlTx`, `ControlRx`, `RouteChanged`, `DataDecision` and
`StateSize`, the per-node counters of `GetRouterStats()`, and
`SwarmRoutingHelper::CollectStats` over a set of nodes.

What a trace sink may expect when it calls `Start`, `Shutdown` or `Crash` on a
node itself, and why it should schedule the call instead, is the adapter's rule:
[swarm-adapter-ns3, `docs/adopters.md`](https://github.com/swarm-routing/swarm-adapter-ns3/blob/main/docs/adopters.md).

`ObserverTestCase` in `ns3/test/termite-test-suite.cc` (`test.py -s termite`)
covers it on a four-node diamond: `RouteChanged`, `DataDecision` and
`StateSize` fire, no control event fires (a data header is not control),
`GetKindName(GetTypeId(), 4)` is `RREQ`, and the run with the sources
connected has the same trace and the same delivery as the run without them.
