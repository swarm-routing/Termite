// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// One router against the rows of docs/fidelity.md it implements.
#include "termite-core-tests.h"

#include "swarm-det-math.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace termite::core::test {

namespace {

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

/// Node 0 hears `count` frames of `source`'s via `from`, addressed to itself.
void hear(Router& r, NodeAddress source, NodeAddress from, int count, std::uint32_t& id) {
    for (int i = 0; i < count; ++i)
        r.onReceive(dataFrame(source, r.self(), from, r.self(), id++));
}

}  // namespace

void TestDepositOnReception(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 1, id);
    const auto& t = h.router.table();
    c.check(h.router.neighbors() == std::set<NodeAddress>{1}, "the previous hop becomes a row");
    c.check(near(t.get(1, 1), 1.0), "a new neighbour's column starts at the initial pheromone");
    c.check(near(t.get(9, 1), 2.0), "eq. 4.1: P(r, s) = initial + γc");
    c.check(!t.contains(0, 1), "no column for the node itself");

    hear(h.router, 2, 2, 1, id);
    c.check(near(t.get(9, 2), 1.0) && near(t.get(1, 2), 1.0),
            "a new neighbour's row covers every known column at the initial value");
    c.check(near(t.get(2, 1), 1.0) && near(t.get(2, 2), 2.0),
            "its column covers every neighbour, then takes the deposit");

    const std::size_t cells = t.size();
    c.check(h.router.onReceive(dataFrame(kInvalidAddress, 0, 1, 0, 90)).action ==
                    RouteAction::Drop &&
                h.router.onReceive(dataFrame(9, kInvalidAddress, 1, 0, 91)).action ==
                    RouteAction::Drop &&
                h.router.originate(kInvalidAddress).action == RouteAction::Drop,
            "an invalid source or destination is dropped");
    c.check(t.size() == cells && !h.router.knows(kInvalidAddress), "and creates no column for it");

    Config capped;
    capped.pheromoneCeiling = 3.0;
    Harness k(0, capped);
    hear(k.router, 9, 1, 5, id);
    c.check(near(k.router.table().get(9, 1), 3.0), "the ceiling bounds the deposit");
}

void TestPromiscuousDepositOnce(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 2, 1, id);  // destination 9 known through 2
    const PacketHeader overheard = dataFrame(7, 9, 1, 4, 50);
    const Decision d = h.router.onReceive(overheard);
    c.check(d.action == RouteAction::None, "an overheard frame is never forwarded");
    c.check(near(h.router.table().get(7, 1), 2.0), "it deposits once");

    // The same packet, now addressed here: processed, no second deposit.
    const Decision again = h.router.onReceive(dataFrame(7, 9, 1, 0, 50));
    c.check(again.action == RouteAction::Unicast, "the first addressed copy is forwarded");
    c.check(near(h.router.table().get(7, 1), 2.0), "one deposit per packet per node");
    c.check(h.router.onReceive(overheard).action == RouteAction::None &&
                near(h.router.table().get(7, 1), 2.0),
            "a later overheard copy of a forwarded ID changes nothing");
}

void TestDuplicateListDrops(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 30, id);  // 9 through 1, overwhelmingly
    hear(h.router, 2, 2, 1, id);
    const Decision fwd = h.router.onReceive(dataFrame(7, 9, 3, 0, 5));
    c.check(fwd.action == RouteAction::Unicast && fwd.nextHop == 1, "forwarded towards 9");
    const double before = h.router.table().get(7, 2);

    const Decision dup = h.router.onReceive(dataFrame(7, 9, 2, 0, 5));
    c.check(dup.action == RouteAction::Drop, "a forwarded ID from another neighbour is dropped");
    c.check(near(h.router.table().get(7, 2), before), "without updating the table");

    // §4.3.9's misleading gradient: node 1 sends the packet on; this node
    // overhears it and must not credit 1 with a path to the source.
    const double viaOne = h.router.table().get(7, 1);
    c.check(h.router.onReceive(dataFrame(7, 9, 1, 4, 5)).action == RouteAction::None,
            "the overheard onward copy is ignored");
    c.check(near(h.router.table().get(7, 1), viaOne), "no deposit for it");
}

