// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// Termite's data path: deposit (eq. 4.1), promiscuous reception, the
// forwarded-ID duplicate list, forwarding (eq. 4.3), the dead end and
// periodic decay (eq. 4.2). Each rule names its docs/fidelity.md row.
#include "termite-router.h"

#include "swarm-det-math.h"
#include "swarm-selection.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace termite::core {

using swarm::core::RouteAction;

bool DepositRecord::record(const PacketKey& key) {
    if (seen_.count(key) != 0) return false;
    if (seen_.size() >= capacity_) {
        seen_.erase(order_.front());
        order_.pop_front();
    }
    seen_.insert(key);
    order_.push_back(key);
    return true;
}

void ForwardedList::record(const Key& key, NodeAddress nextHop) {
    auto it = nextHop_.find(key);
    if (it != nextHop_.end()) {
        it->second = nextHop;
        return;
    }
    if (nextHop_.size() >= capacity_) {
        nextHop_.erase(order_.front());
        order_.pop_front();
    }
    nextHop_.emplace(key, nextHop);
    order_.push_back(key);
}

NodeAddress ForwardedList::nextHopOf(const Key& key) const {
    auto it = nextHop_.find(key);
    return it == nextHop_.end() ? kInvalidAddress : it->second;
}

Router::Router(NodeAddress self, const Config& config, swarm::core::IRng& rng,
               swarm::core::ITimerScheduler& timers)
    : self_(self), config_(config), rng_(rng), timers_(timers), table_(config.tableCapacity),
      forwarded_(config.duplicateListSize), deposited_(config.depositRecordSize),
      failedHops_(config.duplicateListSize),
      retainPerPeriod_(config.deterministicMath ? swarm::core::det::exp(-config.decayRate)
                                                : std::exp(-config.decayRate)) {}

Router::Entry::~Entry() {
    if (router_.depth_ == 1) router_.applyLifecycle();
    --router_.depth_;
}

void Router::applyLifecycle() {
    // A loop: clearing the table reports to the observer, which may reset or
    // start the router again.
    while (resetPending_ || startPending_) {
        if (std::exchange(resetPending_, false)) {
            clear();
        } else {
            startPending_ = false;
            begin();
        }
    }
}

void Router::start() {
    const Entry entry(*this);
    startPending_ = true;
}

void Router::reset() {
    const Entry entry(*this);
    resetPending_ = true;
    startPending_ = false;  // one asked for before this reset is void
}

void Router::begin() {
    if (started_) return;  // one chain of each timer
    started_ = true;
    scheduleDecay();
    // Without an output port nothing could carry a hello or a seed: no
    // timer, no draw.
    if (!output_) return;
    startHello();
    // Fidelity "ch. 4: seed start phase" (repo choice, #201): U[0, period).
    if (config_.seedPeriod > 0.0) scheduleSeed(rng_.uniform() * config_.seedPeriod);
}

void Router::clear() {
    // Every pending callback holds the old token, so none acts, whether or
    // not the scheduler can cancel; the cancellable ones leave its queue too.
    alive_ = std::make_shared<char>(0);
    stopHello();
    for (const auto& [destination, request] : pending_)
        timers_.cancel(request.timeout);
    pending_.clear();
    heldCount_ = 0;
    RouteChanges changes;
    for (NodeAddress d : table_.destinations())
        eraseColumn(d, changes);
    neighbors_.clear();
    forwarded_.clear();
    deposited_.clear();
    failedHops_.clear();
    droppedOnTtl_ = false;
    started_ = false;
    report(changes);
    reportState();
}

void Router::startHello() {
    // Fidelity "ch. 4: hello": hellos while the table is empty; "first hello
    // phase" (repo choice, #201): the first of a run after U[0, helloPhase).
    if (helloRunning_ || !(config_.helloPeriod > 0.0)) return;
    helloRunning_ = true;
    const std::uint64_t run = ++helloRun_;
    helloTimer_ = timers_.scheduleCancellable(rng_.uniform() * config_.helloPhase,
                                              [this, alive = std::weak_ptr<char>(alive_), run] {
                                                  if (alive.expired())
                                                      return;  // the router is gone
                                                  const Entry entry(*this);
                                                  helloTick(run);
                                              });
}

