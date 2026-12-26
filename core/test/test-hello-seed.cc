// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// Hello and seed (#201): hellos while the table is empty, the reply, the
// restart when the table empties, the seed's period and random walk, a static
// grid with no traffic learning its neighbours and further nodes, and a fuzz
// of control headers into a router.
#include "termite-core-tests.h"

#include <algorithm>
#include <cstdio>

namespace termite::core::test {

namespace {

/// Records what a router sends through its output port.
struct Sink : IRouterOutput {
    std::vector<Decision> control;
    void sendControl(const Decision& d) override { control.push_back(d); }
    void release(NodeAddress, const std::vector<Decision>&) override {}
    void discard(NodeAddress, std::size_t) override {}
    std::size_t count(PacketType type, RouteAction action) const {
        return static_cast<std::size_t>(
            std::count_if(control.begin(), control.end(), [type, action](const Decision& d) {
                return d.action == action && d.message && d.message->type == type;
            }));
    }
};

PacketHeader hello(NodeAddress from, NodeAddress to, std::uint32_t id) {
    return {PacketType::Hello, from, to, from, to, id, 1};
}

PacketHeader seedFrame(NodeAddress source, NodeAddress from, NodeAddress to, std::uint32_t id,
                       std::uint8_t ttl) {
    return {PacketType::Seed, source, kInvalidAddress, from, to, id, ttl};
}

}  // namespace

void TestHelloWhileEmpty(Checker& c) {
    Harness h(0);
    Sink sink;
    h.router.setOutput(&sink);
    h.router.start();
    h.events.runUntil(0.1);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 1,
            "an empty table: the first hello within U[0, 100 ms)");
    const PacketHeader& first = *sink.control.front().message;
    c.check(first.source == 0 && first.previousHop == 0 && first.destination == kInvalidAddress &&
                first.nextHop == kInvalidAddress && first.ttl == 1,
            "a hello: source and previous hop this node, no destination, TTL 1");
    h.events.runUntil(3.1);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 4,
            "one hello every hello period (1 s) while the table is empty");

    // A neighbour heard: the table is not empty, the hellos stop.
    h.router.onReceive(dataFrame(1, 0, 1, 0, 7));
    h.events.runUntil(6.1);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 4,
            "no hello once the table is not empty");

    // The neighbour lost: the table empties and the hellos restart.
    h.router.onLinkLost(1);
    c.check(h.router.table().size() == 0, "the table is empty again");
    h.events.runUntil(6.2);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 5,
            "the table emptied: a new run of hellos, the first within 100 ms");

    // The table fills and empties again within one hello period (CodeRabbit
    // on #250): the new run starts with its own phase, not at the old run's
    // next tick, and the old run's tick does not start a second chain.
    Harness quick(0);
    Sink sent;
    quick.router.setOutput(&sent);
    quick.router.start();
    quick.events.runUntil(0.2);  // the first hello is out; its next tick is due before 1.1 s
    quick.router.onReceive(dataFrame(1, 0, 1, 0, 7));
    quick.events.runUntil(0.3);
    quick.router.onLinkLost(1);
    quick.events.runUntil(0.4);
    c.check(sent.count(PacketType::Hello, RouteAction::Broadcast) == 2,
            "emptied at 0.3 s: a hello within 100 ms, not at the old run's next tick");
    quick.events.runUntil(3.45);  // 0.3 s + U[0, 100 ms) + 0, 1, 2 and 3 s
    c.check(sent.count(PacketType::Hello, RouteAction::Broadcast) == 5,
            "then one per hello period, from one chain only");

    // Without an output port, start() schedules no hello and draws nothing.
    Harness quiet(0);
    quiet.router.start();
    quiet.events.runUntil(5.0);
    c.check(quiet.rng.draws() == 0, "no output port: no hello, no seed, no draw");
}

