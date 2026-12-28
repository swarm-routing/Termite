// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// One Termite node: its pheromone table and its decisions for data packets,
// ch. 4 of Roth's dissertation ([R05] §4.2–§4.3) with the maintainer's
// 2026-11-10 decisions recorded in docs/fidelity.md (#4). Written fresh from
// the dissertation and the sheet (golden rule 13).
//
// The router is pure (golden rule 10): randomness comes through IRng, the
// decay tick through ITimerScheduler (swarm-core's ports), and every packet
// decision goes back to the adapter as a RouteDecision carrying the header to
// send. The table is swarm-core's PheromoneTable, keyed (destination,
// neighbour) as [R05] §4.2.1's rows and columns; the next hop is drawn with
// swarm-core's rouletteSelect.
//
// Route discovery (#200), hello and seed (#201) go through IRouterOutput; a
// data packet whose next hop failed is resent through onUndelivered (#202).
#ifndef TERMITE_CORE_ROUTER_H
#define TERMITE_CORE_ROUTER_H

#include "termite-config.h"
#include "termite-packet.h"

#include "swarm-observer.h"
#include "swarm-pheromone-table.h"
#include "swarm-ports.h"
#include "swarm-route-decision.h"
#include "swarm-selection.h"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace termite::core {

using Decision = swarm::core::RouteDecision<PacketHeader>;

/// Bytes one pheromone cell takes in the state size reported to the observer:
/// the (destination, neighbour) key and the double value.
inline constexpr std::uint32_t kStateBytesPerEntry =
    static_cast<std::uint32_t>(2 * sizeof(NodeAddress) + sizeof(double));

/// The IDs this node has forwarded and the neighbour each went to: [R05]
/// §4.3.2's duplicate list, holding forwarded IDs only (maintainer decision
/// 2026-11-10, #4). Bounded, oldest forgotten first (org rule 7).
/// What identifies one packet: (source, destination, message ID). Fidelity
/// Parameters row "RREP message ID" (#200): two requesters can send RREQs
/// with the same ID for the same destination, and their RREPs share the
/// source and the ID; the destination (the requester) tells them apart. For
/// data and RREQs it adds nothing: a packet keeps its destination hop to hop.
struct PacketKey {
    NodeAddress source = kInvalidAddress;
    NodeAddress destination = kInvalidAddress;
    std::uint32_t messageId = 0;
    auto operator<=>(const PacketKey&) const = default;
};

inline PacketKey keyOf(const PacketHeader& h) {
    return {h.source, h.destination, h.messageId};
}

/// The packets this node has deposited for (fidelity "deposited-ID record
/// size"): one deposit per packet per node, overheard ones included. A
/// bounded set, oldest evicted first (org rule 7).
class DepositRecord {
public:
    explicit DepositRecord(std::size_t capacity) : capacity_(capacity < 1 ? 1 : capacity) {}
    /// True when `key` was new (and is now recorded).
    bool record(const PacketKey& key);
    void clear() {
        seen_.clear();
        order_.clear();
    }
    std::size_t size() const { return seen_.size(); }
    std::size_t capacity() const { return capacity_; }

private:
    std::size_t capacity_;
    std::set<PacketKey> seen_;
    std::deque<PacketKey> order_;
};

/// The neighbours each recent packet could not be delivered to (fidelity
/// "ch. 4: resend bound", #202): while a packet is held here, a resend never
/// picks one of them again; an evicted packet's resends are bounded by its TTL.
/// Bounded, oldest packet forgotten first (org rule 7; the duplicate list's
/// size, the same span of recent packets).
class FailedHops {
public:
    explicit FailedHops(std::size_t capacity) : capacity_(capacity < 1 ? 1 : capacity) {}
    /// Records that `key` failed at `neighbor`; returns every neighbour it failed at.
    const std::set<NodeAddress>& add(const PacketKey& key, NodeAddress neighbor);
    void clear() {
        failed_.clear();
        order_.clear();
    }
    std::size_t size() const { return failed_.size(); }

private:
    std::size_t capacity_;
    std::map<PacketKey, std::set<NodeAddress>> failed_;
    std::deque<PacketKey> order_;
};

class ForwardedList {
public:
    using Key = PacketKey;

    explicit ForwardedList(std::size_t capacity) : capacity_(capacity < 1 ? 1 : capacity) {}