void TestForwardingDistribution(Checker& c) {
    Config cfg;
    cfg.sensitivity = 1.0;
    Harness h(0, cfg, 42);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 2, id);  // P(1, 9) = 3
    hear(h.router, 9, 2, 1, id);  // P(2, 9) = 2
    hear(h.router, 3, 3, 1, id);  // P(3, 9) = 1
    int counts[4] = {0, 0, 0, 0};
    const int n = 20000;
    bool oneDraw = true;
    for (int i = 0; i < n; ++i) {
        const int draws = h.rng.draws();
        const Decision d = h.router.onReceive(dataFrame(7, 9, 3, 0, 100000 + i));
        oneDraw = oneDraw && h.rng.draws() == draws + 1;
        if (d.action == RouteAction::Unicast && d.nextHop >= 0 && d.nextHop < 4)
            ++counts[d.nextHop];
    }
    c.check(counts[3] == 0, "never back on the arrival link while another neighbour exists");
    c.check(std::fabs(counts[1] / double(n) - 0.6) < 0.02 &&
                std::fabs(counts[2] / double(n) - 0.4) < 0.02,
            "eq. 4.3 with F = 1, K = 0: P ∝ pheromone (3:2)");
    c.check(oneDraw, "exactly one RNG draw per forwarding decision");

    // F = 10 sharpens 3:2 to about 57.7:1; K = 2 flattens it to (5/4)^10.
    Config sharp;
    sharp.sensitivity = 10.0;
    sharp.threshold = 2.0;
    Harness k(0, sharp, 43);
    hear(k.router, 9, 1, 2, id);
    hear(k.router, 9, 2, 1, id);
    hear(k.router, 3, 3, 1, id);
    int viaTwo = 0;
    for (int i = 0; i < n; ++i)
        viaTwo += k.router.onReceive(dataFrame(7, 9, 3, 0, 200000 + i)).nextHop == 2 ? 1 : 0;
    const double expected = 1.0 / (1.0 + std::pow(5.0 / 4.0, 10.0));
    c.check(std::fabs(viaTwo / double(n) - expected) < 0.02, "K enters as (P + K)^F");
}

/// The bounce is the default-off option (fidelity "no next hop although the
/// destination is known").
namespace {
Config bounceOn() {
    Config cfg;
    cfg.deadEndBounce = true;
    return cfg;
}
}  // namespace

void TestDeadEndDrops(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 1, id);  // 1 is the only neighbour and knows of 9
    const int draws = h.rng.draws();
    const Decision d = h.router.onReceive(dataFrame(7, 9, 1, 0, 5, 20));
    c.check(d.action == RouteAction::Drop, "no neighbour but the arrival link: dropped ([RW03])");
    c.check(h.rng.draws() == draws, "a dead end draws nothing");
    c.check(!h.router.forwarded().contains({7, 9, 5}),
            "a dropped packet is not recorded forwarded");

    // A copy coming back from its own next hop is a duplicate: dropped,
    // the table untouched (no exemption without the bounce).
    Harness k(0);
    hear(k.router, 9, 1, 30, id);
    hear(k.router, 2, 2, 1, id);
    const Decision first = k.router.onReceive(dataFrame(7, 9, 3, 0, 6));
    c.check(first.nextHop == 1, "first sent towards the strong trail");
    const double towardsNine = k.router.table().get(9, 1);
    const Decision back = k.router.onReceive(dataFrame(7, 9, 1, 0, 6));
    c.check(back.action == RouteAction::Drop, "the return is a duplicate: dropped");
    c.check(near(k.router.table().get(9, 1), towardsNine), "P(B, d) untouched");
}

void TestDeadEndBounce(Checker& c) {
    Harness h(0, bounceOn());
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 1, id);  // 1 is the only neighbour and knows of 9
    const int draws = h.rng.draws();
    const Decision d = h.router.onReceive(dataFrame(7, 9, 1, 0, 5, 20));
    c.check(d.action == RouteAction::Unicast && d.nextHop == 1,
            "no neighbour but the arrival link: back on it");
    c.check(d.message && d.message->ttl == 19 && d.message->previousHop == 0,
            "the bounce is an ordinary hop: TTL - 1, this node as previous hop");
    c.check(h.rng.draws() == draws, "a single candidate draws nothing");
}