void TestHelloReply(Checker& c) {
    Harness h(0);
    Sink sink;
    h.router.setOutput(&sink);
    h.router.onReceive(hello(5, kInvalidAddress, 3));
    c.check(sink.control.empty(), "the reply waits its jitter");
    h.events.runUntil(0.01);
    c.check(sink.count(PacketType::Hello, RouteAction::Unicast) == 1,
            "every node hearing a hello replies, within U[0, 10 ms)");
    const Decision& r = sink.control.front();
    c.check(r.nextHop == 5 && r.message->source == 0 && r.message->destination == 5 &&
                r.message->nextHop == 5 && r.message->previousHop == 0 && r.message->ttl == 1,
            "the reply: a unicast hello to the hello's sender");
    c.check(h.router.knows(5), "the hello made its sender a neighbour");

    h.router.onReceive(hello(5, kInvalidAddress, 3));  // the same hello again
    h.router.onReceive(hello(6, 0, 9));                // a reply addressed here
    h.router.onReceive(hello(7, 8, 4));                // a reply to another node, overheard
    h.events.runUntil(1.0);
    c.check(sink.control.size() == 1, "no reply to a copy, to a reply, or to an overheard reply");
    c.check(h.router.knows(6) && h.router.knows(7), "replies deposit, addressed or overheard");
}

void TestReset(Checker& c) {
    // A node that has learned routes, forwarded data and holds a packet for an
    // unknown destination, its request still pending.
    Config cfg;
    cfg.heldCapacity = 2;
    Harness h(0, cfg);
    struct Discards : Sink {
        int discards = 0;
        void discard(NodeAddress, std::size_t) override { ++discards; }
    } sink;
    h.router.setOutput(&sink);
    h.router.start();
    h.router.onReceive(hello(1, 0, 3));
    h.router.onReceive(hello(2, kInvalidAddress, 4));  // its reply is pending
    const PacketHeader transit = dataFrame(2, 1, 2, 0, 9);
    c.check(h.router.onReceive(transit).action == RouteAction::Unicast, "forwards in transit");
    c.check(h.router.originate(9).action == RouteAction::Queue, "holds for an unknown node");
    const std::uint32_t lastId = sink.control.back().message->messageId;

    h.router.reset();
    c.check(h.router.table().empty() && h.router.neighbors().empty(), "no route, no neighbour");
    c.check(!h.router.requesting(9) && h.router.held() == 0, "no request, nothing held");
    c.check(h.router.forwarded().size() == 0, "no forwarded ID");
    const std::size_t sent = sink.control.size();
    h.events.runUntil(100.0);
    c.check(sink.control.size() == sent && sink.discards == 0,
            "no timer from before acts: no hello, reply, seed or timeout");
    c.check(h.events.pending() == 0, "and none runs on");

    // It starts as a fresh node does: a hello within its phase, one a period.
    h.router.start();
    h.events.runUntil(100.1);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 1, "the first hello");
    c.check(sink.control.back().message->messageId > lastId,
            "with a new message ID: neighbours still hold the old ones as duplicates");
    h.events.runUntil(103.1);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 4, "one chain of hellos");
    h.router.onReceive(hello(1, 0, 5));
    h.router.onReceive(hello(2, 0, 5));
    c.check(h.router.onReceive(transit).action == RouteAction::Unicast,
            "a packet it forwarded before is no duplicate now");

    // Held packets do not add up over restarts.
    for (int i = 0; i < 5; ++i) {
        h.router.reset();
        h.router.start();
        c.check(h.router.originate(9).action == RouteAction::Queue && h.router.requesting(9),
                "each restart holds and requests afresh");
    }
}