void Router::stopHello() {
    // Where the scheduler does not cancel, a pending tick of the stopped run
    // finds another run number and does nothing, so a restart never leaves two
    // chains (CodeRabbit on #250).
    if (!helloRunning_) return;
    helloRunning_ = false;
    ++helloRun_;
    timers_.cancel(helloTimer_);
    helloTimer_ = swarm::core::kNoTimer;
}

void Router::helloTick(std::uint64_t run) {
    if (run != helloRun_) return;  // a run that stopped
    helloTimer_ = swarm::core::kNoTimer;
    // Fidelity "ch. 4: hello": the run stops once the table is not empty,
    // whatever made it so; it restarts when the table empties (helloIfEmpty).
    if (!table_.empty()) {
        stopHello();
        return;
    }
    // A link broadcast with no destination (reading, #201): source and
    // previous hop this node, TTL 1.
    PacketHeader hello;
    hello.type = PacketType::Hello;
    hello.source = self_;
    hello.previousHop = self_;
    hello.messageId = nextMessageId();
    hello.ttl = 1;
    send(Decision::broadcast(hello));
    helloTimer_ = timers_.scheduleCancellable(config_.helloPeriod,
                                              [this, alive = std::weak_ptr<char>(alive_), run] {
                                                  if (alive.expired()) return;
                                                  const Entry entry(*this);
                                                  helloTick(run);
                                              });
}

void Router::helloIfEmpty() {
    if (started_ && output_ && table_.empty()) startHello();
}

void Router::replyHello(NodeAddress to) {
    // Fidelity "ch. 4: hello" and "hello reply delay or jitter" (repo
    // choice, #201): a unicast hello back to the sender, U[0, jitter) later.
    timers_.schedule(rng_.uniform() * config_.helloReplyJitter,
                     [this, alive = std::weak_ptr<char>(alive_), to] {
                         if (alive.expired() || !output_) return;
                         const Entry entry(*this);
                         PacketHeader reply;
                         reply.type = PacketType::Hello;
                         reply.source = self_;
                         reply.destination = to;
                         reply.previousHop = self_;
                         reply.nextHop = to;
                         reply.messageId = nextMessageId();
                         reply.ttl = 1;
                         send(Decision::unicast(to, reply));
                     });
}

void Router::scheduleSeed(swarm::core::Time delay) {
    timers_.schedule(delay, [this, alive = std::weak_ptr<char>(alive_)] {
        if (alive.expired()) return;
        const Entry entry(*this);
        seed();
        scheduleSeed(config_.seedPeriod);
    });
}

void Router::seed() {
    // Fidelity "ch. 4: seed": one random walk per seed period ("seeds per
    // period", repo choice, #201) advertising this node, TTL 4 (Table 4.1).
    // With no neighbour none can leave: no ID, no draw.
    if (neighbors_.empty() || !output_) return;
    PacketHeader s;
    s.type = PacketType::Seed;
    s.source = self_;
    s.previousHop = self_;
    s.messageId = nextMessageId();
    s.ttl = config_.seedTtl;
    const Decision d = walk(s, kInvalidAddress);
    if (d.action != RouteAction::Unicast) return;
    send(d);
}

void Router::scheduleDecay() {
    if (!(config_.decayPeriod > 0.0)) return;
    timers_.schedule(config_.decayPeriod, [this, alive = std::weak_ptr<char>(alive_)] {
        if (alive.expired()) return;  // the router is gone
        const Entry entry(*this);
        decay();
        scheduleDecay();
    });
}

std::uint32_t Router::nextMessageId() {
    return nextMessageId_++ & ~kReplyIdBit;
}

bool Router::knows(NodeAddress destination) const {
    return !table_.row(destination).empty();
}

Decision Router::originate(NodeAddress destination) {
    const Entry entry(*this);
    droppedOnTtl_ = false;
    PacketHeader header;
    header.destination = destination;
    if (destination == self_) return observed(header, Decision::deliver());
    if (destination == kInvalidAddress) return observed(header, Decision::drop());
    header.source = self_;
    header.destination = destination;
    header.previousHop = self_;
    header.messageId = nextMessageId();
    header.ttl = config_.dataTtl;
    // Fidelity "ch. 4: no next hop although the destination is known": the
    // source records its own packet as forwarded, so a bounce back to it is
    // the exempt return, not a duplicate.
    return observed(header, forward(header, kInvalidAddress));
}