    /// Records that `key` went to `nextHop`; a key already held keeps its age
    /// and takes the new next hop (a bounced packet sent on again).
    void record(const Key& key, NodeAddress nextHop);
    void clear() {
        nextHop_.clear();
        order_.clear();
    }
    /// The neighbour `key` was last sent to, or kInvalidAddress if not held.
    NodeAddress nextHopOf(const Key& key) const;
    bool contains(const Key& key) const { return nextHop_.count(key) != 0; }

    std::size_t size() const { return nextHop_.size(); }
    std::size_t capacity() const { return capacity_; }

private:
    std::size_t capacity_;
    std::map<Key, NodeAddress> nextHop_;
    std::deque<Key> order_;  // insertion order, for FIFO eviction
};

/// A RREP's message ID is the answered RREQ's with this bit set (fidelity
/// Parameters row "RREP message ID", repo choice, #200): its source is the
/// requested destination, whose own IDs stay below it.
inline constexpr std::uint32_t kReplyIdBit = 0x80000000U;

/// What route discovery sends besides the decision for the packet in hand
/// (#200). The adapter implements it; every call comes from inside
/// originate(), onReceive() or a timer, in a deterministic order.
class IRouterOutput {
public:
    virtual ~IRouterOutput() = default;
    /// A control packet this node originates, header set: a RREQ, a seed or
    /// a hello reply (Unicast), or a hello (Broadcast, #201).
    virtual void sendControl(const Decision& decision) = 0;
    /// `destination` became known: one decision per held packet, in the order
    /// they were held (Unicast, or Drop when one cannot be sent). Each carries
    /// a header: the one to send, or for a Drop the held one, so a decision
    /// can be matched to its packet by keyOf().
    virtual void release(NodeAddress destination, const std::vector<Decision>& decisions) = 0;
    /// The rreq timeout passed with `destination` still unknown: its `count`
    /// held packets are dropped.
    virtual void discard(NodeAddress destination, std::size_t count) = 0;
};

class Router {
public:
    /// `rng` and `timers` must outlive the router. A timer that fires after
    /// the router is gone does nothing: each callback holds a weak reference
    /// to the router's liveness token, which the destructor releases.
    Router(NodeAddress self, const Config& config, swarm::core::IRng& rng,
           swarm::core::ITimerScheduler& timers);
    ~Router() = default;
    Router(const Router&) = delete;
    Router& operator=(const Router&) = delete;

    /// Reports to `observer` (swarm-core's IRouterObserver); null, the
    /// default, reports nothing. It must outlive the router and only reads:
    /// no decision, draw or table change depends on it (org rule 5).
    void setObserver(swarm::core::IRouterObserver* observer) { observer_ = observer; }

    /// Receives the route-discovery sends (#200). Null, the default: RREQs
    /// are not sent and held packets are released or dropped unseen. It must
    /// outlive the router.
    void setOutput(IRouterOutput* output) { output_ = output; }

    /// Starts the periodic decay (eq. 4.2): one tick every decay period. With
    /// an output port set (setOutput before start), also the hellos of an
    /// empty table and the seed timer (#201).
    void start();

    /// The node went down (#92): forgets everything it learned (the table,
    /// the neighbours, the duplicate, deposit and failure records, the
    /// pending route requests with the headers they hold) and stops every
    /// timer. Sends nothing and does not call the output port: the adapter
    /// drops the held packets itself. The configuration, the ports and the
    /// message-ID counter stay (fidelity "ch. 4: message IDs across a
    /// restart"). start() begins again, with fresh phases.
    ///
    /// The output port and the observer may call reset(), or reset() and then
    /// start(), from inside a call or a timer of this router (a trace that
    /// crashes or restarts the node). When that call or timer ends, the old
    /// state is gone, a timer of the old life may stay in the scheduler but
    /// does nothing, and a start leaves one chain of each timer that acts
    /// (TestResetInsideCallback). It still finishes: the decision a call
    /// returns can be of the old life.
    void reset();

    /// The local transport sends a data packet to `destination`. Unicast with
    /// the header to send; Queue (header set) when the destination is unknown:
    /// the packet is held and a route request runs (#200); Drop when the held
    /// buffer is full; Deliver for this node itself.
    Decision originate(NodeAddress destination);

