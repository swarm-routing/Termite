// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// The router reports through swarm-core's IRouterObserver (docs/observer.md,
// #41): every callback is driven with a recording observer, and a run is
// identical with and without one (org rule 5).
#include "termite-core-tests.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace termite::core::test {

namespace {

/// Records every event in order.
struct Recorder : swarm::core::IRouterObserver {
    struct Route {
        NodeAddress dest, next;
        bool added;
        bool operator==(const Route&) const = default;
    };
    struct Control {
        std::uint8_t kind;
        std::uint32_t bytes;
    };
    std::vector<Control> sent, received;
    std::vector<Route> routes;
    std::vector<std::pair<NodeAddress, RouteAction>> decisions;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> states;

    void onControlSent(std::uint8_t kind, bool, std::uint32_t bytes) override {
        sent.push_back({kind, bytes});
    }
    void onControlReceived(std::uint8_t kind, std::uint32_t bytes) override {
        received.push_back({kind, bytes});
    }
    void onRouteChanged(NodeAddress d, NodeAddress n, bool added) override {
        routes.push_back({d, n, added});
    }
    void onDataDecision(NodeAddress d, RouteAction a) override { decisions.emplace_back(d, a); }
    void onStateSize(std::uint32_t e, std::uint32_t b) override { states.emplace_back(e, b); }
    std::size_t count(NodeAddress d, NodeAddress n, bool added) const {
        return static_cast<std::size_t>(
            std::count(routes.begin(), routes.end(), Route{d, n, added}));
    }
};

}  // namespace

void TestObserverCallbacks(Checker& c) {
    Recorder rec;
    Harness h(0);
    h.router.setObserver(&rec);

    // The kind table names every type byte.
    for (auto t : {PacketType::Data, PacketType::Hello, PacketType::Seed, PacketType::RouteRequest,
                   PacketType::RouteReply})
        c.check(swarm::core::findKindName(kPacketKindNames, static_cast<std::uint8_t>(t)) !=
                    nullptr,
                "every packet type has a kind name");

    c.check(h.router.originate(9).action == RouteAction::Queue, "unknown destination queues");
    c.check(h.router.originate(0).action == RouteAction::Deliver, "to itself delivers");
    c.check(rec.decisions.size() == 2 &&
                rec.decisions[0] == std::pair{NodeAddress{9}, RouteAction::Queue} &&
                rec.decisions[1] == std::pair{NodeAddress{0}, RouteAction::Deliver},
            "originate reports its decisions, by destination");

    // A data packet deposits (cells appear, the footprint is reported) and
    // is forwarded; its header is data overhead, not control. The first one
    // makes 9 known, so the packet held for 9 above is released (#200).
    h.router.onReceive(dataFrame(9, 0, 1, 0, 1));  // delivered here
    h.router.onReceive(dataFrame(2, 9, 2, 0, 2));  // forwarded toward 9
    c.check(rec.received.empty() && rec.sent.empty(), "data headers are not control");
    c.check(rec.decisions.size() == 5 &&
                rec.decisions[2] == std::pair{NodeAddress{9}, RouteAction::Unicast} &&
                rec.decisions[3].second == RouteAction::Deliver &&
                rec.decisions[4] == std::pair{NodeAddress{9}, RouteAction::Unicast},
            "release, deliver and forward are reported");
    c.check(!rec.states.empty() &&
                rec.states.back().first == static_cast<std::uint32_t>(h.router.table().size()) &&
                rec.states.back().second == rec.states.back().first * kStateBytesPerEntry,
            "the footprint is the table's entries and bytes");

    // Drop: TTL 0 in transit; an overheard frame reports no data decision.
    const std::size_t before = rec.decisions.size();
    h.router.onReceive(dataFrame(2, 9, 2, 0, 3, 0));
    c.check(rec.decisions.size() == before + 1 && rec.decisions.back().second == RouteAction::Drop,
            "a drop is reported");
    h.router.onReceive(dataFrame(5, 9, 1, 4, 40));  // overheard
    c.check(rec.decisions.size() == before + 1, "an overheard frame is not a decision");

    // Control packets are reported received, with the encoded size.
    PacketHeader hello = dataFrame(3, 3, 3, 0, 7);
    hello.type = PacketType::Hello;
    h.router.onReceive(hello);
    hello.type = PacketType::RouteRequest;
    hello.messageId = 8;
    h.router.onReceive(hello);
    c.check(rec.received.size() == 2 && rec.received[0].kind == 2 && rec.received[1].kind == 4 &&
                rec.received[0].bytes == kPacketWireSize,
            "control receptions carry the kind and the encoded size");
    // The RREQ from 3 for 3 is addressed here, and this node holds a column
    // for 3 above the floor: it answers with a RREP, a control send (#200).
    c.check(rec.sent.size() == 1 && rec.sent[0].kind == 5 && rec.sent[0].bytes == kPacketWireSize,
            "the RREP answering it is reported sent");
    c.check(rec.decisions.size() == before + 1, "a control packet is not a data decision");
}