Decision Router::onReceive(const PacketHeader& header) {
    const Entry entry(*this);
    // A control packet is reported as received (its encoded size) once the
    // router is handed it; a data packet's header is data overhead.
    if (observer_ && header.type != PacketType::Data)
        observer_->onControlReceived(static_cast<std::uint8_t>(header.type), kPacketWireSize);
    droppedOnTtl_ = false;
    Decision d = receive(header);
    reportState();
    // Fidelity "ch. 4: hello": a packet heard filled the table, so the run of
    // hellos stops now, and a later emptying starts a fresh one.
    if (!table_.empty()) stopHello();
    if (header.type == PacketType::Data) return observed(header, d);
    // A RREQ walked on, a RREP that answers one, or a RREP routed on.
    if (d.action == RouteAction::Unicast && d.message) reportControlSent(d.message->type);
    return d;
}

Decision Router::observed(const PacketHeader& header, Decision d) {
    if (observer_ && d.action != RouteAction::None)
        observer_->onDataDecision(header.destination, d.action);
    return d;
}

Decision Router::receive(const PacketHeader& header) {
    const NodeAddress from = header.previousHop;
    // A frame naming no previous hop or source, or a data, RREQ or RREP
    // naming no destination, describes no real node: it deposits nothing and
    // goes nowhere. A hello or a seed has no destination (reading, #201).
    const bool needsDestination =
        header.type != PacketType::Hello && header.type != PacketType::Seed;
    if (from == self_ || from == kInvalidAddress || header.source == kInvalidAddress ||
        (needsDestination && header.destination == kInvalidAddress))
        return Decision::drop();
    const bool addressed = header.nextHop == self_;
    const Key key = keyOf(header);

    // Fidelity "ch. 4: duplicate list": a copy whose ID this node has
    // forwarded is dropped without touching the table, overheard or not
    // (§4.3.9's misleading gradient). Exempt, with the bounce on: data coming
    // back from the neighbour it was forwarded to (#4, 2026-11-10).
    if (forwarded_.contains(key)) {
        if (config_.deadEndBounce && addressed && header.type == PacketType::Data &&
            forwarded_.nextHopOf(key) == from) {
            // Fidelity "ch. 4: no next hop although the destination is known":
            // the bounce lowers P(B, d) for the dead-end neighbour B. Ch. 4
            // gives no amount (eq. 4.1 only adds); repo choice (#6): the cell
            // drops to the floor, the least pheromone a known cell can hold.
            if (table_.contains(header.destination, from))
                table_.set(header.destination, from, config_.pheromoneFloor);
            return forward(header, from);
        }
        return addressed ? Decision::drop() : Decision::none();
    }

    // Fidelity "ch. 4: pheromone on every packet" and "promiscuous reception":
    // every packet type deposits, at every node that hears it, once.
    const bool fresh = depositOnce(header);
    // Fidelity "ch. 4: unknown destination": a pending destination this
    // packet made known releases its held data, received or overheard.
    releaseKnown();
    if (header.type == PacketType::Hello) {
        // Fidelity "ch. 4: hello": every node hearing a broadcast hello
        // replies, once per hello; a reply (unicast) is never answered.
        if (header.nextHop == kInvalidAddress && fresh && output_) replyHello(header.source);
        return Decision::none();
    }
    if (!addressed) return Decision::none();
    switch (header.type) {
    case PacketType::Data:
        if (header.destination == self_) return Decision::deliver();
        return forward(header, from);
    case PacketType::RouteRequest:
        return onRouteRequest(header);
    case PacketType::RouteReply:
        // Fidelity "ch. 4: route reply": consumed at the requester (its
        // deposit made the destination known), routed on elsewhere.
        if (header.destination == self_) return Decision::none();
        return forward(header, from);
    case PacketType::Seed:
        // Fidelity "ch. 4: seed": walked on as a RREQ is, until its TTL is
        // spent; its deposit above is the advertisement.
        if (header.ttl == 0) return Decision::none();
        return walk(header, from);
    default:
        return Decision::none();
    }
}