void TestResetInsideCallback(Checker& c) {
    // A trace fired by what the router does may take the node down, or down
    // and up again: once, from the first event `on` selects.
    struct Trip : Sink, swarm::core::IRouterObserver {
        enum class On { Never, Send, Release, Added, Removed };
        Router* router = nullptr;
        On on = On::Never;
        bool restart = false;
        int releases = 0;
        void trip(On event) {
            if (event != on) return;
            on = On::Never;
            router->reset();
            if (restart) router->start();
        }
        void sendControl(const Decision& d) override {
            Sink::sendControl(d);
            trip(On::Send);
        }
        void release(NodeAddress, const std::vector<Decision>&) override {
            ++releases;
            trip(On::Release);
        }
        void onRouteChanged(NodeAddress, NodeAddress, bool added) override {
            trip(added ? On::Added : On::Removed);
        }
    };
    // Decay, hello and seed: the timers of a started router with an empty table.
    constexpr std::size_t kTimers = 3;
    for (const bool restart : {false, true}) {
        const std::size_t timers = restart ? kTimers : 0;
        const auto run = [&](Trip::On on, bool neighbor, const char* what) {
            Harness h(0);
            Trip trip;
            trip.router = &h.router;
            trip.restart = restart;
            h.router.setOutput(&trip);
            h.router.setObserver(&trip);
            h.router.start();
            if (neighbor) h.router.onReceive(hello(1, 0, 3));
            trip.on = on;
            h.events.runUntil(200.0);
            c.check(trip.on == Trip::On::Never, what);
            c.check(h.router.table().empty() && h.router.neighbors().empty(), what);
            c.check(h.events.pending() == timers, what);
        };
        run(Trip::On::Send, false, "from a hello's send: one chain of each timer, or none");
        run(Trip::On::Send, true, "from a seed's send: one chain of each timer, or none");
        run(Trip::On::Removed, true, "from a decay tick: one chain of each timer, or none");

        // A new neighbour's row, cell by cell, while the neighbours are walked.
        Harness h(0);
        Trip trip;
        trip.router = &h.router;
        trip.restart = restart;
        h.router.setOutput(&trip);
        h.router.setObserver(&trip);
        h.router.start();
        for (NodeAddress n : {1u, 2u, 3u})
            h.router.onReceive(hello(n, 0, 3));
        trip.on = Trip::On::Added;
        h.router.onReceive(hello(4, 0, 3));
        c.check(h.router.table().empty() && h.router.neighbors().empty(),
                "from a cell added: nothing of the old life is left");

        // Two requests, each of two walks: the first walk sent is the last.
        h.router.onReceive(hello(1, 0, 4));
        std::size_t sent = trip.control.size();
        trip.on = Trip::On::Send;
        h.router.originate(8);
        c.check(trip.control.size() == sent + 1, "from a RREQ's send: no second RREQ");
        c.check(!h.router.requesting(8) && h.router.held() == 0, "and no request is left");

        // One packet makes both its source and its previous hop known.
        h.router.start();
        h.router.onReceive(hello(1, 0, 5));
        h.router.originate(8);
        h.router.originate(9);
        trip.on = Trip::On::Release;
        h.router.onReceive(dataFrame(8, 0, 9, 0, 6));
        c.check(trip.releases == 1, "from a release: no other destination is released");
        c.check(h.router.held() == 0 && h.router.neighbors().empty(), "and nothing is held");
    }

    Harness twice(0);
    Sink sink;
    twice.router.setOutput(&sink);
    twice.router.start();
    twice.router.start();
    c.check(twice.events.pending() == kTimers, "started twice: one chain of each timer");
}