    /// A frame was received: addressed to this node (header.nextHop == self)
    /// or overheard (promiscuous reception, [R05] §4.2.2, p. 72). Overheard
    /// frames deposit and return None. Addressed data is delivered, forwarded,
    /// held (Queue) or dropped. An addressed RREQ returns the RREQ sent on or
    /// the RREP that answers it; an addressed RREP returns the RREP sent on,
    /// or None at the requester. An addressed seed returns the seed walked
    /// on (None once its TTL is spent). A hello returns None; a broadcast
    /// one schedules this node's reply (#201).
    Decision onReceive(const PacketHeader& header);

    /// A neighbour was lost by communications failure: its row goes at once
    /// ([R05] §4.2.3, p. 73).
    void onLinkLost(NodeAddress neighbor);

    /// A data packet this node sent could not be delivered to its next hop
    /// (fidelity "ch. 4: a packet whose next hop has gone may be resent",
    /// [R05] §4.3.4, #202). `sent` is the header it left with (nextHop the
    /// failed neighbour), `arrival` the link it came in on (kInvalidAddress
    /// at its source). The failed neighbour's row goes (as onLinkLost), then
    /// eq. 4.3 picks another neighbour, never the arrival link nor, while the
    /// failure record holds the packet, one it failed at; the resend costs a
    /// TTL hop. Unicast with the header
    /// to send, or Drop (a dead
    /// end, or the destination no longer known: a resend is not held).
    Decision onUndelivered(const PacketHeader& sent, NodeAddress arrival);

    /// One decay period: eq. 4.2 on every cell, then the removals of §4.2.3.
    /// start() calls it on the timer; public for the adapter and the tests.
    void decay();

    NodeAddress self() const { return self_; }
    const Config& config() const { return config_; }
    const swarm::core::PheromoneTable& table() const { return table_; }
    const std::set<NodeAddress>& neighbors() const { return neighbors_; }
    const ForwardedList& forwarded() const { return forwarded_; }
    /// True when the table holds a column for `destination`.
    bool knows(NodeAddress destination) const;
    /// True while a route request for `destination` is pending.
    bool requesting(NodeAddress destination) const { return pending_.count(destination) != 0; }
    /// Data packets held for unknown destinations, all destinations.
    std::size_t held() const { return heldCount_; }
    /// True when the decision the last originate(), onReceive() or
    /// onUndelivered() returned drops a data packet on its spent TTL
    /// (fidelity "ch. 4: TTL"). The adapter reports that drop as a TTL
    /// expiry, which its error callback cannot say (#6, B1).
    bool droppedOnTtl() const { return droppedOnTtl_; }

private:
    using Key = ForwardedList::Key;

    /// Held by every call and timer that may reach the output port or the
    /// observer; the outermost one applies the reset() and start() they asked
    /// for as it ends.
    class Entry {
    public:
        explicit Entry(Router& router) : router_(router) { ++router_.depth_; }
        ~Entry();
        Entry(const Entry&) = delete;
        Entry& operator=(const Entry&) = delete;

    private:
        Router& router_;
    };
    void applyLifecycle();
    /// What start() and reset() do, once no other call is running.
    void begin();
    void clear();

    /// A pending route request: the data held for its destination (each
    /// header with the link it arrived on) and its timeout.
    struct Request {
        std::vector<std::pair<PacketHeader, NodeAddress>> held;
        std::uint64_t generation = 0;
        swarm::core::TimerHandle timeout = swarm::core::kNoTimer;
    };