Decision Router::onRouteRequest(const PacketHeader& header) {
    // Fidelity "ch. 4: which node answers a RREQ" (decided 2026-11-10, #4):
    // the node it is addressed to, if it is the destination or holds a cell
    // of the destination's column above the floor.
    if (header.destination == self_ || answers(header.destination)) {
        // Fidelity "ch. 4: route reply": it appears to come from the requested
        // destination and goes to the requester; its ID is the RREQ's with
        // the top bit set (Parameters row "RREP message ID", #200).
        PacketHeader reply;
        reply.type = PacketType::RouteReply;
        reply.source = header.destination;
        reply.destination = header.source;
        reply.previousHop = self_;
        reply.messageId = header.messageId | kReplyIdBit;
        reply.ttl = config_.rrepTtl;
        return forward(reply, kInvalidAddress);
    }
    return walk(header, header.previousHop);
}

bool Router::answers(NodeAddress destination) const {
    const auto column = table_.row(destination);
    return std::any_of(column.begin(), column.end(),
                       [this](const auto& e) { return e.value > config_.pheromoneFloor; });
}

Decision Router::walk(PacketHeader header, NodeAddress arrival) {
    // Fidelity "ch. 4: route request": a uniform random walk, never back on
    // the arrival link, pheromone disregarded; one that cannot be forwarded
    // is dropped. One draw per hop, none for a single candidate.
    if (header.ttl == 0) return Decision::drop();
    std::vector<NodeAddress> candidates;
    for (NodeAddress n : neighbors_)
        if (n != arrival) candidates.push_back(n);
    if (candidates.empty()) return Decision::drop();
    const NodeAddress next = candidates.size() == 1
                                 ? candidates.front()
                                 : candidates[static_cast<std::size_t>(
                                       rng_.uniformInt(static_cast<int>(candidates.size())))];
    forwarded_.record(keyOf(header), next);
    header.previousHop = self_;
    header.nextHop = next;
    header.ttl = static_cast<std::uint8_t>(header.ttl - 1);
    return Decision::unicast(next, header);
}

Decision Router::hold(const PacketHeader& header, NodeAddress arrival) {
    // Fidelity "ch. 4: pending-packet buffer capacity" (repo choice, #200):
    // a packet that finds the buffer full is dropped.
    if (heldCount_ >= config_.heldCapacity) return Decision::drop();
    const bool fresh = pending_.count(header.destination) == 0;
    pending_[header.destination].held.emplace_back(header, arrival);
    ++heldCount_;
    // Fidelity "ch. 4: concurrent route requests per destination" (repo
    // choice, #200): one at a time; later data joins the held set.
    if (fresh) request(header.destination);
    return {RouteAction::Queue, header.destination, header};
}

void Router::request(NodeAddress destination) {
    Request& r = pending_[destination];
    r.generation = ++nextGeneration_;
    const std::uint64_t generation = r.generation;
    r.timeout = timers_.scheduleCancellable(
        config_.rreqTimeout, [this, alive = std::weak_ptr<char>(alive_), destination, generation] {
            if (alive.expired()) return;  // the router is gone
            const Entry entry(*this);
            onRequestTimeout(destination, generation);
        });
    // Fidelity "ch. 4: RREQs per route request" (Table 4.1): independent walks.
    // With no neighbour none can leave (a RREQ that cannot be forwarded is
    // dropped), so none takes an ID; the request still times out. Without an
    // output port nothing could carry one either: no walk, no draw.
    if (neighbors_.empty() || !output_) return;
    for (std::size_t i = 0; i < config_.rreqsPerRequest; ++i) {
        if (resetPending_) return;  // the last send took the node down
        PacketHeader rreq;
        rreq.type = PacketType::RouteRequest;
        rreq.source = self_;
        rreq.destination = destination;
        rreq.previousHop = self_;
        rreq.messageId = nextMessageId();
        rreq.ttl = config_.rreqTtl;
        const Decision d = walk(rreq, kInvalidAddress);
        if (d.action != RouteAction::Unicast) continue;
        send(d);
    }
}