void TestHelloOverheardReply(Checker& c) {
    // TRM-002 (swarm-routing/Termite#260): a node that overhears a hello
    // reply before its own first hello has a table that is not empty, so it
    // sends no hello (fidelity "ch. 4: hello": the run stops once the table
    // is not empty, whatever made it so; pre-registered on #201, rule 1).
    Harness h(2);
    Sink sink;
    h.router.setOutput(&sink);
    h.router.start();
    h.router.onReceive(hello(1, 0, 5));  // 1's reply to 0, overheard before 2's phase
    h.events.runUntil(3.0);
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 0,
            "an overheard reply before the first hello: no hello");
    c.check(h.router.knows(1), "the overheard reply made its sender a neighbour");

    // On a six-node line (the #260 world), seeds 1 to 50, no traffic: the
    // replier never hears from the overhearer until a seed or other traffic,
    // so some link is known one way only after the hello exchange, and both
    // ways once the seeds have run (one per node per 30 s period, the first
    // in U[0, 30 s); the harness loses no frame, so every seed arrives).
    constexpr std::uint64_t kSeeds = 50;
    bool fewerHellos = true;
    bool boundHolds = true;
    std::uint64_t oneWaySeeds = 0;
    bool seedOneOneWay = false;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        Network net(seed);
        for (NodeAddress n = 0; n + 1 < 6; ++n)
            net.addLink(n, n + 1);
        net.start();
        // A link known at one end and not at the other.
        const auto oneWay = [&net] {
            for (const auto& [a, router] : net.routers())
                for (NodeAddress n : net.links(a))
                    if (router->knows(n) != net.node(n).knows(a)) return true;
            return false;
        };
        const auto bothWays = [&net] {
            bool all = true;
            for (const auto& [a, router] : net.routers())
                for (NodeAddress n : net.links(a))
                    all = all && router->knows(n);
            return all;
        };
        net.events().runUntil(1.0);
        int hellos = 0;
        for (const auto& line : net.trace()) {
            double t = 0;
            int from = 0;
            int action = 0;
            if (std::sscanf(line.c_str(), "%lf %d %d", &t, &from, &action) == 3 &&
                action == static_cast<int>(RouteAction::Broadcast))
                ++hellos;
        }
        fewerHellos = fewerHellos && hellos < 6;
        if (oneWay()) {
            ++oneWaySeeds;
            seedOneOneWay = seedOneOneWay || seed == 1;
        }
        // Sampled: a neighbour row can decay away again later, so the bound
        // is that every link is known both ways at some time by 31 s.
        bool reached = bothWays();
        for (double t = 1.05; !reached && t <= 31.0; t += 0.05) {
            net.events().runUntil(t);
            reached = bothWays();
        }
        boundHolds = boundHolds && reached;
    }
    c.check(fewerHellos, "a six-node line, every seed: not every node sends its first hello");
    c.check(seedOneOneWay && oneWaySeeds >= kSeeds / 2,
            "at 1 s, a link known one way only (seed 1, and at least half the seeds)");
    c.check(boundHolds, "every seed: every link known both ways at some time by 31 s");
}

void TestSeedWalk(Checker& c) {
    Config config;
    config.seedPeriod = 5.0;  // within the life of the laid neighbours
    Harness h(0, config);
    Sink sink;
    h.router.setOutput(&sink);
    for (NodeAddress n : {1, 2, 3})
        h.router.onReceive(dataFrame(n, 0, n, 0, 1));
    h.router.start();
    h.events.runUntil(5.0);
    c.check(sink.count(PacketType::Seed, RouteAction::Unicast) == 1,
            "one seed in the first period, at U[0, period)");
    c.check(sink.count(PacketType::Hello, RouteAction::Broadcast) == 0,
            "a table with neighbours sends no hello");
    const Decision& s = sink.control.front();
    c.check(s.message->type == PacketType::Seed && s.message->source == 0 &&
                s.message->destination == kInvalidAddress && s.message->previousHop == 0 &&
                s.message->ttl == 3 && (s.nextHop == 1 || s.nextHop == 2 || s.nextHop == 3),
            "a seed: this node's, no destination, TTL 4 - 1, to a neighbour");
    h.events.runUntil(10.0);
    c.check(sink.count(PacketType::Seed, RouteAction::Unicast) == 2, "one seed per period");

    // A seed received: deposited for, walked on, never back on the arrival link.
    Harness w(0);
    for (NodeAddress n : {1, 2})
        w.router.onReceive(dataFrame(n, 0, n, 0, 1));
    const Decision on = w.router.onReceive(seedFrame(9, 1, 0, 40, 2));
    c.check(w.router.knows(9), "a seed advertises its source");
    c.check(on.action == RouteAction::Unicast && on.nextHop == 2 && on.message->ttl == 1 &&
                on.message->source == 9 && on.message->previousHop == 0,
            "walked on to the one neighbour but the arrival link, TTL - 1");
    c.check(w.router.onReceive(seedFrame(9, 2, 0, 40, 1)).action == RouteAction::Drop,
            "a seed this node forwarded is dropped (the duplicate list)");
    c.check(w.router.onReceive(seedFrame(8, 1, 0, 41, 0)).action == RouteAction::None,
            "a spent seed (TTL 0) is consumed");
    c.check(w.router.knows(8), "a spent seed still deposits");
    Harness lone(0);
    lone.router.onReceive(dataFrame(1, 0, 1, 0, 1));
    c.check(lone.router.onReceive(seedFrame(9, 1, 0, 42, 3)).action == RouteAction::Drop,
            "no neighbour but the arrival link: dropped");

    // No neighbour at the seed's time: none sent, no ID, no walk.
    Harness empty(0, config);
    Sink none;
    empty.router.setOutput(&none);
    empty.router.start();
    empty.events.runUntil(5.0);
    c.check(none.count(PacketType::Seed, RouteAction::Unicast) == 0, "no neighbour: no seed");
}