void TestBounceIsExempt(Checker& c) {
    Harness h(0, bounceOn());
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 30, id);  // 9 through 1, overwhelmingly
    hear(h.router, 2, 2, 1, id);
    const Decision first = h.router.onReceive(dataFrame(7, 9, 3, 0, 5));
    c.check(first.nextHop == 1, "first sent towards the strong trail");
    const double fromThree = h.router.table().get(7, 3);

    const Decision back = h.router.onReceive(dataFrame(7, 9, 1, 0, 5));
    c.check(back.action == RouteAction::Unicast && back.nextHop != 1,
            "the return from its own next hop is processed, sent to another neighbour");
    c.check(near(h.router.table().get(9, 1), h.router.config().pheromoneFloor),
            "P(B, d) towards the dead end drops to the floor (repo choice, #6)");
    c.check(near(h.router.table().get(7, 3), fromThree) && near(h.router.table().get(7, 1), 1.0),
            "the return deposits nothing");
    c.check(h.router.forwarded().nextHopOf({7, 9, 5}) == back.nextHop,
            "the duplicate list remembers the new next hop");

    // A node whose other neighbour is its own upstream bounces further back.
    Harness k(0, bounceOn());
    hear(k.router, 9, 1, 1, id);
    const Decision up = k.router.onReceive(dataFrame(7, 9, 3, 0, 6));
    c.check(up.nextHop == 1, "the only way on is 1");
    const Decision further = k.router.onReceive(dataFrame(7, 9, 1, 0, 6));
    c.check(further.action == RouteAction::Unicast && further.nextHop == 3,
            "no other neighbour: further back, to the upstream node");

    // The source records its own packet as forwarded: a bounce is exempt.
    Harness s(0, bounceOn());
    hear(s.router, 9, 1, 30, id);
    hear(s.router, 2, 2, 1, id);
    const Decision sent = s.router.originate(9);
    c.check(sent.action == RouteAction::Unicast && sent.nextHop == 1, "the source sends to 1");
    const Decision bounced = s.router.onReceive(dataFrame(0, 9, 1, 0, sent.message->messageId));
    c.check(bounced.action == RouteAction::Unicast && bounced.nextHop == 2,
            "the bounced source sends it to its other neighbour");
}

void TestUnknownDestinationQueues(Checker& c) {
    Harness h(0);
    const Decision d = h.router.originate(9);
    c.check(d.action == RouteAction::Queue && d.nextHop == 9, "unknown destination: queued");
    c.check(d.message && d.message->source == 0 && d.message->messageId == 0 &&
                d.message->ttl == 32,
            "the queued header carries its ID and the data TTL (Table 4.1)");
    c.check(h.router.originate(9).message->messageId == 1, "message IDs count up per source");
    c.check(h.router.originate(0).action == RouteAction::Deliver, "to itself: delivered");

    std::uint32_t id = 1;
    hear(h.router, 2, 2, 1, id);
    c.check(h.router.onReceive(dataFrame(7, 9, 2, 0, 3)).action == RouteAction::Queue,
            "in transit to an unknown destination: queued too");
}

void TestTtl(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 1, id);
    hear(h.router, 2, 2, 1, id);
    c.check(h.router.onReceive(dataFrame(7, 9, 2, 0, 5, 0)).action == RouteAction::Drop,
            "TTL 0 in transit: dropped");
    const Decision last = h.router.onReceive(dataFrame(7, 9, 2, 0, 6, 1));
    c.check(last.action == RouteAction::Unicast && last.message->ttl == 0, "TTL 1: a last hop");
    c.check(h.router.onReceive(dataFrame(7, 0, 2, 0, 7, 0)).action == RouteAction::Deliver,
            "TTL 0 at the destination: delivered");
}