    /// Eq. 4.3 towards header.destination, never back on `arrival`. Data for
    /// an unknown destination is held; control for one is dropped.
    Decision forward(PacketHeader header, NodeAddress arrival,
                     const std::set<NodeAddress>* excluded = nullptr);
    /// Holds data for an unknown destination and starts its route request.
    Decision hold(const PacketHeader& header, NodeAddress arrival);
    /// The RREQs of a new request for `destination` (Table 4.1: two walks).
    void request(NodeAddress destination);
    /// A RREQ's random walk: uniform over the neighbours but `arrival`.
    Decision walk(PacketHeader header, NodeAddress arrival);
    /// Answers or walks on an addressed RREQ.
    Decision onRouteRequest(const PacketHeader& header);
    /// The rule decided on 2026-11-10 (#4): the destination itself, or a cell
    /// of its column above the floor.
    bool answers(NodeAddress destination) const;
    /// Releases the held data of every pending destination now known.
    void releaseKnown();
    void onRequestTimeout(NodeAddress destination, std::uint64_t generation);
    /// The next message ID this node originates: the counter's low 31 bits,
    /// so it never carries kReplyIdBit and never collides with a RREP's ID.
    std::uint32_t nextMessageId();
    /// onControlSent for a RREQ or RREP this node sends (docs/observer.md).
    void reportControlSent(PacketType type, bool broadcast = false);
    /// Reports a control packet of this node's own (Unicast or Broadcast, with
    /// its header) and hands it to the output port.
    void send(const Decision& d);
    /// Starts a run of hellos unless one is running (#201): the first after
    /// U[0, helloPhase), then one every hello period while the table is empty.
    void startHello();
    /// One tick of run `run`; a tick of a stopped run does nothing.
    void helloTick(std::uint64_t run);
    /// Ends the current run of hellos, if any: its pending tick is cancelled,
    /// or ignored where the scheduler cannot cancel.
    void stopHello();
    /// The unicast hello that answers `to`'s broadcast hello (#201).
    void replyHello(NodeAddress to);
    /// The seed of this period (#201), and the timer of the next.
    void seed();
    void scheduleSeed(swarm::core::Time delay);
    /// startHello() when the table has emptied and an output port is set.
    void helloIfEmpty();
    Decision receive(const PacketHeader& header);
    /// Reports a data decision (docs/observer.md) and returns it.
    Decision observed(const PacketHeader& header, Decision d);
    /// A table entry that appeared or disappeared.
    struct RouteChange {
        NodeAddress dest;
        NodeAddress neighbor;
        bool added;
    };
    using RouteChanges = std::vector<RouteChange>;
    /// The table writes, each noting an entry that appears or disappears in
    /// `changes`. The caller reports them (onRouteChanged, in this order) once
    /// the table and the neighbours are whole again: a report may call the
    /// router, so none goes out from inside a walk over either.
    void setCell(NodeAddress dest, NodeAddress neighbor, double value, RouteChanges& changes);
    void eraseNeighborCells(NodeAddress neighbor, RouteChanges& changes);
    void eraseColumn(NodeAddress dest, RouteChanges& changes);
    void report(const RouteChanges& changes);
    /// onStateSize when the entry count differs from the last report.
    void reportState();
    /// Eq. 4.1 once per packet per node: P(previousHop, source) += γc.
    /// True when this packet was new here (the deposited-ID record).
    bool depositOnce(const PacketHeader& header);
    bool addNeighbor(NodeAddress neighbor, RouteChanges& changes);
    bool addColumn(NodeAddress destination, RouteChanges& changes);
    void scheduleDecay();

    NodeAddress self_;
    Config config_;
    swarm::core::IRng& rng_;
    swarm::core::ITimerScheduler& timers_;
    swarm::core::PheromoneTable table_;
    std::set<NodeAddress> neighbors_;
    ForwardedList forwarded_;
    DepositRecord deposited_;
    FailedHops failedHops_;
    std::uint32_t nextMessageId_ = 0;
    double retainPerPeriod_;
    swarm::core::IRouterObserver* observer_ = nullptr;
    IRouterOutput* output_ = nullptr;
    std::size_t reportedEntries_ = 0;
    std::map<NodeAddress, Request> pending_;  // ordered: releases run in address order
    std::size_t heldCount_ = 0;
    bool droppedOnTtl_ = false;  // see droppedOnTtl()
    std::uint64_t nextGeneration_ = 0;
    bool started_ = false;        // start() ran
    int depth_ = 0;               // the Entry objects alive
    bool resetPending_ = false;   // reset() was called, not applied yet
    bool startPending_ = false;   // start() was called (after it), not applied yet
    bool helloRunning_ = false;   // a run of hellos is scheduled (#201)
    std::uint64_t helloRun_ = 0;  // the current run's number; ticks of others do nothing
    swarm::core::TimerHandle helloTimer_ = swarm::core::kNoTimer;  // the run's pending tick
    std::vector<swarm::core::WeightedHop> candidates_;  // forward()'s scratch, kept to not allocate
    /// Timer callbacks capture a weak_ptr to it; destroyed with the router and
    /// replaced by reset(), so a timer pending from before finds it expired and
    /// returns (declared last: released first).
    std::shared_ptr<char> alive_ = std::make_shared<char>(0);
};

}  // namespace termite::core

#endif  // TERMITE_CORE_ROUTER_H