void Router::releaseKnown() {
    // Collected first: forwarding a released packet changes no column, but
    // the map must not change under the loop.
    std::vector<NodeAddress> known;
    for (const auto& [destination, request] : pending_)
        if (knows(destination)) known.push_back(destination);
    for (NodeAddress destination : known) {
        if (resetPending_) return;  // the last release took the node down
        // A report or a release below may call the router again, and that call
        // may have released this destination already, or lost it.
        auto it = pending_.find(destination);
        if (it == pending_.end() || !knows(destination)) continue;
        const auto held = std::move(it->second.held);
        timers_.cancel(it->second.timeout);
        pending_.erase(it);
        heldCount_ -= held.size();
        std::vector<Decision> decisions;
        for (const auto& [header, arrival] : held) {
            Decision d = forward(header, arrival);
            // A dropped one keeps the held header, so the adapter can tell
            // which held copy each decision is for (CodeRabbit on #248).
            if (!d.message) d.message = header;
            decisions.push_back(d);
        }
        for (std::size_t i = 0; i < held.size(); ++i)
            observed(held[i].first, decisions[i]);
        if (output_) output_->release(destination, decisions);
    }
}

void Router::onRequestTimeout(NodeAddress destination, std::uint64_t generation) {
    auto it = pending_.find(destination);
    if (it == pending_.end() || it->second.generation != generation) return;
    // Fidelity "ch. 4: unknown destination": no reply within the rreq
    // timeout, and the held data is dropped; no retry ("RREQ retries", 0).
    const std::size_t count = it->second.held.size();
    heldCount_ -= count;
    pending_.erase(it);
    if (output_) output_->discard(destination, count);
}

void Router::reportControlSent(PacketType type, bool broadcast) {
    if (observer_)
        observer_->onControlSent(static_cast<std::uint8_t>(type), broadcast, kPacketWireSize);
}

void Router::send(const Decision& d) {
    if (!d.message) return;
    reportControlSent(d.message->type, d.action == RouteAction::Broadcast);
    // The report may have taken the node down (reset): then nothing leaves,
    // also when it is up again already (#370).
    if (output_ && !resetPending_) output_->sendControl(d);
}

Decision Router::forward(PacketHeader header, NodeAddress arrival,
                         const std::set<NodeAddress>* excluded) {
    const auto skip = [&](NodeAddress n) {
        return n == arrival || (excluded && excluded->count(n) != 0);
    };
    // Fidelity "ch. 4: TTL": the packet may travel no further. A data packet
    // dropped here is reported as a TTL drop (droppedOnTtl, #6 B1).
    if (header.ttl == 0) {
        droppedOnTtl_ = header.type == PacketType::Data;
        return Decision::drop();
    }
    // Fidelity "ch. 4: unknown destination": data is held for a route
    // request; control is not held (route reply row, repo choice, #200).
    if (!knows(header.destination))
        return header.type == PacketType::Data ? hold(header, arrival) : Decision::drop();

    // Fidelity "ch. 4: forwarding", eq. 4.3: P(n) ∝ (P(n, d) + K)^F over the
    // neighbours except the arrival link r. Weights are taken relative to the
    // best candidate, the same distribution without overflow at a large F.
    // No allocation per packet: a view of the table's row (nothing below
    // changes the table) and the router's own scratch (#43).
    const auto entries = table_.row(header.destination);
    double best = 0.0;
    for (const auto& e : entries) {
        if (!skip(e.neighbor)) best = std::max(best, e.value + config_.threshold);
    }
    candidates_.clear();
    for (const auto& e : entries) {
        if (skip(e.neighbor)) continue;
        const double ratio = (e.value + config_.threshold) / best;
        candidates_.push_back({e.neighbor, config_.deterministicMath
                                               ? swarm::core::det::pow(ratio, config_.sensitivity)
                                               : std::pow(ratio, config_.sensitivity)});
    }
    NodeAddress next = kInvalidAddress;
    if (candidates_.empty()) {
        // Fidelity "ch. 4: no next hop although the destination is known":
        // the only neighbour is the arrival link. Dropped ([RW03] §2;
        // maintainer decision 2026-11-24, #6), or, with the default-off
        // bounce, sent back on it (#4, 2026-11-10); the TTL bounds the loop.
        if (!config_.deadEndBounce || header.type != PacketType::Data) return Decision::drop();
        if (excluded && excluded->count(arrival) != 0) return Decision::drop();
        next = arrival;
    } else {
        next = swarm::core::rouletteSelect(candidates_, rng_);
    }
    if (next == kInvalidAddress) return Decision::drop();

    forwarded_.record(keyOf(header), next);
    header.previousHop = self_;
    header.nextHop = next;
    header.ttl = static_cast<std::uint8_t>(header.ttl - 1);
    return Decision::unicast(next, header);
}

