// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// Trends of Termite's algorithm on swarm-core's discrete-event testbench
// (testbench/swarm-testbench.h; #121), a plain ctest executable. A failure
// here is the algorithm's, not a PHY's or a harness's. Checks are trends and
// bounds with their reasons, never exact counts (swarm-routing/AntHocNet#155).
//
// BenchNode carries out the router's decisions as the ns-3 adapter does:
// - every frame is heard by every neighbour of its sender (promiscuous
//   reception, [R05] §4.2.2), so a unicast goes out as a bench broadcast and
//   the header's next hop says whom it addresses;
// - a unicast whose next hop has gone also takes the bench's unicast, which
//   hands it back through undelivered(), as the MAC's retry limit does: data
//   goes to Router::onUndelivered (#202), control to onLinkLost;
// - linkChanged() is the optional link monitor. Off, the default here, a
//   lost neighbour is noticed only by a failed send or by decay.
#include "../termite-packet.h"
#include "../termite-router.h"

#include "testbench/swarm-testbench.h"
#include "termite-test-support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

namespace tb = swarm::core::testbench;
using swarm::core::NodeAddress;
using swarm::core::RouteAction;
using swarm::core::Time;
using termite::core::Config;
using termite::core::Decision;
using termite::core::kInvalidAddress;
using termite::core::PacketHeader;
using termite::core::PacketKey;
using termite::core::PacketType;
using termite::core::Router;
using termite::core::test::Checker;

namespace {

/// FNV-1a, as swarm-core's testbench digest.
struct Fnv {
    void add(std::uint8_t byte) { value = (value ^ byte) * 0x100000001B3ull; }
    std::uint64_t value = 0xCBF29CE484222325ull;
};

class BenchNode : public tb::INodeAdapter<PacketHeader>, public termite::core::IRouterOutput {
public:
    BenchNode(tb::NodePorts<PacketHeader>& ports, const Config& config, bool linkMonitor)
        : ports_(ports), router_(ports.address(), config, ports.rng(), ports.timers()),
          linkMonitor_(linkMonitor) {
        router_.setOutput(this);
    }

    void start() override { router_.start(); }

    void receive(NodeAddress from, const PacketHeader& h) override {
        std::vector<std::uint8_t> wire;
        termite::core::encodePacket(h, wire);
        for (const std::uint8_t byte : wire)
            headers.add(byte);
        const bool addressedData = h.type == PacketType::Data && h.nextHop == ports_.address();
        if (addressedData) arrival_.insert_or_assign(keyOf(h), from);
        const Decision d = router_.onReceive(h);
        if (addressedData && d.action == RouteAction::Deliver) ++delivered;
        carry(d);
    }
    void undelivered(NodeAddress to, const PacketHeader& h) override {
        if (h.type != PacketType::Data) {
            router_.onLinkLost(to);
            return;
        }
        const auto it = arrival_.find(keyOf(h));
        carry(router_.onUndelivered(h, it == arrival_.end() ? kInvalidAddress : it->second));
    }
    void linkChanged(NodeAddress neighbor, bool up) override {
        if (linkMonitor_ && !up) router_.onLinkLost(neighbor);
    }

    void sendControl(const Decision& d) override { carry(d); }
    void release(NodeAddress /*destination*/, const std::vector<Decision>& ds) override {
        for (const Decision& d : ds)
            carry(d);
    }
    void discard(NodeAddress /*destination*/, std::size_t /*count*/) override {}

    void send(NodeAddress to) { carry(router_.originate(to)); }
    const Router& router() const { return router_; }

    int delivered = 0;                   ///< data packets that ended here
    Fnv headers;                         ///< the wire bytes of every header received, in order
    std::map<PacketKey, int> sentData;   ///< transmissions of each data packet by this node
    std::map<NodeAddress, int> dataVia;  ///< data transmissions to each next hop

private:
    void carry(const Decision& d) {
        if (!d.message) return;
        if (d.action == RouteAction::Broadcast) ports_.broadcast(*d.message);
        if (d.action != RouteAction::Unicast) return;
        if (d.message->type == PacketType::Data) {
            ++sentData[keyOf(*d.message)];
            ++dataVia[d.nextHop];
        }
        ports_.broadcast(*d.message);
        const auto near = ports_.neighbors();
        if (!std::ranges::binary_search(near, d.nextHop)) ports_.unicast(d.nextHop, *d.message);
    }