void TestTtlDropReported(Checker& c) {
    // #6 B1: the adapter books a data packet dropped on Termite's own TTL as a
    // TTL expiry, so the router says which drop was one.
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 1, id);
    hear(h.router, 2, 2, 1, id);
    c.check(!h.router.droppedOnTtl(), "nothing dropped yet");
    const Decision expired = h.router.onReceive(dataFrame(7, 9, 2, 0, 5, 0));
    c.check(expired.action == RouteAction::Drop && h.router.droppedOnTtl(),
            "TTL 0 in transit: a TTL drop");
    const Decision sent = h.router.onReceive(dataFrame(7, 9, 2, 0, 6, 1));
    c.check(sent.action == RouteAction::Unicast && !h.router.droppedOnTtl(),
            "the next decision clears it");
    const Decision dup = h.router.onReceive(dataFrame(7, 9, 1, 0, 6, 0));
    c.check(dup.action == RouteAction::Drop && !h.router.droppedOnTtl(),
            "a duplicate at TTL 0 is a duplicate drop, not a TTL drop");

    Harness k(0);
    hear(k.router, 9, 1, 1, id);  // 1 is the only neighbour: a dead end from 1
    const Decision dead = k.router.onReceive(dataFrame(7, 9, 1, 0, 8, 20));
    c.check(dead.action == RouteAction::Drop && !k.router.droppedOnTtl(),
            "a dead end is not a TTL drop");
    c.check(k.router.originate(9).action == RouteAction::Unicast && !k.router.droppedOnTtl(),
            "originate clears it");
}

void TestPeriodicDecay(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 2, 2, 10, id);  // P(2, 2) = 11: outlives everything below
    hear(h.router, 5, 1, 1, id);   // P(1, 5) = 2, P(2, 5) = 1
    h.router.start();
    const auto& t = h.router.table();
    h.events.runUntil(0.999);
    c.check(near(t.get(5, 1), 2.0), "nothing decays within the first period");
    h.events.runUntil(1.0);
    c.check(near(t.get(5, 1), 2.0 * std::exp(-0.105)), "eq. 4.2: e^(-τ) once per period");
    h.events.runUntil(22.0);
    c.check(near(t.get(1, 1), 0.1), "no cell decays below the floor");
    c.check(h.router.neighbors().count(1) == 1, "a row with a live cell keeps its neighbour");
    h.events.runUntil(28.0);
    c.check(h.router.knows(5), "a column with a live cell stays");
    h.events.runUntil(29.0);
    c.check(h.router.neighbors() == std::set<NodeAddress>{2},
            "a decayed row removes the neighbour");
    c.check(!h.router.knows(5) && !h.router.knows(1),
            "decayed columns go, a neighbour's once its row has gone");
    c.check(h.router.knows(2), "the live column stays");
    c.check(h.events.pending() == 1, "exactly one decay tick pending");
}

/// decay()'s one pass (#42) against the rule cell by cell: every cell aged by
/// eq. 4.2 and clamped at the floor; then a neighbour whose row is all at the
/// floor goes, and a column all at the floor unless it is a neighbour's.
void TestDecayOnePass(Checker& c) {
    int rowsGone = 0;
    int columnsGone = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Config cfg;
        cfg.decayRate = 0.7;  // rows and columns empty within a few periods
        Harness h(0, cfg, seed);
        SeededRng pick(seed + 1000);
        const double retain = swarm::core::det::exp(-cfg.decayRate);
        for (std::uint32_t i = 0; i < 400; ++i) {
            // Busy phases fill the table; in the quiet ones between them only
            // neighbours 1 and 2 are heard, and the rest decays to the floor.
            const bool quiet = (i / 25) % 2 == 1;
            if (quiet ? i % 3 == 0 : i % 8 != 0) {
                const NodeAddress from = 1 + pick.uniformInt(quiet ? 2 : 6);
                h.router.onReceive(dataFrame(1 + pick.uniformInt(12), 99, from, 98, i));
                continue;
            }
            const auto& t = h.router.table();
            std::map<std::pair<NodeAddress, NodeAddress>, double> want;  // (neighbour, destination)
            for (NodeAddress d : t.destinations())
                for (const auto& e : t.entries(d))
                    want[{e.neighbor, d}] = std::max(e.value * retain, cfg.pheromoneFloor);
            std::set<NodeAddress> rows;
            std::set<NodeAddress> columns;
            for (const auto& [cell, value] : want) {
                if (value <= cfg.pheromoneFloor) continue;
                rows.insert(cell.first);
                columns.insert(cell.second);
            }
            const std::size_t before = t.destinations().size();
            const std::size_t neighbours = h.router.neighbors().size();
            std::erase_if(want, [&](const auto& kv) {
                const auto [n, d] = kv.first;
                return rows.count(n) == 0 || (columns.count(d) == 0 && rows.count(d) == 0);
            });
            h.router.decay();
            std::map<std::pair<NodeAddress, NodeAddress>, double> got;
            for (NodeAddress d : t.destinations())
                for (const auto& e : t.entries(d))
                    got[{e.neighbor, d}] = e.value;
            c.check(got == want, "every cell as the rule gives it, to the bit");
            c.check(h.router.neighbors() == rows, "the neighbours with a live cell stay");
            rowsGone += static_cast<int>(neighbours - rows.size());
            columnsGone += static_cast<int>(before - t.destinations().size());
        }
    }
    c.check(rowsGone > 20 && columnsGone > 20, "the runs remove rows and columns");
}