bool Router::depositOnce(const PacketHeader& header) {
    // One deposit per packet per node (#4, 2026-11-10): the record holds the
    // IDs deposited for, overheard ones included (fidelity "deposited-ID
    // record size").
    if (!deposited_.record(keyOf(header))) return false;
    RouteChanges changes;
    // The table never holds a column for this node itself (§4.2.1).
    if (addNeighbor(header.previousHop, changes) && header.source != self_ &&
        addColumn(header.source, changes)) {
        // Eq. 4.1 with the ceiling of §4.2.4.
        const double value = table_.get(header.source, header.previousHop) + config_.deposit;
        setCell(header.source, header.previousHop, std::min(value, config_.pheromoneCeiling),
                changes);
    }
    report(changes);
    return true;
}

bool Router::addNeighbor(NodeAddress neighbor, RouteChanges& changes) {
    if (neighbor == self_ || neighbor == kInvalidAddress) return false;
    if (neighbors_.count(neighbor) != 0) return true;
    // Fidelity "ch. 4: bounds": a new neighbour adds a row (a cell in every
    // known column) and, unless it is already a destination, a column, all at
    // the initial pheromone. Refused whole when the table cannot hold it.
    const auto destinations = table_.destinations();
    const bool newColumn =
        std::find(destinations.begin(), destinations.end(), neighbor) == destinations.end();
    const std::size_t needed = destinations.size() + (newColumn ? neighbors_.size() + 1 : 0);
    if (table_.size() + needed > table_.capacity()) return false;
    neighbors_.insert(neighbor);
    for (NodeAddress d : destinations)
        setCell(d, neighbor, config_.initialPheromone, changes);
    if (newColumn) {
        for (NodeAddress n : neighbors_)
            setCell(neighbor, n, config_.initialPheromone, changes);
    }
    return true;
}

bool Router::addColumn(NodeAddress destination, RouteChanges& changes) {
    if (destination == self_) return false;
    if (knows(destination)) return true;
    if (table_.size() + neighbors_.size() > table_.capacity()) return false;
    for (NodeAddress n : neighbors_)
        setCell(destination, n, config_.initialPheromone, changes);
    return true;
}

void Router::decay() {
    const Entry entry(*this);
    const double floor = config_.pheromoneFloor;
    // One pass over the table (#42): it ages every cell and notes which rows
    // (neighbours) and columns (destinations) still hold one above the floor.
    const std::vector<NodeAddress> rows(neighbors_.begin(), neighbors_.end());
    std::vector<bool> rowHolds(rows.size(), false);
    std::vector<NodeAddress> decayedColumns;
    for (NodeAddress d : table_.destinations()) {
        bool columnHolds = false;
        std::size_t r = 0;  // rows and the column's cells both ascend by neighbour
        for (const auto& e : table_.row(d)) {
            // Fidelity "ch. 4: periodic decay", eq. 4.2, clamped at the floor
            // (§4.2.4). An existing cell: no add, so the view stays valid.
            const double value = std::max(e.value * retainPerPeriod_, floor);
            table_.set(d, e.neighbor, value);
            if (value <= floor) continue;
            columnHolds = true;
            while (r < rows.size() && rows[r] < e.neighbor)
                ++r;
            if (r < rows.size() && rows[r] == e.neighbor) rowHolds[r] = true;
        }
        if (!columnHolds) decayedColumns.push_back(d);
    }
    // Fidelity "ch. 4: a destination column is removed ...": a row all at the
    // floor removes the neighbour; a column all at the floor goes, but a
    // neighbour's column only once its row has gone too. Removing the rows
    // takes only cells at the floor, so no column's verdict changes.
    RouteChanges changes;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        if (rowHolds[r]) continue;
        eraseNeighborCells(rows[r], changes);
        neighbors_.erase(rows[r]);
    }
    for (NodeAddress d : decayedColumns) {
        if (neighbors_.count(d) == 0) eraseColumn(d, changes);
    }
    report(changes);
    reportState();
    helloIfEmpty();
}