void TestObserverRouteChanges(Checker& c) {
    Recorder rec;
    Harness h(0);
    h.router.setObserver(&rec);
    h.router.onReceive(dataFrame(9, 0, 1, 0, 1));
    // New neighbour 1: cell (1,1) then the deposit's column 9: cell (9,1).
    c.check(rec.count(1, 1, true) == 1 && rec.count(9, 1, true) == 1,
            "the entries a first packet creates are reported as added");
    const std::size_t adds = rec.routes.size();
    h.router.onReceive(dataFrame(9, 0, 1, 0, 2));
    c.check(rec.routes.size() == adds, "a deposit on an existing cell is no route change");
    h.router.onReceive(dataFrame(2, 9, 2, 0, 3));
    c.check(rec.count(9, 2, true) == 1 && rec.count(2, 1, true) == 1, "a new neighbour adds a row");

    h.router.onLinkLost(1);
    c.check(rec.count(9, 1, false) == 1 && rec.count(1, 1, false) == 1 &&
                rec.count(2, 1, false) == 1,
            "a lost link removes every cell through it, each reported");
    c.check(rec.states.back().first == static_cast<std::uint32_t>(h.router.table().size()),
            "and the footprint follows");

    // Decay below the floor removes entries, reported removed.
    Recorder dec;
    Harness d(0);
    d.router.setObserver(&dec);
    d.router.onReceive(dataFrame(2, 0, 2, 0, 1));
    d.router.start();
    d.events.runUntil(60.0);
    c.check(d.router.table().empty(), "everything decays away");
    std::size_t adds2 = 0, removes2 = 0;
    for (const auto& r : dec.routes)
        (r.added ? adds2 : removes2)++;
    c.check(adds2 > 0 && adds2 == removes2, "every added entry is removed: adds equal removes");
    c.check(dec.states.back().first == 0 && dec.states.back().second == 0,
            "the empty table is reported");
}

void TestObserverIsReadOnly(Checker& c) {
    Recorder rec;
    const auto with = RunObservedGrid(5, &rec);
    const auto without = RunObservedGrid(5, nullptr);
    c.check(!with.empty() && with == without, "same seed: identical trace with and without");
    c.check(!rec.decisions.empty() && !rec.routes.empty() && !rec.states.empty(),
            "and the observer did see the run");
    // A second, differently seeded run still differs: the check has power.
    c.check(RunObservedGrid(6, nullptr) != without, "another seed: another trace");
}

void TestReportReentry(Checker& c) {
    // A trace sink or the output port may call the router again from inside a
    // report. Each case gave a wrong table or never returned while reports
    // went out in the middle of a walk over the router's own state (#368).
    struct Reenter : Recorder, IRouterOutput {
        std::function<void(const Route&)> onRoute;
        std::function<void()> onDecision, onRelease;
        std::vector<NodeAddress> released;
        void onRouteChanged(NodeAddress d, NodeAddress n, bool added) override {
            Recorder::onRouteChanged(d, n, added);
            if (onRoute) onRoute({d, n, added});
        }
        void onDataDecision(NodeAddress d, RouteAction a) override {
            Recorder::onDataDecision(d, a);
            if (auto call = std::exchange(onDecision, nullptr)) call();
        }
        void sendControl(const Decision&) override {}
        void release(NodeAddress d, const std::vector<Decision>&) override {
            released.push_back(d);
            if (auto call = std::exchange(onRelease, nullptr)) call();
        }
        void discard(NodeAddress, std::size_t) override {}
    };
    const auto connect = [](Harness& h, Reenter& r) {
        h.router.setObserver(&r);
        h.router.setOutput(&r);
    };

    // A new column (source 8), then a new neighbour (4): each report of a new
    // cell loses the link it names, under the walk over the neighbours.
    for (const PacketHeader& first : {dataFrame(8, 0, 1, 0, 9), dataFrame(4, 0, 4, 0, 9)}) {
        Harness h(0);
        Reenter r;
        connect(h, r);
        for (NodeAddress n : {1u, 2u, 3u})
            h.router.onReceive(dataFrame(n, 0, n, 0, 1));
        r.onRoute = [&](const Recorder::Route& change) {
            if (change.added) h.router.onLinkLost(change.next);
        };
        c.check(h.router.onReceive(first).action == RouteAction::Deliver, "the packet arrives");
        c.check(h.router.neighbors().empty() && h.router.table().empty(),
                "every link a report named is lost, and its cells with it");
    }

    // One packet makes two pending destinations known. The first release, or
    // the first decision about a held packet, hears another packet, which
    // releases the second.
    for (const bool fromRelease : {true, false}) {
        Harness h(0);
        Reenter r;
        connect(h, r);
        h.router.onReceive(dataFrame(1, 0, 1, 0, 1));
        c.check(h.router.originate(8).action == RouteAction::Queue &&
                    h.router.originate(9).action == RouteAction::Queue,
                "two destinations pend");
        const auto hear = [&] { h.router.onReceive(dataFrame(1, 0, 1, 0, 2)); };
        // The arrival's own deposit reports no decision before the release.
        (fromRelease ? r.onRelease : r.onDecision) = hear;
        h.router.onReceive(dataFrame(8, 0, 9, 0, 3));
        std::ranges::sort(r.released);
        c.check(r.released == std::vector<NodeAddress>{8, 9}, "each is released once");
        c.check(h.router.held() == 0 && !h.router.requesting(8) && !h.router.requesting(9),
                "and nothing is left held");
    }

    // Decay removes two rows at the floor; the report of the first hears the
    // second neighbour, whose row must then stay.
    Harness h(0);
    Reenter r;
    connect(h, r);
    h.router.onReceive(dataFrame(1, 0, 1, 0, 1));
    h.router.onReceive(dataFrame(2, 0, 2, 0, 1));
    bool heard = false;
    r.onRoute = [&](const Recorder::Route& change) {
        if (change.added || heard) return;
        heard = true;
        h.router.onReceive(dataFrame(2, 0, 2, 0, 2));
    };
    for (int i = 0; i < 100 && !heard; ++i)
        h.router.decay();
    c.check(heard, "the rows decay to the floor");
    c.check(h.router.neighbors() == std::set<NodeAddress>{2}, "the neighbour just heard stays");
    c.check(h.router.table().size() == 1 && h.router.table().get(2, 2) > Config{}.pheromoneFloor,
            "with its cell, and no cell of another");
}