/// Fidelity "ch. 4: deterministic math" (#259): on by default; on routes eq.
/// 4.2's factor and eq. 4.3's weights through swarm-core's det::exp and
/// det::pow, the same maths to the last bit or two.
void TestDeterministicMath(Checker& c) {
    c.check(Config{}.deterministicMath, "default on");

    // Decay: after one period a cell is value * e^(-τ), with either function.
    for (const bool det : {false, true}) {
        Config cfg;
        cfg.deterministicMath = det;
        Harness h(0, cfg);
        std::uint32_t id = 1;
        hear(h.router, 2, 2, 10, id);
        hear(h.router, 5, 1, 1, id);
        h.router.start();
        h.events.runUntil(1.0);
        const double want = det ? 2.0 * swarm::core::det::exp(-0.105) : 2.0 * std::exp(-0.105);
        c.check(h.router.table().get(5, 1) == want,
                det ? "on: the decay factor is det::exp" : "off: the decay factor is std::exp");
    }

    // Forwarding: eq. 4.3 at F = 10, K = 2 keeps its distribution, one draw
    // per decision, and a seed gives the same hops twice.
    auto run = [&](bool det, int n) {
        Config cfg;
        cfg.sensitivity = 10.0;
        cfg.threshold = 2.0;
        cfg.deterministicMath = det;
        Harness h(0, cfg, 43);
        std::uint32_t id = 1;
        hear(h.router, 9, 1, 2, id);
        hear(h.router, 9, 2, 1, id);
        hear(h.router, 3, 3, 1, id);
        std::vector<NodeAddress> hops;
        for (int i = 0; i < n; ++i)
            hops.push_back(h.router.onReceive(dataFrame(7, 9, 3, 0, 200000 + i)).nextHop);
        return hops;
    };
    const int n = 20000;
    const auto a = run(true, n);
    c.check(a == run(true, n), "on: the same seed gives the same hops");
    int viaTwo = 0;
    for (const NodeAddress hop : a)
        viaTwo += hop == 2 ? 1 : 0;
    const double expected = 1.0 / (1.0 + std::pow(5.0 / 4.0, 10.0));
    c.check(std::fabs(viaTwo / double(n) - expected) < 0.02, "on: K enters as (P + K)^F");

    // TRM-001 preventive action: libm and det:: disagree by 1 ulp at some
    // inputs (the defaults, τ = 0.105 and F = 2, are not among them on glibc),
    // so the switch is checked at a non-default decay rate and sensitivity.
    // Each setting must give the bits of its own function, and each cell below
    // is one where det:: and glibc's libm differ.
    // volatile: the compiler folds a constant std::exp or std::pow with its own
    // maths, not the C library's the router calls at run time.
    // 0.346, where det::exp and glibc's exp differ
    const volatile double kTau = 0x1.624dd2f1a9fbfp-2;
    for (const bool det : {false, true}) {
        Config cfg;
        cfg.deterministicMath = det;
        cfg.decayRate = kTau;
        Harness h(0, cfg);
        std::uint32_t id = 1;
        hear(h.router, 2, 2, 10, id);
        hear(h.router, 5, 1, 1, id);
        h.router.start();
        h.events.runUntil(1.0);
        const double factor = det ? swarm::core::det::exp(-kTau) : std::exp(-kTau);
        c.check(h.router.table().get(5, 1) == 2.0 * factor,
                det ? "on, τ = 0.346: the decay factor is det::exp, to the bit"
                    : "off, τ = 0.346: the decay factor is std::exp, to the bit");
    }

    // Eq. 4.3 weights, read through the roulette: neighbour 1 holds 2 and
    // neighbour 2 holds 5 (checked below), so the weights are (2/5)^F and 1.
    // One draw, u, picks neighbour 1 when u * (w1 + w2) - w1 < 0, a test that
    // moves with the last bit of w1. At F = 22.33 this u sits where det::pow's
    // w1 and libm's differ.
    struct FixedRng : swarm::core::IRng {
        explicit FixedRng(double u) : u_(u) {}
        double uniform() override { return u_; }
        int uniformInt(int) override { return 0; }
        double u_;
    };
    const volatile double kF = 22.33;
    const volatile double kRatio = 0.4;
    const volatile double kOne = 1.0;
    constexpr double kU = 0x1.656337a6072cap-30;
    auto picksFirst = [](double w1, double w2) { return kU * (w1 + w2) - w1 < 0.0; };
    for (const bool det : {false, true}) {
        Config cfg;
        cfg.deterministicMath = det;
        cfg.sensitivity = kF;
        EventQueue events;
        FixedRng rng(kU);
        Router router(0, cfg, rng, events);
        std::uint32_t id = 1;
        hear(router, 9, 1, 1, id);
        hear(router, 9, 2, 4, id);
        const NodeAddress hop = router.onReceive(dataFrame(7, 9, 3, 0, 300000)).nextHop;
        c.check(router.table().get(9, 1) == 2.0 && router.table().get(9, 2) == 5.0,
                "the cells the weights are read from");
        const double w1 = det ? swarm::core::det::pow(kRatio, kF) : std::pow(kRatio, kF);
        const double w2 = det ? swarm::core::det::pow(kOne, kF) : std::pow(kOne, kF);
        const bool want = picksFirst(w1, w2);
        c.check(hop == (want ? 1 : 2),
                det ? "on, F = 22.33: the weights are det::pow, to the bit"
                    : "off, F = 22.33: the weights are std::pow, to the bit");
    }
}