void Router::onLinkLost(NodeAddress neighbor) {
    const Entry entry(*this);
    // Fidelity "ch. 4: a neighbour lost by communications failure".
    RouteChanges changes;
    if (neighbors_.erase(neighbor) != 0) eraseNeighborCells(neighbor, changes);
    report(changes);
    reportState();
    helloIfEmpty();
}

Decision Router::onUndelivered(const PacketHeader& sent, NodeAddress arrival) {
    const Entry entry(*this);
    // Fidelity "ch. 4: a packet whose next hop has gone may be resent"
    // ([R05] §4.3.4, p. 79). Only data this node sent: anything else has
    // nothing to resend.
    droppedOnTtl_ = false;
    if (sent.type != PacketType::Data || sent.previousHop != self_ ||
        sent.nextHop == kInvalidAddress)
        return Decision::drop();
    // §4.2.3: the neighbour that cannot be reached loses its row at once.
    onLinkLost(sent.nextHop);
    // Fidelity "ch. 4: TTL on a resend" (repo choice, #202): a resend costs a
    // TTL hop like any send, so the data TTL bounds a packet's resends even
    // when the failure record below has forgotten it (CodeRabbit on #253).
    const PacketHeader& again = sent;
    // Fidelity "ch. 4: resend bound" (repo choice, #202): the neighbours that
    // failed for this packet are recorded and, while the capped record holds
    // the packet, not chosen for it again, even if their rows come back
    // (CodeRabbit on #253): at most one resend per neighbour, then the dead
    // end drops it. Once the record has evicted the packet, a failed
    // neighbour can be chosen again, and the TTL each resend costs ends the
    // chain. A resend is not held.
    const std::set<NodeAddress>& failed = failedHops_.add(keyOf(again), sent.nextHop);
    if (!knows(again.destination)) return observed(again, Decision::drop());
    // The key is already recorded as forwarded to the failed neighbour;
    // forward() records the new next hop on it, so this resend is not a
    // duplicate of its own first send.
    return observed(again, forward(again, arrival, &failed));
}

const std::set<NodeAddress>& FailedHops::add(const PacketKey& key, NodeAddress neighbor) {
    auto it = failed_.find(key);
    if (it == failed_.end()) {
        if (failed_.size() >= capacity_) {
            failed_.erase(order_.front());
            order_.pop_front();
        }
        it = failed_.emplace(key, std::set<NodeAddress>{}).first;
        order_.push_back(key);
    }
    it->second.insert(neighbor);
    return it->second;
}

void Router::setCell(NodeAddress dest, NodeAddress neighbor, double value, RouteChanges& changes) {
    const bool added = !table_.contains(dest, neighbor);
    if (table_.set(dest, neighbor, value) && added && observer_)
        changes.push_back({dest, neighbor, true});
}

void Router::eraseNeighborCells(NodeAddress neighbor, RouteChanges& changes) {
    if (observer_) {
        for (NodeAddress d : table_.destinations())
            if (table_.contains(d, neighbor)) changes.push_back({d, neighbor, false});
    }
    table_.eraseNeighbor(neighbor);
}

void Router::eraseColumn(NodeAddress dest, RouteChanges& changes) {
    if (observer_) {
        for (const auto& e : table_.row(dest))
            changes.push_back({dest, e.neighbor, false});
    }
    table_.eraseDestination(dest);
}

void Router::report(const RouteChanges& changes) {
    for (const RouteChange& change : changes)
        if (observer_) observer_->onRouteChanged(change.dest, change.neighbor, change.added);
}

void Router::reportState() {
    if (!observer_ || table_.size() == reportedEntries_) return;
    reportedEntries_ = table_.size();
    observer_->onStateSize(static_cast<std::uint32_t>(reportedEntries_),
                           static_cast<std::uint32_t>(reportedEntries_) * kStateBytesPerEntry);
}

}  // namespace termite::core