void TestReportReentryRandom(Checker& c) {
    // Every report and every output call may call the router again, up to three
    // deep, with a random packet, send, lost link, failed send, decay or
    // restart. Nothing it walks or reads afterwards may be gone (ASan), and
    // the table stays whole: a cell for each neighbour in each column.
    struct Fuzz : swarm::core::IRouterObserver, IRouterOutput {
        Fuzz(Router& router, std::uint64_t seed) : r(router), rng(seed) {}
        Router& r;
        SeededRng rng;
        int depth = 0;
        std::uint32_t id = 0;
        PacketHeader sent;           // the last packet the router sent on
        std::set<std::string> from;  // the reports that called back
        void act() {
            const auto a = static_cast<NodeAddress>(1 + rng.uniformInt(6));
            const auto b = static_cast<NodeAddress>(rng.uniformInt(9));
            const auto n = static_cast<NodeAddress>(1 + rng.uniformInt(4));
            const int kind = rng.uniformInt(17);
            const auto ttl = static_cast<std::uint8_t>(rng.uniformInt(5));
            PacketHeader h = dataFrame(a, b, n, 0, ++id, ttl);
            if (kind < 5) {
                if (const auto d = r.onReceive(h); d.action == RouteAction::Unicast)
                    sent = *d.message;
            } else if (kind < 8) {
                h.type = static_cast<PacketType>(2 + rng.uniformInt(4));
                if (h.type == PacketType::Hello) h.nextHop = kInvalidAddress;
                r.onReceive(h);
            } else if (kind < 11) {
                r.originate(b);
            } else if (kind < 12) {
                r.onLinkLost(n);
            } else if (kind < 13) {
                r.onUndelivered(dataFrame(a, b, 0, n, ++id, 4), kInvalidAddress);
            } else if (kind < 15) {
                // Up to 30 periods: a row nothing refreshes decays to the
                // floor and goes in about 22.
                for (int i = rng.uniformInt(30); i >= 0; --i)
                    r.decay();
            } else if (kind < 16) {
                // The next hop bounces the last packet back.
                h = sent;
                std::swap(h.previousHop, h.nextHop);
                r.onReceive(h);
            } else if (rng.uniformInt(4) == 0) {
                r.reset();
                r.start();
            }
        }
        void report(const char* name) {
            if (depth >= 3 || rng.uniformInt(3) != 0) return;
            from.insert(name);
            ++depth;
            act();
            --depth;
        }
        void onControlSent(std::uint8_t, bool, std::uint32_t) override { report("sent"); }
        void onControlReceived(std::uint8_t, std::uint32_t) override { report("received"); }
        void onRouteChanged(NodeAddress, NodeAddress, bool) override { report("route"); }
        void onDataDecision(NodeAddress, RouteAction) override { report("decision"); }
        void onStateSize(std::uint32_t, std::uint32_t) override { report("state"); }
        void sendControl(const Decision&) override { report("output"); }
        void release(NodeAddress, const std::vector<Decision>&) override { report("release"); }
        void discard(NodeAddress, std::size_t) override { report("discard"); }
    };
    std::set<std::string> from;
    bool whole = true;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Config config;
        config.deadEndBounce = seed % 2 == 0;
        Harness h(0, config, seed);
        Fuzz f(h.router, seed + 100);
        h.router.setObserver(&f);
        h.router.setOutput(&f);
        h.router.start();
        for (int i = 1; i <= 200; ++i) {
            f.act();
            h.events.runUntil(0.05 * i);
            const auto& table = h.router.table();
            whole =
                whole && table.size() == table.destinations().size() * h.router.neighbors().size();
        }
        from.merge(f.from);
    }
    c.check(whole, "the table has a cell for each neighbour in each column, and no other");
    c.check(from.size() == 8, "every report and output call called back");
}

}  // namespace termite::core::test