void TestLinkLost(Checker& c) {
    Harness h(0);
    std::uint32_t id = 1;
    hear(h.router, 9, 1, 1, id);
    hear(h.router, 2, 2, 1, id);
    h.router.onLinkLost(1);
    c.check(h.router.neighbors() == std::set<NodeAddress>{2}, "the row goes at once");
    c.check(!h.router.table().contains(9, 1) && h.router.table().contains(9, 2),
            "every cell through it goes, the column stays");
    h.router.onLinkLost(2);
    c.check(h.router.table().empty(), "the last neighbour lost: an empty table");
}

void TestBoundedStructures(Checker& c) {
    ForwardedList list(64);
    for (std::uint32_t i = 0; i < 65; ++i)
        list.record({7, 9, i}, 1);
    c.check(list.size() == 64 && !list.contains({7, 9, 0}) && list.contains({7, 9, 64}),
            "the duplicate list holds 64, oldest evicted first");
    list.record({7, 9, 1}, 3);
    c.check(list.size() == 64 && list.nextHopOf({7, 9, 1}) == 3, "re-recording updates in place");
    c.check(!list.contains({7, 8, 1}), "the destination is part of the key (#200)");

    Config cfg;
    cfg.tableCapacity = 4;
    Harness h(0, cfg);
    std::uint32_t id = 1;
    hear(h.router, 1, 1, 1, id);
    hear(h.router, 2, 2, 1, id);
    c.check(h.router.table().size() == 4, "two neighbours fill four cells");
    hear(h.router, 3, 3, 1, id);
    c.check(h.router.table().size() == 4 && h.router.neighbors().size() == 2,
            "a neighbour the table cannot hold is refused whole");

    Config small;
    small.depositRecordSize = 2;
    Harness k(0, small);
    for (std::uint32_t i = 0; i < 3; ++i)
        k.router.onReceive(dataFrame(7, 9, 1, 4, i));
    k.router.onReceive(dataFrame(7, 9, 1, 4, 0));
    c.check(near(k.router.table().get(7, 1), 5.0), "the deposit record is bounded too");
}

}  // namespace termite::core::test