void TestHelloSeedGrid(Checker& c) {
    // A 4 x 4 grid, no data: hellos introduce the neighbours, seeds the rest.
    constexpr int kSide = 4;
    Network net(7);
    for (int r = 0; r < kSide; ++r) {
        for (int col = 0; col < kSide; ++col) {
            const int n = kSide * r + col;
            if (col + 1 < kSide) net.addLink(n, n + 1);
            if (r + 1 < kSide) net.addLink(n, n + kSide);
        }
    }
    net.start();
    std::map<NodeAddress, std::set<NodeAddress>> known;
    for (double t = 0.5; t <= 90.0; t += 0.5) {
        net.events().runUntil(t);
        for (const auto& [a, router] : net.routers())
            for (NodeAddress d : router->table().destinations())
                known[a].insert(d);
    }
    bool neighbours = true;
    bool further = true;
    for (const auto& [a, router] : net.routers()) {
        for (NodeAddress n : net.links(a))
            neighbours = neighbours && known[a].count(n) != 0;
        const bool beyond = std::any_of(known[a].begin(), known[a].end(),
                                        [&](NodeAddress d) { return net.links(a).count(d) == 0; });
        further = further && beyond;
    }
    c.check(neighbours, "every node learns each of its neighbours");
    c.check(further, "every node learns a node beyond its neighbours (seeds)");
    c.check(net.controlSent() > 0, "hellos and seeds went on the air");
}

void TestControlFuzz(Checker& c) {
    // Decoded control headers of every type, with random fields, into a
    // router with an output port: nothing breaks a bound (org rule 7), and
    // every send it makes is one hop to a neighbour, or a hello broadcast.
    SeededRng fuzz(201);
    Config config;
    Harness h(0, config, 3);
    Sink sink;
    h.router.setOutput(&sink);
    h.router.start();
    bool sane = true;
    for (int i = 0; i < 20000; ++i) {
        PacketHeader p;
        p.type = static_cast<PacketType>(1 + fuzz.uniformInt(5));
        p.source = fuzz.uniformInt(12) - 1;
        p.destination = fuzz.uniformInt(12) - 1;
        p.previousHop = fuzz.uniformInt(12) - 1;
        p.nextHop = fuzz.uniformInt(3) == 0 ? kInvalidAddress : fuzz.uniformInt(3) - 1;
        p.messageId = static_cast<std::uint32_t>(fuzz.uniformInt(64));
        p.ttl = static_cast<std::uint8_t>(fuzz.uniformInt(6));
        std::vector<std::uint8_t> bytes;
        encodePacket(p, bytes);
        const auto decoded = decodePacket(bytes);
        if (!decoded) continue;
        const Decision d = h.router.onReceive(*decoded);
        if (d.action == RouteAction::Unicast)
            sane = sane && d.message && h.router.neighbors().count(d.nextHop) != 0;
        h.events.runUntil(h.events.now() + 0.01);
    }
    for (const Decision& d : sink.control) {
        if (d.action == RouteAction::Broadcast)
            sane = sane && d.message && d.message->type == PacketType::Hello;
        else
            sane = sane && d.action == RouteAction::Unicast && d.message;
    }
    c.check(sane, "every send is one hop: a neighbour, or a hello broadcast");
    c.check(h.router.forwarded().size() <= config.duplicateListSize, "duplicate list bounded");
    c.check(h.router.table().size() <= config.tableCapacity, "table bounded");
    c.check(h.router.held() <= config.heldCapacity, "held data bounded");
}

}  // namespace termite::core::test