    tb::NodePorts<PacketHeader>& ports_;
    Router router_;
    bool linkMonitor_;
    std::map<PacketKey, NodeAddress> arrival_;  // of the data addressed here
};

/// A bench network of BenchNodes.
struct Bench {
    explicit Bench(tb::Topology topology, std::uint64_t seed, const Config& config = {},
                   bool linkMonitor = false)
        : net(std::move(topology), tb::NetworkConfig{.seed = seed},
              [](const PacketHeader& h) { return static_cast<std::uint8_t>(h.type); }) {
        net.install([&](tb::NodePorts<PacketHeader>& p) {
            return std::make_unique<BenchNode>(p, config, linkMonitor);
        });
    }
    BenchNode& node(NodeAddress a) { return net.nodeAs<BenchNode>(a); }
    /// `from` sends to `to` every `interval` in [first, last).
    void flow(NodeAddress from, NodeAddress to, Time first, Time last, Time interval) {
        for (int i = 0; first + i * interval < last; ++i)
            net.at(first + i * interval, [this, from, to] { node(from).send(to); });
    }
    /// The headers every node received. The net's own digest covers each
    /// frame's time, endpoints and type, not what its header says.
    std::uint64_t headerDigest() {
        Fnv all;
        for (std::size_t a = 0; a < net.size(); ++a)
            for (int i = 0; i < 8; ++i)
                all.add(static_cast<std::uint8_t>(node(static_cast<NodeAddress>(a)).headers.value >>
                                                  (8 * i)));
        return all.value;
    }
    /// Transmissions of each data packet, all nodes.
    std::map<PacketKey, int> transmissions() {
        std::map<PacketKey, int> all;
        for (std::size_t a = 0; a < net.size(); ++a)
            for (const auto& [key, n] : node(static_cast<NodeAddress>(a)).sentData)
                all[key] += n;
        return all;
    }

    tb::Network<PacketHeader> net;
};

tb::Topology grid(int side) {
    tb::Topology t(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
    for (int n = 0; n < side * side; ++n) {
        if (n % side + 1 < side) t.connect(n, n + 1);
        if (n + side < side * side) t.connect(n, n + side);
    }
    return t;
}

/// The diamond 0 - {1, 2} - 3 with data both ways; at `kBreak` the relay node
/// 0 prefers toward 3 loses both its links, and node 0 stops sending. Seeds
/// are off: node 0 only listens, so nothing but decay (or the link monitor)
/// can tell it that the relay has gone. After `wait` it sends 50 packets.
constexpr Time kBreak = 20.0;
struct Forgetting {
    double atBreak = 0.0;    ///< the largest cell of the relay's row at node 0
    bool decreasing = true;  ///< it only fell, second by second
    Time forgotten = -1.0;   ///< seconds after the break until the row had gone
    int viaDead = 0;         ///< of the 50 packets, how many went to the relay first
    int delivered = 0;       ///< and how many arrived
};
Forgetting forget(std::uint64_t seed, Config config, bool linkMonitor, Time wait) {
    config.seedPeriod = 0.0;
    tb::Topology diamond(4);
    diamond.connect({{0, 1}, {0, 2}, {1, 3}, {2, 3}});
    Bench b(std::move(diamond), seed, config, linkMonitor);
    b.flow(3, 0, 1.0, kBreak + wait + 10.0, 0.2);
    b.flow(0, 3, 1.1, kBreak, 0.2);
    Forgetting f;
    NodeAddress relay = kInvalidAddress;
    double last = 0.0;
    int sentVia = 0;
    int arrived = 0;
    const Router& listener = b.node(0).router();
    const auto largest = [&] {
        double most = 0.0;
        for (NodeAddress d : listener.table().destinations())
            most = std::max(most, listener.table().get(d, relay));
        return most;
    };
    b.net.at(kBreak, [&] {
        relay = listener.table().bestEntry(3).neighbor;
        f.atBreak = last = largest();
        b.net.setLink(0, relay, false);
        b.net.setLink(relay, 3, false);
    });
    for (Time t = 0.5; t < wait; t += 1.0) {
        b.net.at(kBreak + t, [&, t] {
            const double now = largest();
            f.decreasing = f.decreasing && now <= last;
            last = now;
            if (f.forgotten < 0.0 && listener.neighbors().count(relay) == 0) f.forgotten = t;
        });
    }
    b.net.at(kBreak + wait - 0.01, [&] {
        sentVia = b.node(0).dataVia[relay];
        arrived = b.node(3).delivered;
    });
    b.flow(0, 3, kBreak + wait, kBreak + wait + 4.95, 0.1);
    b.net.run(kBreak + wait + 10.0);
    f.viaDead = b.node(0).dataVia[relay] - sentVia;
    f.delivered = b.node(3).delivered - arrived;
    return f;
}

/// Eq. 4.2 forgets a neighbour that went silent, and eq. 4.3 then stops
/// choosing it; without decay it is chosen for good.
void decayForgets(Checker& c) {
    Config still;
    still.decayRate = 0.0;
    int stillViaDead = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const Config cfg;
        const Forgetting f = forget(seed, cfg, false, 60.0);
        c.check(f.atBreak > cfg.pheromoneFloor, "the relay carried some of the flow");
        c.check(f.decreasing, "pheromone through a silent neighbour only falls");
        // The row's largest cell decays to the floor in ln(P / floor) / τ
        // periods; two more for the partial first period and the sampling.
        const double periods = std::log(f.atBreak / cfg.pheromoneFloor) / cfg.decayRate;
        c.check(f.forgotten >= 0.0 && f.forgotten <= (periods + 2.0) * cfg.decayPeriod,
                "its row goes once the largest cell has decayed to the floor, no later");
        c.check(f.viaDead == 0, "and no data is sent to it");
        c.check(f.delivered >= 45, "the other relay carries the flow (50 sent)");
        // The link monitor, where there is one, does not wait for decay.
        const Time told = forget(seed, cfg, true, 60.0).forgotten;
        c.check(told >= 0.0 && told <= 0.5, "a reported loss removes the row at once");
        const Forgetting s = forget(seed, still, false, 60.0);
        c.check(s.forgotten < 0.0, "without decay the row stays");
        stillViaDead += s.viaDead;
    }
    c.check(stillViaDead > 0, "and data is still sent to the dead neighbour");
}

/// A 6-node line cut in the middle: a packet that cannot get through is
/// dropped where it is (the default), or with the bounce walks back and forth
/// until its TTL is spent, never longer.
void deadEndBounded(Checker& c) {
    const auto longest = [](std::uint64_t seed, bool bounce) {
        Config cfg;
        cfg.deadEndBounce = bounce;
        Bench b(tb::Topology::line(6), seed, cfg);
        b.flow(0, 5, 35.0, 60.0, 0.5);  // after the first seeds: every link known
        b.flow(5, 0, 35.2, 60.0, 0.5);
        b.net.linkAt(50.0, 2, 3, false);
        b.net.run(65.0);
        int most = 0;
        for (const auto& [key, n] : b.transmissions())
            most = std::max(most, n);
        return most;
    };
    int dropped = 0;
    int bounced = 0;
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        // Every transmission costs a TTL hop, a bounce and a resend included.
        const int ttl = Config{}.dataTtl;
        const int off = longest(seed, false);
        const int on = longest(seed, true);
        c.check(off <= ttl && on <= ttl, "no packet is sent more often than its TTL allows");
        dropped = std::max(dropped, off);
        bounced = std::max(bounced, on);
    }
    // Five hops end to end; at most one more for a resend after the break.
    c.check(dropped <= 6, "without the bounce a packet goes one way, then ends");
    c.check(bounced > 6, "with it some packet goes back and forth");
}

/// Nobody lays a trail: hellos, seeds and route requests are enough for a
/// fresh grid to deliver, on every seed. The bench loses no frame, so what is
/// missing is the algorithm's own: dead ends, duplicates, unanswered requests.
/// The bound, three quarters, leaves room for them and fails well before a
/// network that no longer discovers routes.
void freshNetworkDelivers(Checker& c) {
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        Bench b(grid(4), seed);
        b.flow(0, 15, 2.0, 42.0, 0.25);
        b.flow(15, 0, 2.1, 42.0, 0.25);
        b.net.run(45.0);
        const int got = b.node(15).delivered + b.node(0).delivered;
        c.check(got > 240, "three quarters arrive (320 sent)");
        c.check(b.net.events().refused() == 0, "no storm fills the event queue");
    }
}

void deterministic(Checker& c) {
    struct Digests {
        std::uint64_t events, headers;
    };
    const auto digest = [](std::uint64_t seed, const Config& config = {}) {
        Bench b(grid(4), seed, config);
        b.flow(0, 15, 2.0, 12.0, 0.25);
        b.flow(15, 0, 2.1, 12.0, 0.25);
        b.net.linkAt(6.0, 0, 1, false);
        b.net.run(40.0);
        return Digests{b.net.digest(), b.headerDigest()};
    };
    const Digests one = digest(1);
    const Digests again = digest(1);
    c.check(one.events == again.events, "the same seed gives the same events");
    c.check(one.headers == again.headers, "and the same bytes in every header");
    const Digests two = digest(2);
    c.check(one.events != two.events && one.headers != two.headers, "another seed others");

    // A data TTL one higher expires nowhere here, so every frame goes out at
    // the same time between the same nodes: only the header digest sees it.
    Config longer;
    ++longer.dataTtl;
    const Digests ttl = digest(1, longer);
    c.check(ttl.events == one.events, "a TTL that never runs out changes no event");
    c.check(ttl.headers != one.headers, "but the header digest tells the runs apart");
}

}  // namespace

int main() {
    const struct {
        const char* name;
        void (*run)(Checker&);
    } tests[] = {
        {"trend: decay forgets a silent neighbour", decayForgets},
        {"trend: a dead end stays bounded by the TTL", deadEndBounded},
        {"trend: a fresh network delivers", freshNetworkDelivers},
        {"determinism: same seed, same digest", deterministic},
    };
    int failed = 0;
    for (const auto& t : tests) {
        Checker c;
        t.run(c);
        for (const auto& f : c.failures())
            std::printf("FAIL %s: %s\n", t.name, f.c_str());
        if (!c.failures().empty()) ++failed;
    }
    std::printf("%d failed\n", failed);
    return failed == 0 ? 0 : 1;
}
