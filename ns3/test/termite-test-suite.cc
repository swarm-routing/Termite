// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// `test.py -s termite`. Needs ns-3.42+ (scoped TestCase::Duration).
//
// - core/'s tests (core/test/), one TestCase each, so the debug and sanitized
//   legs run them inside ns-3 as core.yml runs them alone;
// - the ns-3 header codec: roundtrip through a Packet, and a seeded fuzz of
//   the reader a received data packet goes through (org rule 3);
// - the adapter on static 802.11b topologies. Hellos (#201) introduce
//   neighbours in the first 0.2 s; most tests then lay trails or neighbours
//   as packets of those nodes would, with raw frames sent through packet
//   sockets (real frames, through the receivers' RouteInput and their
//   neighbours' promiscuous reception). Hello and seed on a fresh grid with
//   no traffic, hellos stopping and restarting, and a fuzz of the control
//   reader on the air (#201). Then: data
//   delivered over the trail with the header on the air and off the
//   delivered payload, the reply over the trail the data laid, route
//   discovery (RREQ and RREP, one hop at a time at IPv4 TTL 1; #200, #156)
//   delivering to a node that never sent, on a chain and a diamond, data for
//   an unknown destination held and dropped at the rreq timeout, an overheard
//   frame depositing once, multipath forwarding (eq. 4.3);
// - determinism: the same seed gives the same decision trace, another seed
//   another (org rule 5).
// Through the include path (core/, resolved past the contrib link), not
// "../../core/...": gcov would collapse that beside the link, not its target.
#include "termite-config.h"
#include "test/termite-core-tests.h"
#include "../model/termite-header.h"

#ifdef TERMITE_ROUTING_BENCH
#include "termite-bench-test.h"
#endif

#include "ns3/boolean.h"
#include "ns3/double.h"
#include "ns3/inet-socket-address.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/ipv4-l3-protocol.h"
#include "ns3/mobility-helper.h"
#include "ns3/mobility-model.h"
#include "ns3/packet-socket-address.h"
#include "ns3/simple-channel.h"
#include "ns3/simple-net-device.h"
#include "ns3/simulator.h"
#include "ns3/socket.h"
#include "ns3/swarm-core-module.h"
#include "ns3/termite-helper.h"
#include "ns3/termite-routing-protocol.h"
#include "ns3/test.h"
#include "ns3/udp-header.h"
#include "ns3/udp-socket-factory.h"
#include "ns3/uinteger.h"
#include "ns3/wifi-helper.h"
#include "ns3/yans-wifi-helper.h"

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace ns3;
using swarm::core::RouteAction;
using ::termite::core::PacketHeader;
using ::termite::core::PacketType;

namespace {

/// One core/ test function, its failures reported through ns-3.
class TermiteCoreTestCase : public TestCase {
public:
    explicit TermiteCoreTestCase(const ::termite::core::test::NamedTest& t)
        : TestCase(std::string("core: ") + t.name), m_test(t) {}

private:
    void DoRun() override {
        ::termite::core::test::Checker c;
        m_test.run(c);
        // Each failure prints as "got <file:line: check>, expected ''".
        for (const auto& f : c.failures()) {
            NS_TEST_EXPECT_MSG_EQ(f, std::string(), "core check failed");
        }
    }

    ::termite::core::test::NamedTest m_test;
};

constexpr uint8_t kUdp = 17;  ///< the header rides after the UDP header
constexpr uint8_t kTcp = 6;   ///< any other transport: the header rides in front

std::vector<uint8_t> Bytes(Ptr<const Packet> p) {
    std::vector<uint8_t> b(p->GetSize());
    p->CopyData(b.data(), static_cast<uint32_t>(b.size()));
    return b;
}

Ptr<Packet> FromBytes(const std::vector<uint8_t>& b) {
    if (b.empty()) return Create<Packet>();  // data() may be null
    return Create<Packet>(b.data(), static_cast<uint32_t>(b.size()));
}

class HeaderRoundtripTestCase : public TestCase {
public:
    HeaderRoundtripTestCase() : TestCase("header: TermiteHeader roundtrip through a Packet") {}

private:
    void DoRun() override {
        const std::vector<PacketHeader> headers{
            {PacketType::Data, 0x0A010001, 0x0A010004, 0x0A010002, 0x0A010003, 1, 32},
            {PacketType::RouteReply, -2, 0x7FFFFFFF, 1, 2, 0xFFFFFFFFu, 0},
        };
        const Ptr<Packet> payload = Create<Packet>(64);
        for (const PacketHeader& h : headers) {
            Ptr<Packet> p = ns3::termite::AddPacketHeader(payload, kTcp, h);
            NS_TEST_ASSERT_MSG_EQ(p->GetSize(), ::termite::core::kPacketWireSize + 64,
                                  "the header in front of the payload");
            NS_TEST_EXPECT_MSG_EQ(Bytes(p)[0], ::termite::core::kPacketWireVersion,
                                  "leading version byte");
            const auto read = ns3::termite::ReadPacketHeader(p, kTcp);
            NS_TEST_ASSERT_MSG_EQ(read.has_value(), true, "reads");
            NS_TEST_EXPECT_MSG_EQ((*read == h), true, "same header back");
            NS_TEST_EXPECT_MSG_EQ(ns3::termite::StripPacketHeader(p, kTcp)->GetSize(), 64u,
                                  "stripped back to the payload");
            ns3::termite::TermiteHeader th;
            NS_TEST_EXPECT_MSG_EQ(p->Copy()->RemoveHeader(th), ::termite::core::kPacketWireSize,
                                  "RemoveHeader consumes the header");
            NS_TEST_EXPECT_MSG_EQ(th.IsValid(), true, "header valid");
            NS_TEST_EXPECT_MSG_EQ((th.Get() == h), true, "same header through TermiteHeader");
        }
        // The core's byte layout, little endian (core/termite-packet.h).
        const auto b = Bytes(ns3::termite::AddPacketHeader(Create<Packet>(), kTcp, headers[0]));
        const std::vector<uint8_t> want{1,    1,    0x01, 0x00, 0x01, 0x0A, 0x04, 0x00,
                                        0x01, 0x0A, 0x02, 0x00, 0x01, 0x0A, 0x03, 0x00,
                                        0x01, 0x0A, 1,    0,    0,    0,    32};
        NS_TEST_EXPECT_MSG_EQ((b == want), true, "wire layout");
        // A wrong version: refused, and invalid through the header.
        std::vector<uint8_t> bad = want;
        bad[0] = ::termite::core::kPacketWireVersion + 1;
        NS_TEST_EXPECT_MSG_EQ(ns3::termite::ReadPacketHeader(FromBytes(bad), kTcp).has_value(),
                              false, "a wrong version is refused");
        ns3::termite::TermiteHeader th;
        FromBytes(bad)->RemoveHeader(th);
        NS_TEST_EXPECT_MSG_EQ(th.IsValid(), false, "a wrong version is invalid");

        // In a UDP datagram the header rides right after the UDP header, so the
        // ports after the IPv4 header stay the datagram's own (#95).
        Ptr<Packet> datagram = Create<Packet>(64);
        UdpHeader udp;
        udp.SetSourcePort(49153);
        udp.SetDestinationPort(9);
        datagram->AddHeader(udp);
        const std::vector<uint8_t> original = Bytes(datagram);
        Ptr<Packet> on = ns3::termite::AddPacketHeader(datagram, kUdp, headers[0]);
        NS_TEST_ASSERT_MSG_EQ(on->GetSize(), 8 + ::termite::core::kPacketWireSize + 64,
                              "UDP + Termite + data");
        const auto bytes = Bytes(on);
        UdpHeader first;
        on->PeekHeader(first);
        NS_TEST_EXPECT_MSG_EQ(first.GetSourcePort(), 49153, "the source port reads as before");
        NS_TEST_EXPECT_MSG_EQ(first.GetDestinationPort(), 9, "the data port reads as before");
        NS_TEST_EXPECT_MSG_EQ(((uint32_t{bytes[4]} << 8) | bytes[5]), on->GetSize(),
                              "the UDP length covers the header it carries");
        NS_TEST_EXPECT_MSG_EQ(bytes[8], ::termite::core::kPacketWireVersion,
                              "the header's version byte at byte 8");
        const auto read = ns3::termite::ReadPacketHeader(on, kUdp);
        NS_TEST_ASSERT_MSG_EQ(read.has_value(), true, "reads after the UDP header");
        NS_TEST_EXPECT_MSG_EQ((*read == headers[0]), true, "same header back");
        NS_TEST_EXPECT_MSG_EQ((Bytes(ns3::termite::StripPacketHeader(on, kUdp)) == original), true,
                              "stripped back to the datagram, byte for byte");
        NS_TEST_EXPECT_MSG_EQ(ns3::termite::ReadPacketHeader(datagram, kUdp).has_value(), false,
                              "a plain datagram has no header");
        NS_TEST_EXPECT_MSG_EQ(
            ns3::termite::ReadPacketHeader(FromBytes(std::vector<uint8_t>(7, 1)), kUdp).has_value(),
            false, "shorter than a UDP header");

        // A first fragment keeps its whole datagram's UDP length (#98).
        const Ptr<Packet> firstPart = datagram->CreateFragment(0, 40);
        const Ptr<Packet> firstOn = ns3::termite::AddPacketHeader(firstPart, kUdp, headers[0]);
        const auto onAir = Bytes(firstOn);
        NS_TEST_EXPECT_MSG_EQ(((uint32_t{onAir[4]} << 8) | onAir[5]), on->GetSize(),
                              "the datagram's length and the header's");
        NS_TEST_EXPECT_MSG_EQ(
            (Bytes(ns3::termite::StripPacketHeader(firstOn, kUdp)) == Bytes(firstPart)), true,
            "stripped back, byte for byte");

        // ns-3's Serialize writes the core codec's bytes (#90).
        for (const PacketHeader& h : headers) {
            std::vector<uint8_t> core;
            ::termite::core::encodePacket(h, core);
            Ptr<Packet> p = Create<Packet>();
            p->AddHeader(ns3::termite::TermiteHeader(h));
            NS_TEST_EXPECT_MSG_EQ((Bytes(p) == core), true, "the bytes of encodePacket");
        }
        CheckFrames(on, headers[0]);
    }

    /// The promiscuous handler's reader on whole IPv4 frames (#42): `datagram`
    /// carries `h` after its UDP header.
    void CheckFrames(Ptr<const Packet> datagram, const PacketHeader& h) {
        const auto frame = [&](uint16_t fragmentOffset) {
            Ipv4Header ip;
            ip.SetSource(Ipv4Address("10.1.1.1"));
            ip.SetDestination(ToIpv4Address(h.destination));
            ip.SetProtocol(kUdp);
            ip.SetPayloadSize(static_cast<uint16_t>(datagram->GetSize()));
            ip.SetFragmentOffset(fragmentOffset);
            Ptr<Packet> p = datagram->Copy();
            p->AddHeader(ip);
            return p;
        };
        const auto read = [](const std::vector<uint8_t>& b) {
            return ns3::termite::ReadFrameHeader(FromBytes(b));
        };
        const auto whole = ns3::termite::ReadFrameHeader(frame(0));
        NS_TEST_ASSERT_MSG_EQ(whole.has_value(), true, "reads from a whole frame");
        NS_TEST_EXPECT_MSG_EQ((*whole == h), true, "same header back");
        // In a later fragment the header is at the front of the payload, never
        // read after what would be a UDP header in a first one (#98).
        for (uint16_t offset : {8, 256 * 8, 1480}) {
            NS_TEST_EXPECT_MSG_EQ(ns3::termite::ReadFrameHeader(frame(offset)).has_value(), false,
                                  "a later fragment's header is not after 8 bytes");
            Ipv4Header ip;
            Ptr<Packet> later = frame(offset);
            later->RemoveHeader(ip);
            later->RemoveAtStart(8);  // the header now comes first
            later->AddHeader(ip);
            const auto front = ns3::termite::ReadFrameHeader(later);
            NS_TEST_ASSERT_MSG_EQ(front.has_value(), true, "but at the front");
            NS_TEST_EXPECT_MSG_EQ((*front == h), true, "same header back");
            // Payload that reads as a header is not one: another destination,
            // or a control type, which would schedule a reply.
            PacketHeader elsewhere = h;
            elsewhere.destination = h.source;
            PacketHeader hello = h;
            hello.type = PacketType::Hello;
            for (const PacketHeader& lookalike : {elsewhere, hello}) {
                Ptr<Packet> p = Create<Packet>(16);
                p->AddHeader(ns3::termite::TermiteHeader(lookalike));
                p->AddHeader(ip);
                NS_TEST_EXPECT_MSG_EQ(ns3::termite::ReadFrameHeader(p).has_value(), false,
                                      "a lookalike in a later fragment is payload");
            }
        }
        std::vector<uint8_t> bytes = Bytes(frame(0));
        // The longest IPv4 header (IHL 15): 40 bytes of options in front of UDP.
        std::vector<uint8_t> options = bytes;
        options[0] = 0x4F;
        options.insert(options.begin() + 20, 40, 1);
        const auto behind = read(options);
        NS_TEST_ASSERT_MSG_EQ(behind.has_value(), true, "reads behind IPv4 options");
        NS_TEST_EXPECT_MSG_EQ((*behind == h), true, "same header back");
        for (uint8_t versionIhl : {0x65, 0x44, 0x40}) {
            std::vector<uint8_t> bad = bytes;
            bad[0] = versionIhl;
            NS_TEST_EXPECT_MSG_EQ(read(bad).has_value(), false,
                                  "another IP version or an impossible IHL is refused");
        }
        const std::size_t end = 20 + 8 + ::termite::core::kPacketWireSize;
        for (std::size_t n = 0; n < end; ++n) {
            const std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + static_cast<long>(n));
            NS_TEST_EXPECT_MSG_EQ(read(cut).has_value(), false, "a truncated frame is refused");
        }
        bytes.resize(end);
        NS_TEST_EXPECT_MSG_EQ(read(bytes).has_value(), true, "nothing after the header is read");
    }
};

/// SplitMix64, as core/'s tests: the same bytes on every platform.
uint64_t Mix(uint64_t& s) {
    uint64_t z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

class HeaderFuzzTestCase : public TestCase {
public:
    HeaderFuzzTestCase() : TestCase("header: seeded fuzz of the data-packet header reader") {}

private:
    void DoRun() override {
        uint64_t s = 0x7E57;
        std::vector<uint8_t> valid;
        ::termite::core::encodePacket({PacketType::Data, 7, 9, 3, 4, 42, 30}, valid);
        uint32_t accepted = 0;
        for (int i = 0; i < 4000; ++i) {
            std::vector<uint8_t> b;
            if (i % 2 == 0) {
                // Random bytes, 0 to 40 long.
                b.resize(Mix(s) % 41);
                for (auto& x : b)
                    x = static_cast<uint8_t>(Mix(s));
                if (!b.empty() && i % 4 == 0) b[0] = ::termite::core::kPacketWireVersion;
            } else {
                // A valid header with one byte changed, cut short or followed by a payload.
                b = valid;
                b[Mix(s) % b.size()] = static_cast<uint8_t>(Mix(s));
                const uint64_t shape = Mix(s) % 3;
                if (shape == 1) b.resize(Mix(s) % b.size());
                if (shape == 2) b.resize(b.size() + Mix(s) % 16, static_cast<uint8_t>(Mix(s)));
            }
            const auto h = ns3::termite::ReadPacketHeader(FromBytes(b), kTcp);
            if (!h) continue;
            ++accepted;
            // Whatever is accepted is one canonical header followed by the rest.
            NS_TEST_ASSERT_MSG_GT_OR_EQ(b.size(), ::termite::core::kPacketWireSize, "size");
            std::vector<uint8_t> again;
            ::termite::core::encodePacket(*h, again);
            NS_TEST_ASSERT_MSG_EQ(
                (std::vector<uint8_t>(b.begin(), b.begin() + again.size()) == again), true,
                "accepted bytes re-encode identically");
        }
        NS_TEST_EXPECT_MSG_GT(accepted, 0u, "the fuzz reaches the accepting path");
        NS_TEST_EXPECT_MSG_EQ(ns3::termite::ReadPacketHeader(Create<Packet>(), kTcp).has_value(),
                              false, "empty payload");
        std::vector<uint8_t> type = valid;
        type[1] = 6;
        NS_TEST_EXPECT_MSG_EQ(ns3::termite::ReadPacketHeader(FromBytes(type), kTcp).has_value(),
                              false, "unknown type");
        std::vector<uint8_t> shortened(valid.begin(), valid.end() - 1);
        NS_TEST_EXPECT_MSG_EQ(
            ns3::termite::ReadPacketHeader(FromBytes(shortened), kTcp).has_value(), false,
            "one byte short");
    }
};

// --- the adapter on static topologies ---------------------------------------------

constexpr uint16_t kDataPort = 9;
constexpr uint16_t kTrailPort = 7;  ///< where the trail-laying frames end; a discarding sink
constexpr uint32_t kPayload = 64;
constexpr uint16_t kIpv4EtherType = 0x0800;

/// A static 802.11b network with Termite on every node, packet sockets to lay
/// trails, a data sink on every node, and a trace of every data decision.
class Net {
public:
    /// `first` is the host part of node 0's address in 10.1.<subnet>.0/24.
    Net(const std::vector<Vector>& positions, uint32_t seed, const char* subnet = "10.1.1.0",
        const char* first = "0.0.0.1", bool observe = false,
        const std::function<void(TermiteHelper&)>& configure = {}) {
        SwarmCoreSeed(seed);
        m_nodes.Create(positions.size());
        MobilityHelper mobility;
        Ptr<ListPositionAllocator> pos = CreateObject<ListPositionAllocator>();
        for (const Vector& v : positions)
            pos->Add(v);
        mobility.SetPositionAllocator(pos);
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(m_nodes);

        WifiHelper wifi;
        wifi.SetStandard(WIFI_STANDARD_80211b);
        wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode",
                                     StringValue("DsssRate2Mbps"), "ControlMode",
                                     StringValue("DsssRate1Mbps"));
        YansWifiChannelHelper channel;
        channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
        channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                                   DoubleValue(250.0));
        YansWifiPhyHelper phy;
        phy.SetChannel(channel.Create());
        WifiMacHelper mac;
        mac.SetType("ns3::AdhocWifiMac");
        m_devs = wifi.Install(phy, mac, m_nodes);

        TermiteHelper termite;
        if (configure) configure(termite);  // the protocol's attributes (#100)
        termite.Install(m_nodes);           // the IPv4 stack brings the packet-socket factory
        Ipv4AddressHelper a;
        a.SetBase(subnet, "255.255.255.0", first);
        m_ifs = a.Assign(m_devs);
        // Every stream pinned, so a second run in this process draws as the first.
        int64_t stream = termite.AssignStreams(m_nodes, 0);
        stream += WifiHelper::AssignStreams(m_devs, stream);
        InternetStackHelper().AssignStreams(m_nodes, stream);

        received.assign(positions.size(), 0);
        for (uint32_t i = 0; i < m_nodes.GetN(); ++i) {
            Proto(i)->TraceConnect("Data", std::to_string(i), MakeCallback(&Net::Data, this));
            if (observe) {
                // The base's trace sources (#41); they only read.
                auto p = Proto(i);
                p->TraceConnectWithoutContext("RouteChanged",
                                              MakeCallback(&Net::RouteChanged, this));
                p->TraceConnectWithoutContext("DataDecision",
                                              MakeCallback(&Net::DataDecision, this));
                p->TraceConnectWithoutContext("StateSize", MakeCallback(&Net::StateSize, this));
                p->TraceConnectWithoutContext("ControlTx", MakeCallback(&Net::ControlTx, this));
                p->TraceConnectWithoutContext("ControlRx", MakeCallback(&Net::ControlRx, this));
            }
            for (uint16_t port : {kDataPort, kTrailPort}) {
                Ptr<Socket> s = Socket::CreateSocket(m_nodes.Get(i), UdpSocketFactory::GetTypeId());
                s->Bind(InetSocketAddress(Ipv4Address::GetAny(), port));
                s->SetIpRecvTtl(true);
                if (port == kDataPort) {
                    s->SetRecvCallback(MakeBoundCallback(&Net::Receive, this, i));
                } else {
                    s->SetRecvCallback(MakeCallback(&Net::Discard));
                }
                m_sockets.push_back(s);
            }
        }
    }

    ~Net() {
        for (auto& s : m_sockets)
            s->Close();
        m_sockets.clear();
        Simulator::Destroy();
    }

    Ptr<ns3::termite::RoutingProtocol> Proto(uint32_t i) const {
        return m_nodes.Get(i)->GetObject<ns3::termite::RoutingProtocol>();
    }
    Ipv4Address Addr(uint32_t i) const { return m_ifs.GetAddress(i); }
    /// At `at`, node `i` jumps to `where`.
    void Move(double at, uint32_t i, Vector where) {
        Ptr<MobilityModel> m = m_nodes.Get(i)->GetObject<MobilityModel>();
        Simulator::Schedule(Seconds(at), [m, where] { m->SetPosition(where); });
    }
    /// Node `i`'s device takes packets of at most `mtu` bytes.
    void SetMtu(uint32_t i, uint16_t mtu) { m_devs.Get(i)->SetMtu(mtu); }
    /// At `at`, node `i` shuts down, crashes or starts (its protocol, IPv4
    /// interfaces and radio; #92).
    void Lifecycle(double at, uint32_t i, SwarmLifecycleOp op) {
        SwarmLifecycleHelper().Schedule(Seconds(at), m_nodes.Get(i), op);
    }
    /// True when node `i` holds pheromone for `destination` through any node.
    bool Knows(uint32_t i, uint32_t destination) const {
        for (uint32_t k = 0; k < m_nodes.GetN(); ++k) {
            if (Proto(i)->Pheromone(Addr(destination), Addr(k)) > 0.0) return true;
        }
        return false;
    }
    uint32_t Size() const { return m_nodes.GetN(); }
    Ptr<Ipv4L3Protocol> L3(uint32_t i) const { return m_nodes.Get(i)->GetObject<Ipv4L3Protocol>(); }

    /// At `at`, node `from` sends the frame a Termite node would: `h` right
    /// after the UDP header of a datagram to kTrailPort, in an IPv4 packet from h.source to
    /// h.destination, to node `to`'s MAC address. No routing at `from`.
    void Lay(double at, uint32_t from, uint32_t to, const PacketHeader& h, uint8_t ipTtl = 64) {
        Simulator::Schedule(Seconds(at), &Net::SendRaw, this, from, to, h, ipTtl);
    }

    /// At `at`, node `from` sends `bytes` as the payload of a UDP datagram on
    /// Termite's control port to node `to`: what its control socket reads.
    void Control(double at, uint32_t from, uint32_t to, const std::vector<uint8_t>& bytes) {
        Simulator::Schedule(Seconds(at), &Net::SendControlBytes, this, from, to, bytes);
    }

    /// Node `from` sends `count` data packets of kPayload bytes to `to`.
    void Send(double at, double interval, uint32_t count, uint32_t from, Ipv4Address to,
              uint32_t payload = kPayload) {
        Ptr<Socket> s = Socket::CreateSocket(m_nodes.Get(from), UdpSocketFactory::GetTypeId());
        m_sockets.push_back(s);
        for (uint32_t k = 0; k < count; ++k) {
            Simulator::Schedule(Seconds(at + interval * k), &Net::SendData, this, s, to, payload);
        }
    }

    void Run(double until) {
        Simulator::Stop(Seconds(until));
        Simulator::Run();
    }

    ::termite::core::NodeAddress Core(uint32_t i) const { return ToNodeAddress(Addr(i)); }

    std::vector<std::string> trace;     ///< every data decision, in order
    std::vector<uint32_t> received;     ///< data packets received per node
    std::set<uint32_t> ttls;            ///< IPv4 TTLs data packets arrived with
    std::set<uint32_t> sizes;           ///< sizes of the received data payloads
    std::vector<uint8_t> actions;       ///< RouteAction of each decision, in order
    std::vector<uint32_t> actionNodes;  ///< the node of each decision
    // The base's trace sources, when the run connected them (#41).
    uint32_t routeAdded = 0;
    std::set<Ipv4Address> routeRemovedVia;  ///< next hops of removed pheromone cells
    uint32_t dataDecisions = 0;
    uint32_t stateSizes = 0;
    uint32_t controlEvents = 0;      ///< ControlTx and ControlRx events
    std::set<uint8_t> controlKinds;  ///< the kinds they named

private:
    void SendRaw(uint32_t from, uint32_t to, PacketHeader h, uint8_t ipTtl) {
        Ptr<Packet> p = Create<Packet>(8);
        UdpHeader udp;
        udp.SetSourcePort(kTrailPort);
        udp.SetDestinationPort(kTrailPort);
        p->AddHeader(udp);
        p = ns3::termite::AddPacketHeader(p, kUdp, h);
        Ipv4Header ip;
        ip.SetSource(ToIpv4Address(h.source));
        ip.SetDestination(ToIpv4Address(h.destination));
        ip.SetProtocol(17);
        ip.SetTtl(ipTtl);
        ip.SetPayloadSize(p->GetSize());
        p->AddHeader(ip);
        Transmit(from, to, p);
    }

    void SendControlBytes(uint32_t from, uint32_t to, std::vector<uint8_t> bytes) {
        Ptr<Packet> p = bytes.empty()
                            ? Create<Packet>()
                            : Create<Packet>(bytes.data(), static_cast<uint32_t>(bytes.size()));
        UdpHeader udp;
        udp.SetSourcePort(ns3::termite::RoutingProtocol::kTermitePort);
        udp.SetDestinationPort(ns3::termite::RoutingProtocol::kTermitePort);
        p->AddHeader(udp);
        Ipv4Header ip;
        ip.SetSource(Addr(from));
        ip.SetDestination(Addr(to));
        ip.SetProtocol(17);
        ip.SetTtl(1);
        ip.SetPayloadSize(p->GetSize());
        p->AddHeader(ip);
        Transmit(from, to, p);
    }

    /// Node `from` puts IPv4 packet `p` on the air, to node `to`'s MAC address.
    void Transmit(uint32_t from, uint32_t to, Ptr<Packet> p) {
        Ptr<NetDevice> dev = m_devs.Get(from);
        Ptr<Socket> s = Socket::CreateSocket(m_nodes.Get(from),
                                             TypeId::LookupByName("ns3::PacketSocketFactory"));
        PacketSocketAddress addr;
        addr.SetSingleDevice(dev->GetIfIndex());
        addr.SetPhysicalAddress(m_devs.Get(to)->GetAddress());
        addr.SetProtocol(kIpv4EtherType);
        s->Bind(addr);
        s->SendTo(p, 0, addr);
        m_sockets.push_back(s);
    }

    void SendData(Ptr<Socket> s, Ipv4Address to, uint32_t payload) {
        s->SendTo(Create<Packet>(payload), 0, InetSocketAddress(to, kDataPort));
    }

    static void Receive(Net* net, uint32_t node, Ptr<Socket> s) {
        while (Ptr<Packet> p = s->Recv()) {
            ++net->received[node];
            net->sizes.insert(p->GetSize());
            SocketIpTtlTag ttl;
            if (p->PeekPacketTag(ttl)) net->ttls.insert(ttl.GetTtl());
        }
    }

    static void Discard(Ptr<Socket> s) {
        while (s->Recv()) {
        }
    }

    void RouteChanged(Ipv4Address, Ipv4Address next, bool added) {
        if (added) {
            ++routeAdded;
        } else {
            routeRemovedVia.insert(next);
        }
    }
    void DataDecision(Ipv4Address, swarm::core::RouteAction) { ++dataDecisions; }
    void StateSize(uint32_t, uint32_t) { ++stateSizes; }
    void ControlTx(uint8_t kind, bool, uint32_t) {
        ++controlEvents;
        controlKinds.insert(kind);
    }
    void ControlRx(uint8_t kind, uint32_t) {
        ++controlEvents;
        controlKinds.insert(kind);
    }

    void Data(std::string node, Ipv4Address source, uint32_t id, uint8_t action, Ipv4Address next) {
        std::ostringstream os;
        os << Simulator::Now().GetNanoSeconds() << " n" << node << " src=" << source << " id=" << id
           << " action=" << int{action} << " next=" << next;
        trace.push_back(os.str());
        actions.push_back(action);
        actionNodes.push_back(static_cast<uint32_t>(std::stoul(node)));
    }

    NodeContainer m_nodes;
    NetDeviceContainer m_devs;
    Ipv4InterfaceContainer m_ifs;
    std::vector<Ptr<Socket>> m_sockets;
};

/// A trail-laying header: the frame `prev` sends `next`, of a packet `source`
/// sent to `next` (the frame ends there).
PacketHeader Trail(const Net& n, uint32_t source, uint32_t prev, uint32_t next, uint32_t id,
                   uint8_t ttl) {
    return {PacketType::Data, n.Core(source), n.Core(next), n.Core(prev), n.Core(next), id, ttl};
}

constexpr uint32_t kTrailId = 0xF0000000u;  ///< above any ID a node's own packets reach here

/// Ipv4L3Protocol "Tx": keeps the first UDP packet sent on a radio interface
/// (interface 0 is the loopback), IPv4 header included.
void FirstDataTx(std::vector<uint8_t>* out, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
    if (iface == 0 || !out->empty()) return;
    Ipv4Header ip;
    p->PeekHeader(ip);
    if (ip.GetProtocol() == 17) *out = Bytes(p);
}

/// Ipv4L3Protocol "Tx" on every interface, classified as routing-bench's
/// control count does (swarm-routing/ns3-tools `routing-bench-run.cc`
/// CountControlTx): a UDP packet whose first fragment's UDP destination port,
/// read right after the IPv4 header, is not the data port is control (#95).
/// Termite's own control packets are left out: the count is of data hops.
struct TxCount {
    uint32_t udp = 0;      ///< UDP packets sent on a radio interface, not Termite control
    uint32_t control = 0;  ///< of them, what routing-bench would count as control
};
void CountTx(TxCount* c, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
    if (iface == 0) return;  // the loopback is no hop
    Ptr<Packet> q = p->Copy();
    Ipv4Header ip;
    q->RemoveHeader(ip);
    if (ip.GetProtocol() != 17 || ip.GetFragmentOffset() != 0) return;
    UdpHeader udp;
    q->PeekHeader(udp);
    // Termite's own control packets (hello, seed, RREQ, RREP) are control by
    // right; what is counted here is the data.
    constexpr uint16_t port = ns3::termite::RoutingProtocol::kTermitePort;
    if (udp.GetSourcePort() == port && udp.GetDestinationPort() == port) return;
    ++c->udp;
    if (udp.GetDestinationPort() != kDataPort) ++c->control;
}

/// Ipv4L3Protocol "Drop": counts the drops a routing protocol reported.
void RouteDrop(uint32_t* drops, const Ipv4Header&, Ptr<const Packet>, Ipv4L3Protocol::DropReason r,
               Ptr<Ipv4>, uint32_t) {
    if (r == Ipv4L3Protocol::DROP_ROUTE_ERROR) ++*drops;
}

class ChainTestCase : public TestCase {
public:
    ChainTestCase()
        : TestCase("adapter: data and reply over the trail on a 4-node chain, header on the air") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}, {600, 0, 0}}, 1);
        // A trail towards node 3, as one of its packets would lay it: 3 -> 2 -> 1 -> 0.
        n.Lay(0.1, 3, 2, Trail(n, 3, 3, 2, kTrailId, 32));
        n.Lay(0.2, 2, 1, Trail(n, 3, 2, 1, kTrailId, 31));
        n.Lay(0.3, 1, 0, Trail(n, 3, 1, 0, kTrailId, 30));
        // The first data frame node 0 puts on the air (interface 1; 0 is the loopback).
        std::vector<uint8_t> firstTx;
        n.L3(0)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&FirstDataTx, &firstTx));
        uint32_t routeDrops = 0;
        n.L3(0)->TraceConnectWithoutContext("Drop", MakeBoundCallback(&RouteDrop, &routeDrops));
        // Every UDP packet on the air from the data sends on; the trail-laying
        // frames (sent to kTrailPort before 1 s) are not this run's data.
        TxCount tx;
        Simulator::Schedule(Seconds(0.9), [&] {
            for (uint32_t i = 0; i < 4; ++i)
                n.L3(i)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountTx, &tx));
        });
        n.Send(1.0, 0.25, 10, 0, n.Addr(3));
        n.Send(4.0, 0.25, 5, 3, n.Addr(0));
        n.Run(7.0);

        NS_TEST_EXPECT_MSG_EQ(n.received[3], 10u, "every packet 0 -> 3 delivered over the trail");
        NS_TEST_EXPECT_MSG_EQ(n.received[0], 5u, "the reply 3 -> 0 over the trail data laid");
        NS_TEST_EXPECT_MSG_EQ((n.sizes == std::set<uint32_t>{kPayload}), true,
                              "the header is off every delivered payload");
        // Three radio hops, and none counted for the source's loopback.
        NS_TEST_EXPECT_MSG_EQ((n.ttls == std::set<uint32_t>{62}), true, "IPv4 TTL 64 - 2 relays");

        // On the air: IPv4, UDP, then the core's header and the data (#95).
        NS_TEST_ASSERT_MSG_EQ(firstTx.size(), 20 + 8 + ::termite::core::kPacketWireSize + kPayload,
                              "IPv4 + UDP + Termite + data");
        const Ptr<Packet> ipPayload =
            FromBytes(std::vector<uint8_t>(firstTx.begin() + 20, firstTx.end()));
        UdpHeader udp;
        ipPayload->PeekHeader(udp);
        NS_TEST_EXPECT_MSG_EQ(udp.GetDestinationPort(), kDataPort,
                              "the UDP header follows the IPv4 header");
        const auto h = ns3::termite::ReadPacketHeader(ipPayload, kUdp);
        NS_TEST_ASSERT_MSG_EQ(h.has_value(), true, "the header follows the UDP header");
        const PacketHeader want{PacketType::Data, n.Core(0), n.Core(3), n.Core(0),
                                n.Core(1),        0,         31};
        NS_TEST_EXPECT_MSG_EQ((*h == want), true, "source 0, to 3, next hop 1, ID 0, TTL 32 - 1");

        // routing-bench's control count sees data as data: 10 packets over
        // three hops and 5 back over three, and no control (#95).
        NS_TEST_EXPECT_MSG_EQ(tx.udp, 45u, "every data hop on the air");
        NS_TEST_EXPECT_MSG_EQ(tx.control, 0u, "no data hop counted as routing control");
        NS_TEST_EXPECT_MSG_EQ(routeDrops, 0u, "no route drop at node 0");
        NS_TEST_EXPECT_MSG_EQ(n.Proto(0)->GetDeferredQueue()->Stats().enqueued, 0u,
                              "a known destination: nothing held");
        // The data laid the reverse trail: node 2 reaches 0 through 1.
        NS_TEST_EXPECT_MSG_GT(n.Proto(2)->Pheromone(n.Addr(0), n.Addr(1)), 0.0, "P(0 via 1) at 2");
    }
};

/// "TtlDrop" (#6, B1): the UDP data packets a node dropped on Termite's own
/// TTL. Other IPv4 payloads are not counted: a relay's ICMP error to the
/// source is data to Termite too, and can end on the same short TTL.
struct TtlDrops {
    uint32_t count = 0;
    std::set<uint32_t> sizes;  ///< packet sizes (from the UDP header on)
    std::set<Ipv4Address> to;  ///< IPv4 destinations
};
void CountTtlDrop(TtlDrops* t, const Ipv4Header& ip, Ptr<const Packet> p) {
    if (ip.GetProtocol() != kUdp) return;
    ++t->count;
    t->sizes.insert(p->GetSize());
    t->to.insert(ip.GetDestination());
}

/// A data TTL of 1 on the chain of ChainTestCase: node 0's packets reach node
/// 1 with TTL 0 and end there on Termite's own TTL. Node 1 reports each one
/// on "TtlDrop" as well as through its error callback (a route error at
/// IPv4), so a harness can book it as a TTL expiry (#6, B1).
class TtlDropTraceTestCase : public TestCase {
public:
    TtlDropTraceTestCase()
        : TestCase("adapter: a drop on Termite's own TTL is reported on TtlDrop") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}, {600, 0, 0}}, 1, "10.1.1.0", "0.0.0.1", false,
              [](TermiteHelper& h) { h.Set("DataTtl", UintegerValue(1)); });
        n.Lay(0.1, 3, 2, Trail(n, 3, 3, 2, kTrailId, 32));
        n.Lay(0.2, 2, 1, Trail(n, 3, 2, 1, kTrailId, 31));
        n.Lay(0.3, 1, 0, Trail(n, 3, 1, 0, kTrailId, 30));
        std::vector<TtlDrops> drops(n.Size());
        std::vector<uint32_t> routeDrops(n.Size(), 0);
        for (uint32_t i = 0; i < n.Size(); ++i) {
            n.Proto(i)->TraceConnectWithoutContext("TtlDrop",
                                                   MakeBoundCallback(&CountTtlDrop, &drops[i]));
            n.L3(i)->TraceConnectWithoutContext("Drop",
                                                MakeBoundCallback(&RouteDrop, &routeDrops[i]));
        }
        n.Send(1.0, 0.25, 10, 0, n.Addr(3));
        n.Run(5.0);

        NS_TEST_EXPECT_MSG_EQ(n.received[3], 0u, "nothing gets past node 1 with TTL 1");
        NS_TEST_EXPECT_MSG_EQ(drops[1].count, 10u, "every packet ends at node 1 on the TTL");
        NS_TEST_EXPECT_MSG_EQ(routeDrops[1], 10u, "and still reaches IPv4 as a route error");
        NS_TEST_EXPECT_MSG_EQ((drops[1].to == std::set<Ipv4Address>{n.Addr(3)}), true,
                              "the IPv4 header of the dropped data, to node 3");
        NS_TEST_EXPECT_MSG_EQ((drops[1].sizes == std::set<uint32_t>{8 + kPayload}), true,
                              "the packet from the UDP header on, Termite's header off");
        NS_TEST_EXPECT_MSG_EQ(drops[0].count + drops[2].count + drops[3].count, 0u,
                              "no UDP data ends on the TTL anywhere else");
    }
};

/// The resend path (#202) with a data TTL of 1, on the diamond of
/// LinkBreakTestCase: node 0 knows 3 through 1 and 2, and every packet it
/// sends leaves with TTL 0. Once node 1 has gone, a packet the MAC could not
/// deliver to 1 cannot be resent (the TTL is spent), so it ends at node 0 on
/// the TTL, reported on "TtlDrop" with Termite's header off (#6, B1).
class TtlDropResendTestCase : public TestCase {
public:
    TtlDropResendTestCase()
        : TestCase("adapter: a resend stopped by the spent TTL is reported on TtlDrop") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {150, 100, 0}, {150, -100, 0}, {300, 0, 0}}, 1, "10.1.1.0", "0.0.0.1",
              false, [](TermiteHelper& h) { h.Set("DataTtl", UintegerValue(1)); });
        // Node 0 hears of 3 through both 1 and 2.
        n.Lay(0.1, 1, 0, Trail(n, 3, 1, 0, kTrailId, 30));
        n.Lay(0.2, 2, 0, Trail(n, 3, 2, 0, kTrailId + 1, 30));
        std::vector<TtlDrops> drops(n.Size());
        for (uint32_t i = 0; i < n.Size(); ++i)
            n.Proto(i)->TraceConnectWithoutContext("TtlDrop",
                                                   MakeBoundCallback(&CountTtlDrop, &drops[i]));
        n.Send(1.0, 0.25, 4, 0, n.Addr(3));  // ARP and MAC warmed to both relays
        n.Move(2.0, 1, {150, 5000, 0});
        n.Send(2.5, 0.25, 20, 0, n.Addr(3));
        n.Run(9.0);

        NS_TEST_EXPECT_MSG_GT(drops[0].count, 0u,
                              "a packet the MAC gave up on at node 0 ends there on the TTL");
        NS_TEST_EXPECT_MSG_EQ((drops[0].sizes == std::set<uint32_t>{8 + kPayload}), true,
                              "the packet from the UDP header on, Termite's header off");
        NS_TEST_EXPECT_MSG_EQ((drops[0].to == std::set<Ipv4Address>{n.Addr(3)}), true,
                              "the IPv4 header of the dropped data, to node 3");
        NS_TEST_EXPECT_MSG_EQ(n.received[3], 0u, "nothing reaches node 3 with TTL 1");
    }
};

/// Ipv4L3Protocol "Tx" on every radio interface: Termite's control packets
/// (UDP from and to kTermitePort), read as the core's header after the UDP
/// header, with their IPv4 TTL and destination (#156).
struct ControlTx {
    uint32_t rreq = 0;
    uint32_t rrep = 0;
    uint32_t hello = 0;             ///< broadcast hellos
    uint32_t helloReply = 0;        ///< unicast hellos (replies)
    uint32_t seed = 0;              ///< seed hops
    uint32_t other = 0;             ///< unreadable as a control header
    std::set<uint32_t> ttls;        ///< IPv4 TTLs control packets left with
    std::set<Ipv4Address> to;       ///< the IPv4 destinations of the unicast ones
    std::set<Ipv4Address> helloTo;  ///< the IPv4 destinations of broadcast hellos
    std::set<Ipv4Address> rrepAt;   ///< the nodes (sources) that sent a RREP hop
};
void CountControlTx(ControlTx* c, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
    if (iface == 0) return;
    Ptr<Packet> q = p->Copy();
    Ipv4Header ip;
    q->RemoveHeader(ip);
    if (ip.GetProtocol() != 17 || ip.GetFragmentOffset() != 0) return;
    UdpHeader udp;
    q->PeekHeader(udp);
    constexpr uint16_t port = ns3::termite::RoutingProtocol::kTermitePort;
    if (udp.GetSourcePort() != port || udp.GetDestinationPort() != port) return;
    c->ttls.insert(ip.GetTtl());
    const auto h = ns3::termite::ReadPacketHeader(q, kUdp);
    if (!h) {
        ++c->other;
        return;
    }
    if (h->type == PacketType::Hello && h->nextHop == ::termite::core::kInvalidAddress) {
        ++c->hello;
        c->helloTo.insert(ip.GetDestination());
        return;
    }
    c->to.insert(ip.GetDestination());
    if (h->type == PacketType::RouteRequest) ++c->rreq;
    if (h->type == PacketType::RouteReply) {
        ++c->rrep;
        c->rrepAt.insert(ip.GetSource());
    }
    if (h->type == PacketType::Hello) ++c->helloReply;
    if (h->type == PacketType::Seed) ++c->seed;
    if (h->type == PacketType::Data) ++c->other;
}

/// Route discovery in the adapter (#200): node 0 sends to node 3, which has
/// never sent to it. Each node first hears one frame of each neighbour's own
/// (a neighbour, and its column, as a hello would give, #201); only the
/// nodes next to 3 know 3. Node 0 holds the data, its RREQs walk until a node
/// that knows 3 answers, the RREP lays 3's trail back to 0 one hop at a time,
/// and the held data is released along it.
class RouteDiscoveryTestCase : public TestCase {
public:
    /// `diamond`: the diamond of the multipath test (0 - {1, 2} - 3), else
    /// the chain 0 - 1 - 2 - 3, where the RREP crosses two hops.
    explicit RouteDiscoveryTestCase(bool diamond)
        : TestCase(std::string("adapter: route request and reply deliver to a destination that "
                               "never sent, on the ") +
                   (diamond ? "diamond" : "chain")),
          m_diamond(diamond) {}

private:
    void DoRun() override {
        const std::vector<Vector> pos =
            m_diamond ? std::vector<Vector>{{0, 0, 0}, {150, 100, 0}, {150, -100, 0}, {300, 0, 0}}
                      : std::vector<Vector>{{0, 0, 0}, {200, 0, 0}, {400, 0, 0}, {600, 0, 0}};
        Net n(pos, 1);
        // (from, to): node `from`'s own frame to `to`, so `to` knows `from`.
        const std::vector<std::pair<uint32_t, uint32_t>> links =
            m_diamond ? std::vector<std::pair<uint32_t, uint32_t>>{{1, 0}, {2, 0}, {3, 1}, {3, 2}}
                      : std::vector<std::pair<uint32_t, uint32_t>>{{1, 0}, {2, 1}, {3, 2}};
        double at = 0.1;
        uint32_t id = kTrailId;
        for (const auto& [from, to] : links) {
            n.Lay(at, from, to, Trail(n, from, from, to, id++, 32));
            at += 0.1;
        }
        ControlTx control;
        uint32_t routeDrops = 0;
        for (uint32_t i = 0; i < 4; ++i) {
            n.L3(i)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountControlTx, &control));
            n.L3(i)->TraceConnectWithoutContext("Drop", MakeBoundCallback(&RouteDrop, &routeDrops));
        }
        bool knewBefore = true;
        Simulator::Schedule(Seconds(0.9), [&] {
            knewBefore = n.Proto(0)->Pheromone(n.Addr(3), n.Addr(1)) > 0.0 ||
                         n.Proto(0)->Pheromone(n.Addr(3), n.Addr(2)) > 0.0;
        });
        n.Send(1.0, 0.25, 4, 0, n.Addr(3));
        n.Run(4.0);

        NS_TEST_EXPECT_MSG_EQ(knewBefore, false, "node 0 did not know 3 before the request");
        NS_TEST_EXPECT_MSG_EQ(n.received[3], 4u, "every packet delivered");
        NS_TEST_EXPECT_MSG_EQ((n.sizes == std::set<uint32_t>{kPayload}), true,
                              "the header is off every delivered payload");
        NS_TEST_EXPECT_MSG_EQ(routeDrops, 0u, "no route drop");
        const auto& stats = n.Proto(0)->GetDeferredQueue()->Stats();
        NS_TEST_EXPECT_MSG_GT(stats.enqueued, 0u, "node 0 held data for 3");
        NS_TEST_EXPECT_MSG_EQ(stats.discarded, 0u, "nothing held was discarded");
        NS_TEST_EXPECT_MSG_EQ(n.Proto(0)->GetDeferredQueue()->Size(), 0u, "nothing left held");
        // Table 4.1: two RREQs per request, one request (later data joins it).
        // Chain: each walks 0 -> 1 -> 2, where 2 answers; the RREP goes back
        // by eq. 4.3, so it may also stray to 3 and die there. Diamond: each
        // walks 0 -> 1 or 2, which answers.
        NS_TEST_EXPECT_MSG_GT_OR_EQ(control.rreq, m_diamond ? 2u : 4u, "RREQ hops on the air");
        NS_TEST_EXPECT_MSG_GT_OR_EQ(control.rrep, m_diamond ? 1u : 2u, "RREP hops on the air");
        NS_TEST_EXPECT_MSG_EQ(control.other, 0u, "every control packet reads as Termite control");
        if (!m_diamond) {
            NS_TEST_EXPECT_MSG_EQ(
                (control.rrepAt.count(n.Addr(2)) == 1 && control.rrepAt.count(n.Addr(1)) == 1),
                true, "the RREP is re-sent hop by hop: by 2, then by 1");
        }
        // #156: every control packet goes one hop, at IPv4 TTL 1, to a
        // neighbour's own address; none is relayed at the IP layer.
        NS_TEST_EXPECT_MSG_EQ((control.ttls == std::set<uint32_t>{1}), true, "control at TTL 1");
        for (const Ipv4Address& a : control.to) {
            NS_TEST_EXPECT_MSG_EQ(
                (a == n.Addr(0) || a == n.Addr(1) || a == n.Addr(2) || a == n.Addr(3)), true,
                "unicast to a node's own address, not broadcast");
        }
        // The RREP laid 3's trail at the requester, and the RREQ 0's at the answerer.
        NS_TEST_EXPECT_MSG_GT(n.Proto(0)->Pheromone(n.Addr(3), n.Addr(1)) +
                                  n.Proto(0)->Pheromone(n.Addr(3), n.Addr(2)),
                              0.0, "node 0 knows 3");
    }

    bool m_diamond;
};

/// A data packet to nobody's address (#200): held, its two RREQs walk to the
/// chain's end and die there, nobody answers, and at the rreq timeout (2 s,
/// Table 4.1) the held packet is dropped as a route drop.
class UnknownDestinationTestCase : public TestCase {
public:
    UnknownDestinationTestCase()
        : TestCase("adapter: data for an unknown destination is held, then dropped at the rreq "
                   "timeout") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1);
        n.Lay(0.1, 1, 0, Trail(n, 1, 1, 0, kTrailId, 32));
        n.Lay(0.2, 2, 1, Trail(n, 2, 2, 1, kTrailId + 1, 32));
        ControlTx control;
        uint32_t routeDrops = 0;
        for (uint32_t i = 0; i < 3; ++i)
            n.L3(i)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountControlTx, &control));
        n.L3(0)->TraceConnectWithoutContext("Drop", MakeBoundCallback(&RouteDrop, &routeDrops));
        uint32_t heldAt2s = 0;
        uint32_t dropsAt2s = 0;
        Simulator::Schedule(Seconds(2.9), [&] {
            heldAt2s = n.Proto(0)->GetDeferredQueue()->Size();
            dropsAt2s = routeDrops;
        });
        n.Send(1.0, 0.25, 1, 0, Ipv4Address("10.1.1.250"));  // nobody's address
        n.Run(3.5);

        NS_TEST_EXPECT_MSG_EQ(heldAt2s, 1u, "held until the rreq timeout");
        NS_TEST_EXPECT_MSG_EQ(dropsAt2s, 0u, "not dropped before it");
        NS_TEST_EXPECT_MSG_EQ(routeDrops, 1u, "dropped at the timeout, as a route drop");
        NS_TEST_EXPECT_MSG_EQ(n.Proto(0)->GetDeferredQueue()->Stats().discarded, 1u,
                              "discarded by the core's timeout");
        // Two walks, 0 -> 1 -> 2 each; 2's only neighbour is the arrival link.
        NS_TEST_EXPECT_MSG_EQ(control.rreq, 4u, "two RREQs, two hops each");
        NS_TEST_EXPECT_MSG_EQ(control.rrep, 0u, "nobody answers");
        uint32_t queued = 0;
        for (std::size_t i = 0; i < n.actions.size(); ++i) {
            if (n.actions[i] == static_cast<uint8_t>(RouteAction::Queue) && n.actionNodes[i] == 0)
                ++queued;
        }
        NS_TEST_EXPECT_MSG_EQ(queued, 1u, "the core asked to queue it");
    }
};

/// A fresh 3 x 3 grid (200 m apart: each node hears the nodes beside it) with
/// no traffic and no trail laid (#201): hellos introduce the neighbours,
/// seeds the nodes further away, every control packet one hop at TTL 1.
class HelloSeedGridTestCase : public TestCase {
public:
    HelloSeedGridTestCase()
        : TestCase("adapter: on a fresh grid with no traffic, hellos find the neighbours and "
                   "seeds the rest") {}

private:
    void DoRun() override {
        std::vector<Vector> pos;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                pos.push_back({200.0 * c, 200.0 * r, 0});
        Net n(pos, 1);
        ControlTx control;
        for (uint32_t i = 0; i < n.Size(); ++i)
            n.L3(i)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountControlTx, &control));
        std::vector<std::set<uint32_t>> known(n.Size());
        for (double t = 0.5; t < 65.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), [&] {
                for (uint32_t a = 0; a < n.Size(); ++a)
                    for (uint32_t d = 0; d < n.Size(); ++d)
                        if (d != a && n.Knows(a, d)) known[a].insert(d);
            });
        }
        n.Run(65.0);

        const auto beside = [](uint32_t a, uint32_t d) {
            const int ra = static_cast<int>(a / 3), ca = static_cast<int>(a % 3);
            const int rd = static_cast<int>(d / 3), cd = static_cast<int>(d % 3);
            return std::abs(ra - rd) + std::abs(ca - cd) == 1;
        };
        for (uint32_t a = 0; a < n.Size(); ++a) {
            bool beyond = false;
            for (uint32_t d = 0; d < n.Size(); ++d) {
                if (beside(a, d))
                    NS_TEST_EXPECT_MSG_EQ(known[a].count(d), 1u, "a neighbour learnt");
                if (d != a && !beside(a, d) && known[a].count(d) != 0) beyond = true;
            }
            NS_TEST_EXPECT_MSG_EQ(beyond, true, "a node beyond the neighbours learnt (seeds)");
        }
        NS_TEST_EXPECT_MSG_GT(control.hello, 0u, "hellos broadcast");
        NS_TEST_EXPECT_MSG_GT(control.helloReply, 0u, "hellos answered");
        NS_TEST_EXPECT_MSG_GT(control.seed, 0u, "seeds walked");
        NS_TEST_EXPECT_MSG_EQ(control.other, 0u, "every control packet reads as Termite control");
        NS_TEST_EXPECT_MSG_EQ((control.ttls == std::set<uint32_t>{1}), true, "control at TTL 1");
        NS_TEST_EXPECT_MSG_EQ((control.helloTo == std::set<Ipv4Address>{Ipv4Address("10.1.1.255")}),
                              true, "a hello goes to the subnet broadcast");
    }
};

/// The control reader on the air (#201): 2000 seeded datagrams on Termite's
/// control port, random or a valid control header changed, cut short or
/// followed by bytes, reach node 1's RecvControl (under the sanitizers in
/// CI's sanitized leg). Node 1 keeps working: data from 0 is still delivered.
class ControlFuzzTestCase : public TestCase {
public:
    ControlFuzzTestCase() : TestCase("adapter: seeded fuzz of the control reader on the air") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {100, 0, 0}}, 1);
        uint64_t s = 0xC0DE;
        std::vector<uint8_t> valid;
        ::termite::core::encodePacket(
            {PacketType::RouteRequest, n.Core(0), n.Core(1), n.Core(0), n.Core(1), 0x30000000, 4},
            valid);
        for (int i = 0; i < 2000; ++i) {
            std::vector<uint8_t> b;
            if (i % 2 == 0) {
                b.resize(Mix(s) % 41);
                for (auto& x : b)
                    x = static_cast<uint8_t>(Mix(s));
                if (!b.empty() && i % 4 == 0) b[0] = ::termite::core::kPacketWireVersion;
            } else {
                b = valid;
                b[Mix(s) % b.size()] = static_cast<uint8_t>(Mix(s));
                b[3] = static_cast<uint8_t>(i);  // a fresh message ID most times
                const uint64_t shape = Mix(s) % 3;
                if (shape == 1) b.resize(Mix(s) % b.size());
                if (shape == 2) b.resize(b.size() + Mix(s) % 16, static_cast<uint8_t>(Mix(s)));
            }
            n.Control(0.5 + 0.004 * i, 0, 1, b);
        }
        n.Send(10.0, 0.25, 4, 0, n.Addr(1));
        n.Run(12.0);
        NS_TEST_EXPECT_MSG_EQ(n.received[1], 4u, "node 1 still delivers after the fuzz");
    }
};

/// Ipv4L3Protocol "Tx" of one node: the times its broadcast hellos left.
void HelloTimes(std::vector<double>* times, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
    if (iface == 0) return;
    Ptr<Packet> q = p->Copy();
    Ipv4Header ip;
    q->RemoveHeader(ip);
    if (ip.GetProtocol() != 17) return;
    UdpHeader udp;
    q->PeekHeader(udp);
    if (udp.GetDestinationPort() != ns3::termite::RoutingProtocol::kTermitePort) return;
    const auto h = ns3::termite::ReadPacketHeader(q, kUdp);
    if (h && h->type == PacketType::Hello && h->nextHop == ::termite::core::kInvalidAddress)
        times->push_back(Simulator::Now().GetSeconds());
}

/// Hellos only while the table is empty (#201): two nodes meet at start and
/// stop; at 2 s node 1 leaves, node 0's table empties (link loss or decay),
/// and its hellos start again.
class HelloRestartTestCase : public TestCase {
public:
    HelloRestartTestCase()
        : TestCase("adapter: hellos stop once the table is not empty and restart when it empties") {
    }

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {100, 0, 0}}, 1);
        std::vector<double> times;
        n.L3(0)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&HelloTimes, &times));
        n.Move(2.0, 1, {5000, 0, 0});
        bool emptied = false;
        for (double t = 2.5; t < 40.0; t += 0.5) {
            Simulator::Schedule(Seconds(t), [&] {
                if (!n.Knows(0, 1)) emptied = true;
            });
        }
        n.Run(40.0);
        uint32_t early = 0;
        uint32_t met = 0;
        uint32_t late = 0;
        for (double t : times) {
            if (t < 0.2)
                ++early;
            else if (t < 2.0)
                ++met;
            else
                ++late;
        }
        // One of the two sends the first hello; the other hears it first and
        // replies instead. Either way no hello while both tables hold a row.
        NS_TEST_EXPECT_MSG_LT_OR_EQ(early, 1u, "at most node 0's first hello");
        NS_TEST_EXPECT_MSG_EQ(met, 0u, "no hello while the table is not empty");
        NS_TEST_EXPECT_MSG_EQ(emptied, true, "node 0's table emptied after node 1 left");
        NS_TEST_EXPECT_MSG_GT(late, 1u, "hellos again, every hello period, once it emptied");
    }
};

/// Ipv4L3Protocol "Tx" of a relay: for each data packet it forwards, whether
/// the next hop in its Termite header is the neighbour that copy came from.
/// The copies are told apart by their IPv4 TTL (each held entry keeps its own
/// IPv4 header): `arrivalByTtl` maps the IPv4 TTL a copy leaves with to the
/// neighbour it arrived from.
struct RelayTx {
    std::map<uint8_t, Ipv4Address> arrivalByTtl;
    uint32_t forwarded = 0;
    uint32_t backOnArrival = 0;
};
void CountRelayTx(RelayTx* c, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t iface) {
    if (iface == 0) return;
    Ptr<Packet> q = p->Copy();
    Ipv4Header ip;
    q->RemoveHeader(ip);
    UdpHeader udp;
    if (ip.GetProtocol() != 17 || !q->PeekHeader(udp) || udp.GetDestinationPort() != kTrailPort)
        return;
    const auto h = ns3::termite::ReadPacketHeader(q, kUdp);
    if (!h || h->type != PacketType::Data) return;
    const auto it = c->arrivalByTtl.find(ip.GetTtl());
    if (it == c->arrivalByTtl.end()) return;
    ++c->forwarded;
    if (ToIpv4Address(h->nextHop) == it->second) ++c->backOnArrival;
}

/// One packet held twice (CodeRabbit on #248): relay 1 receives the same
/// data packet (same source, destination and ID) from node 0 and from node
/// 2 while its destination, node 3, is unknown, so it holds two copies. When
/// 3 becomes known (a frame of 3's via 0), each copy leaves by its own
/// decision: never back on the link it arrived on.
class HeldTwiceTestCase : public TestCase {
public:
    HeldTwiceTestCase()
        : TestCase("adapter: a packet held twice leaves twice, neither back on its arrival link") {}

private:
    void DoRun() override {
        // 0 - 1 - 2 in a line (0 and 2 out of each other's range); 3 far away.
        Net n({{-200, 0, 0}, {0, 0, 0}, {200, 0, 0}, {0, 2000, 0}}, 1);
        n.Lay(0.1, 0, 1, Trail(n, 0, 0, 1, kTrailId, 32));
        n.Lay(0.2, 2, 1, Trail(n, 2, 2, 1, kTrailId + 1, 32));
        const PacketHeader viaZero{PacketType::Data, n.Core(0), n.Core(3), n.Core(0),
                                   n.Core(1),        77,        31};
        PacketHeader viaTwo = viaZero;
        viaTwo.previousHop = n.Core(2);
        // IPv4 TTLs 50 and 40 tell the copies apart; they leave with 49 and 39.
        n.Lay(0.5, 0, 1, viaZero, 50);
        n.Lay(0.6, 2, 1, viaTwo, 40);
        RelayTx tx;
        tx.arrivalByTtl = {{49, n.Addr(0)}, {39, n.Addr(2)}};
        n.L3(1)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountRelayTx, &tx));
        uint32_t held = 0;
        Simulator::Schedule(Seconds(0.9), [&] { held = n.Proto(1)->GetDeferredQueue()->Size(); });
        // 3 becomes known at 1, through 0 only: P(3 via 0) > P(3 via 2).
        n.Lay(1.0, 0, 1, {PacketType::Data, n.Core(3), n.Core(1), n.Core(0), n.Core(1), 99, 30});
        n.Run(1.5);
        NS_TEST_EXPECT_MSG_EQ(held, 2u, "both copies held");
        NS_TEST_EXPECT_MSG_EQ(tx.forwarded, 2u, "both copies forwarded once 3 is known");
        NS_TEST_EXPECT_MSG_EQ(tx.backOnArrival, 0u, "neither sent back on its arrival link");
    }
};

/// The same packet held twice, one copy's release a dead end (CodeRabbit on
/// #248): after both copies are held, node 2 leaves and relay 1 loses it (a
/// real MAC failure on data it sends 2). When 3 becomes known through 0, the
/// copy from 0 has nowhere to go and is dropped, and the copy from 2 goes to
/// 0. Each takes its own decision: the unicast is not given to the copy from 0.
class HeldTwiceDropTestCase : public TestCase {
public:
    HeldTwiceDropTestCase()
        : TestCase("adapter: a packet held twice, one release dropped, the other not misrouted") {}

private:
    void DoRun() override {
        Net n({{-200, 0, 0}, {0, 0, 0}, {200, 0, 0}, {0, 2000, 0}}, 1);
        n.Lay(0.1, 0, 1, Trail(n, 0, 0, 1, kTrailId, 32));
        n.Lay(0.2, 2, 1, Trail(n, 2, 2, 1, kTrailId + 1, 32));
        const PacketHeader viaZero{PacketType::Data, n.Core(0), n.Core(3), n.Core(0),
                                   n.Core(1),        77,        31};
        PacketHeader viaTwo = viaZero;
        viaTwo.previousHop = n.Core(2);
        n.Lay(0.5, 0, 1, viaZero, 50);
        n.Lay(0.6, 2, 1, viaTwo, 40);
        // Data 1 -> 2 at 0.3 s (resolves 2's MAC address) and at 0.8 s, after
        // 2 has left: the MAC gives up, and 1 loses its row for 2.
        n.Send(0.3, 0.5, 2, 1, n.Addr(2));
        n.Move(0.7, 2, {200, 5000, 0});
        RelayTx tx;
        tx.arrivalByTtl = {{49, n.Addr(0)}, {39, n.Addr(2)}};
        n.L3(1)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountRelayTx, &tx));
        uint32_t routeDrops = 0;
        n.L3(1)->TraceConnectWithoutContext("Drop", MakeBoundCallback(&RouteDrop, &routeDrops));
        bool lost = false;
        Simulator::Schedule(Seconds(1.4),
                            [&] { lost = n.Proto(1)->Pheromone(n.Addr(0), n.Addr(2)) == 0.0; });
        n.Lay(1.5, 0, 1, {PacketType::Data, n.Core(3), n.Core(1), n.Core(0), n.Core(1), 99, 30});
        n.Run(2.0);
        NS_TEST_EXPECT_MSG_EQ(lost, true, "relay 1 lost node 2 before 3 became known");
        NS_TEST_EXPECT_MSG_EQ(tx.forwarded, 1u, "one copy forwarded");
        NS_TEST_EXPECT_MSG_EQ(tx.backOnArrival, 0u, "not the copy from 0 back to 0");
        NS_TEST_EXPECT_MSG_GT_OR_EQ(routeDrops, 1u, "the copy from 0 dropped");
    }
};

/// A data frame a node put on the air: (node, source, message ID, next hop).
using SentKey = std::tuple<uint32_t, Ipv4Address, uint32_t, Ipv4Address>;

/// Ipv4L3Protocol "Tx" of node `node`: the data frames it sends, by the
/// core's header (Termite's own control packets left out).
void RecordDataTx(std::set<SentKey>* sent, uint32_t node, Ptr<const Packet> p, Ptr<Ipv4>,
                  uint32_t iface) {
    if (iface == 0) return;
    Ptr<Packet> q = p->Copy();
    Ipv4Header ip;
    q->RemoveHeader(ip);
    UdpHeader udp;
    if (ip.GetProtocol() != 17 || !q->PeekHeader(udp)) return;
    constexpr uint16_t port = ns3::termite::RoutingProtocol::kTermitePort;
    if (udp.GetSourcePort() == port && udp.GetDestinationPort() == port) return;
    const auto h = ns3::termite::ReadPacketHeader(q, kUdp);
    if (!h || h->type != PacketType::Data) return;
    sent->insert({node, ToIpv4Address(h->source), h->messageId, ToIpv4Address(h->nextHop)});
}

/// Ipv4L3Protocol "Rx": counts Termite control packets (UDP from and to
/// kTermitePort) the node's IPv4 layer took in.
void CountControlIn(uint32_t* count, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t) {
    Ptr<Packet> q = p->Copy();
    Ipv4Header ip;
    q->RemoveHeader(ip);
    UdpHeader udp;
    if (ip.GetProtocol() != 17 || !q->PeekHeader(udp)) return;
    constexpr uint16_t port = ns3::termite::RoutingProtocol::kTermitePort;
    if (udp.GetSourcePort() == port && udp.GetDestinationPort() == port) ++*count;
}

/// The resends in a Data trace: a node's first Unicast decision on a packet
/// (source, ID) went to `failed`, and a later Unicast decision of the same
/// node on the same packet went elsewhere. Returns them as (node, source,
/// ID, new next hop).
std::set<SentKey> Resends(const std::vector<std::string>& trace, Ipv4Address failed) {
    std::map<std::tuple<uint32_t, Ipv4Address, uint32_t>, Ipv4Address> first;
    std::set<SentKey> out;
    for (const auto& line : trace) {
        std::istringstream in(line);
        std::string time, node, src, id, action, next;
        in >> time >> node >> src >> id >> action >> next;
        if (action != "action=1") continue;  // RouteAction::Unicast
        const uint32_t n = static_cast<uint32_t>(std::stoul(node.substr(1)));
        const Ipv4Address s(src.substr(4).c_str());
        const uint32_t k = static_cast<uint32_t>(std::stoul(id.substr(3)));
        const Ipv4Address to(next.substr(5).c_str());
        const auto key = std::make_tuple(n, s, k);
        const auto it = first.find(key);
        if (it == first.end()) {
            first.emplace(key, to);
        } else if (it->second == failed && to != failed) {
            out.insert({n, s, k, to});
        }
    }
    return out;
}

/// A real link break (#202, and #99's gap), on the diamond 0 - {1, 2} - 3
/// with data both ways. Node 2 starts out of range, so every packet goes
/// through 1; 2 joins at 3 s and sends one packet to each end at 3.5 s (it
/// overhears the flows at once, so its table is not empty and it sends no
/// hello: the ends would not hear of it otherwise); 1 leaves at 4 s. A
/// packet the MAC could not deliver to 1 is resent through 2 ([R05] §4.3.4),
/// so none is lost to the break: the same packet (node, source, ID) is
/// decided once to 1 and again to 2, and the frame to 2 goes on the air.
class LinkBreakTestCase : public TestCase {
public:
    LinkBreakTestCase()
        : TestCase("adapter: a packet whose next hop has gone is resent on another neighbour") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {150, 100, 0}, {150, -5000, 0}, {300, 0, 0}}, 1, "10.1.1.0", "0.0.0.1",
              true);
        n.Send(1.0, 0.1, 40, 0, n.Addr(3));
        n.Send(1.05, 0.1, 40, 3, n.Addr(0));
        n.Move(3.0, 2, {150, -100, 0});
        n.Send(3.5, 0.1, 1, 2, n.Addr(0));
        n.Send(3.6, 0.1, 1, 2, n.Addr(3));
        n.Move(4.0, 1, {150, 5000, 0});
        std::set<SentKey> sent;
        for (uint32_t i : {0u, 3u})
            n.L3(i)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&RecordDataTx, &sent, i));
        bool hadRoute = false;
        Simulator::Schedule(Seconds(3.9), [&] {
            hadRoute = n.Proto(0)->Pheromone(n.Addr(3), n.Addr(1)) > 0.0 &&
                       n.Proto(3)->Pheromone(n.Addr(0), n.Addr(1)) > 0.0;
        });
        bool lost = false;
        Simulator::Schedule(Seconds(5.5), [&] {
            lost = n.Proto(0)->Pheromone(n.Addr(3), n.Addr(1)) == 0.0 ||
                   n.Proto(3)->Pheromone(n.Addr(0), n.Addr(1)) == 0.0;
        });
        n.Run(6.0);
        const auto resends = Resends(n.trace, n.Addr(1));
        bool onAir = !resends.empty();
        for (const auto& r : resends) {
            NS_TEST_EXPECT_MSG_EQ(std::get<3>(r), n.Addr(2), "resent through node 2");
            onAir = onAir && sent.count(r) != 0;
        }
        NS_TEST_EXPECT_MSG_EQ(hadRoute, true, "both ends routed through node 1 before the break");
        NS_TEST_EXPECT_MSG_EQ(lost, true, "an end that tried node 1 lost its row");
        NS_TEST_EXPECT_MSG_EQ(n.routeRemovedVia.count(n.Addr(1)), 1u,
                              "RouteChanged reported the removal of cells through node 1");
        NS_TEST_EXPECT_MSG_GT(resends.size(), 0u, "a packet decided to 1 was decided again");
        NS_TEST_EXPECT_MSG_EQ(onAir, true, "every resend went on the air to node 2");
        // 40 from the other end and 1 from node 2, each.
        NS_TEST_EXPECT_MSG_EQ(n.received[3], 41u, "every packet to 3 delivered");
        NS_TEST_EXPECT_MSG_EQ(n.received[0], 41u, "every packet to 0 delivered");
    }
};

/// A resend from a node that learnt its routes only from data (CodeRabbit on
/// #253): node 0 joins a busy neighbourhood and overhears the data of 1, 2
/// and 3, so its table fills before its next hello and it receives no control
/// packet at all. It sends to 1; when 1 leaves, the frame the MAC gave up on
/// is resent to 2 and goes on the air.
class ResendFromDataOnlyTestCase : public TestCase {
public:
    ResendFromDataOnlyTestCase()
        : TestCase("adapter: a node that heard only data resends on another neighbour") {}

private:
    void DoRun() override {
        Net n({{-5000, 0, 0}, {150, 100, 0}, {150, -100, 0}, {300, 0, 0}}, 1);
        for (uint32_t i : {1u, 2u}) {
            n.Send(1.0 + 0.01 * i, 0.03, 160, i, n.Addr(3));
            n.Send(1.02 + 0.01 * i, 0.03, 160, 3, n.Addr(i));
        }
        n.Move(3.0, 0, {0, 0, 0});
        n.Send(3.5, 0.1, 10, 0, n.Addr(1));
        n.Move(4.0, 1, {150, 5000, 0});
        std::set<SentKey> sent;
        n.L3(0)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&RecordDataTx, &sent, 0u));
        // Node 2's IPv4 "Rx", keyed as node 0's sends are (the same frame).
        std::set<SentKey> atTwo;
        n.L3(2)->TraceConnectWithoutContext("Rx", MakeBoundCallback(&RecordDataTx, &atTwo, 0u));
        // Control node 0's IPv4 layer took in (addressed or broadcast to it):
        // what would have set the base's forwarding callback.
        uint32_t controlIn = 0;
        n.L3(0)->TraceConnectWithoutContext("Rx", MakeBoundCallback(&CountControlIn, &controlIn));
        n.Run(5.5);
        const auto resends = Resends(n.trace, n.Addr(1));
        uint32_t fromZero = 0;
        bool onAir = true;
        bool viaTwo = true;
        bool reached = true;
        for (const auto& r : resends) {
            if (std::get<0>(r) != 0) continue;
            ++fromZero;
            viaTwo = viaTwo && std::get<3>(r) == n.Addr(2);
            onAir = onAir && sent.count(r) != 0;
            reached = reached && atTwo.count(r) != 0;
        }
        NS_TEST_EXPECT_MSG_EQ(controlIn, 0u, "node 0 took in no control packet");
        NS_TEST_EXPECT_MSG_GT(fromZero, 0u, "node 0 decided a packet to 1 again");
        NS_TEST_EXPECT_MSG_EQ(viaTwo, true, "to node 2");
        NS_TEST_EXPECT_MSG_EQ(onAir, true, "it went on the air");
        NS_TEST_EXPECT_MSG_EQ(reached, true, "and node 2 received it");
    }
};

/// The Termite header's bytes 2-3 are the low bytes of the source address: for
/// 10.1.166.21 they read 0x15A6, the control port, if taken for a UDP header.
/// When the header rode in front of the UDP header, such a source's data had
/// to be told from control (CodeRabbit on #37); it rides after it now (#95),
/// and the data must still be routed.
class ControlLookalikeTestCase : public TestCase {
public:
    ControlLookalikeTestCase()
        : TestCase("adapter: data whose header bytes read as the control port is still routed") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1, "10.1.166.0", "0.0.0.21");
        NS_TEST_ASSERT_MSG_EQ(n.Addr(0), Ipv4Address("10.1.166.21"), "the lookalike source");
        n.Lay(0.1, 2, 1, Trail(n, 2, 2, 1, kTrailId, 32));
        n.Lay(0.2, 1, 0, Trail(n, 2, 1, 0, kTrailId, 31));
        n.Send(1.0, 0.25, 4, 0, n.Addr(2));
        n.Run(3.0);
        NS_TEST_EXPECT_MSG_EQ(n.received[2], 4u, "relayed and delivered as data");
    }
};

class OverhearTestCase : public TestCase {
public:
    OverhearTestCase() : TestCase("adapter: an overheard data frame deposits once (§4.2.2)") {}

private:
    void DoRun() override {
        Net n({{0, 0, 0}, {100, 0, 0}, {50, 80, 0}}, 1);
        // The hellos and their replies (#201) are over by 0.25 s. Then node
        // 0's packet to node 1, sent twice (a duplicate copy); node 2
        // overhears both.
        n.Lay(0.3, 0, 1, Trail(n, 0, 0, 1, 7, 32));
        n.Lay(0.4, 0, 1, Trail(n, 0, 0, 1, 7, 32));
        double heardBefore = -1;
        double addressedBefore = -1;
        double heard = -1;
        double addressed = -1;
        Simulator::Schedule(Seconds(0.25), [&] {
            heardBefore = n.Proto(2)->Pheromone(n.Addr(0), n.Addr(0));
            addressedBefore = n.Proto(1)->Pheromone(n.Addr(0), n.Addr(0));
        });
        Simulator::Schedule(Seconds(0.5), [&] {
            heard = n.Proto(2)->Pheromone(n.Addr(0), n.Addr(0));
            addressed = n.Proto(1)->Pheromone(n.Addr(0), n.Addr(0));
        });
        n.Run(0.6);
        // Before the first decay tick (1 s): one deposit of 1 for the two copies.
        NS_TEST_EXPECT_MSG_GT(addressedBefore, 0.0, "the hellos made 0 a neighbour of 1");
        NS_TEST_EXPECT_MSG_GT(heardBefore, 0.0, "and of 2");
        NS_TEST_EXPECT_MSG_EQ_TOL(addressed - addressedBefore, 1.0, 1e-12,
                                  "the addressee deposits once");
        NS_TEST_EXPECT_MSG_EQ_TOL(heard - heardBefore, 1.0, 1e-12, "the overhearer deposits once");
        for (uint32_t node : n.actionNodes) {
            NS_TEST_EXPECT_MSG_NE(node, 2u, "an overheard frame is never acted on");
        }
    }
};

/// Node 0 sends to node 3 across a diamond whose two middle nodes both carry
/// a trail of 3's, with equal pheromone: eq. 4.3 draws between them.
/// `configure` sets the protocol's attributes (#100); `skewed` lays a second
/// trail through node 1, so node 0 holds more pheromone for 3 through 1 than
/// through 2.
std::unique_ptr<Net> Diamond(uint32_t seed, bool observe = false,
                             const std::function<void(TermiteHelper&)>& configure = {},
                             bool skewed = false) {
    auto n = std::make_unique<Net>(
        std::vector<Vector>{{0, 0, 0}, {150, 100, 0}, {150, -100, 0}, {300, 0, 0}}, seed,
        "10.1.1.0", "0.0.0.1", observe, configure);
    n->Lay(0.1, 3, 1, Trail(*n, 3, 3, 1, kTrailId, 32));
    n->Lay(0.2, 3, 2, Trail(*n, 3, 3, 2, kTrailId + 1, 32));
    n->Lay(0.3, 1, 0, Trail(*n, 3, 1, 0, kTrailId, 31));
    n->Lay(0.4, 2, 0, Trail(*n, 3, 2, 0, kTrailId + 1, 31));
    if (skewed) {
        n->Lay(0.5, 3, 1, Trail(*n, 3, 3, 1, kTrailId + 2, 32));
        n->Lay(0.6, 1, 0, Trail(*n, 3, 1, 0, kTrailId + 2, 31));
    }
    n->Send(1.0, 0.25, 12, 0, n->Addr(3));
    n->Run(5.0);
    return n;
}

/// Datagrams larger than the MTU (#98), over two hops both ways: IPv4
/// fragments them, and each arrives whole.
class FragmentTestCase : public TestCase {
public:
    FragmentTestCase() : TestCase("fragments: a datagram above the MTU arrives whole") {}

private:
    void DoRun() override {
        for (const uint32_t payload : {2260u, 3000u, 6000u}) {
            Net net({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1);
            net.Send(2.0, 0.5, 20, 0, net.Addr(2), payload);
            net.Send(2.2, 0.5, 20, 2, net.Addr(0), payload);
            net.Run(15.0);
            NS_TEST_EXPECT_MSG_GT(net.received[2], 16u, "0 to 2, " << payload << " bytes");
            NS_TEST_EXPECT_MSG_GT(net.received[0], 16u, "2 to 0, " << payload << " bytes");
            NS_TEST_EXPECT_MSG_EQ((net.sizes == std::set<uint32_t>{payload}), true,
                                  "whole datagrams only");
        }
        // 2245 bytes are the most that fit Wi-Fi's 2296-byte MTU with the IPv4
        // (20), UDP (8) and Termite (23) headers: one decision per hop there,
        // two from 2246 on.
        std::map<uint32_t, uint32_t> ids;
        for (const uint32_t payload : {2245u, 2246u}) {
            Net net({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1);
            net.Send(2.0, 0.5, 1, 0, net.Addr(2), payload);
            net.Run(6.0);
            NS_TEST_EXPECT_MSG_EQ(net.received[2], 1u, payload << " bytes arrive");
            NS_TEST_EXPECT_MSG_EQ((net.sizes == std::set<uint32_t>{payload}), true, "whole");
            for (std::size_t i = 0; i < net.actions.size(); ++i) {
                if (net.actionNodes[i] == 2 &&
                    net.actions[i] == static_cast<uint8_t>(RouteAction::Deliver))
                    ++ids[payload];
            }
        }
        NS_TEST_EXPECT_MSG_EQ(ids[2245], 1u, "a datagram that fits is one packet");
        NS_TEST_EXPECT_MSG_EQ(ids[2246], 2u, "one byte more is two");

        RelayAboveMtu();
        HeldAboveMtu();
        SecondInterface();
        ResendAboveMtu();
    }

    /// A relay with a smaller MTU drops with a reason: nothing arrives, in part
    /// or whole, and its error callback says so.
    void RelayAboveMtu() {
        Net net({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1);
        net.SetMtu(1, 1000);
        uint32_t drops = 0;
        net.L3(1)->TraceConnectWithoutContext("Drop", MakeBoundCallback(&CountRouteErrors, &drops));
        net.Send(2.0, 0.5, 4, 0, net.Addr(2), 2000);
        net.Send(2.1, 0.5, 4, 0, net.Addr(2), 900);
        net.Run(6.0);
        NS_TEST_EXPECT_MSG_EQ((net.sizes == std::set<uint32_t>{900}), true,
                              "only what fits the relay's link arrives");
        NS_TEST_EXPECT_MSG_EQ(drops, 4u, "each one above it is dropped with an error");
    }

    /// A held packet the link refuses is not counted as forwarded.
    void HeldAboveMtu() {
        Net n({{-200, 0, 0}, {0, 0, 0}, {200, 0, 0}, {0, 2000, 0}}, 1);
        n.Lay(0.1, 0, 1, Trail(n, 0, 0, 1, kTrailId, 32));
        n.Lay(0.2, 2, 1, Trail(n, 2, 2, 1, kTrailId + 1, 32));
        n.Lay(0.5, 0, 1, {PacketType::Data, n.Core(0), n.Core(3), n.Core(0), n.Core(1), 77, 31});
        uint32_t held = 0;
        // Between a RREQ (20 + 8 + 23 bytes) and the held packet (8 more).
        Simulator::Schedule(Seconds(0.9), [&] {
            held = n.Proto(1)->GetDeferredQueue()->Size();
            n.SetMtu(1, 55);
        });
        uint32_t drops = 0;
        n.L3(1)->TraceConnectWithoutContext("Drop", MakeBoundCallback(&CountRouteErrors, &drops));
        n.Lay(1.0, 0, 1, {PacketType::Data, n.Core(3), n.Core(1), n.Core(0), n.Core(1), 99, 30});
        n.Run(1.5);
        uint64_t forwarded = 0;
        for (const auto& c : n.Proto(1)->GetDeferredQueue()->Stats().byClass)
            forwarded += c.forwarded;
        NS_TEST_EXPECT_MSG_EQ(held, 1u, "held");
        NS_TEST_EXPECT_MSG_EQ(drops, 1u, "released and refused by the link");
        NS_TEST_EXPECT_MSG_EQ(forwarded, 0u, "and not counted as forwarded");
    }

    /// The MTU is that of the interface used: a second one on the subnet, with
    /// a smaller MTU, refuses nothing.
    void SecondInterface() {
        Net n({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1);
        Ptr<SimpleNetDevice> other = CreateObject<SimpleNetDevice>();
        other->SetAddress(Mac48Address::Allocate());
        other->SetChannel(CreateObject<SimpleChannel>());
        n.L3(1)->GetObject<Node>()->AddDevice(other);
        const uint32_t iface = n.L3(1)->AddInterface(other);
        n.L3(1)->AddAddress(iface, Ipv4InterfaceAddress("10.1.1.200", "255.255.255.0"));
        n.L3(1)->SetUp(iface);
        other->SetMtu(500);
        n.Send(2.0, 0.5, 4, 0, n.Addr(2), 900);
        n.Run(6.0);
        NS_TEST_EXPECT_MSG_EQ(n.received[2], 4u, "relayed on the radio, whose MTU they fit");
    }

    /// The link shrinks as a packet is decided again after a MAC loss: IPv4
    /// must not cut the resend.
    void ResendAboveMtu() {
        Net n({{0, 0, 0}, {150, 100, 0}, {150, -100, 0}, {300, 0, 0}}, 1);
        m_net = &n;
        m_firstHop.clear();
        m_resends = 0;
        n.Proto(0)->TraceConnectWithoutContext("Data",
                                               MakeCallback(&FragmentTestCase::Decided, this));
        uint32_t cut = 0;
        n.L3(0)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&CountFragments, &cut));
        n.Send(1.0, 0.1, 40, 0, n.Addr(3), 900);
        n.Send(1.05, 0.1, 40, 3, n.Addr(0));
        n.Move(3.0, 1, {150, 5000, 0});
        n.Move(3.0, 2, {150, 5000, 0});
        n.Move(3.5, 2, {150, -100, 0});
        n.Run(6.0);
        m_net = nullptr;
        NS_TEST_EXPECT_MSG_GT(m_resends, 0u, "a packet was decided again");
        NS_TEST_EXPECT_MSG_EQ(cut, 0u, "and not cut by IPv4");
    }
    void Decided(Ipv4Address source, uint32_t id, uint8_t action, Ipv4Address next) {
        if (action != static_cast<uint8_t>(RouteAction::Unicast)) return;
        const auto [it, first] = m_firstHop.emplace(std::make_pair(source, id), next);
        if (first || it->second == next) return;
        ++m_resends;
        m_net->SetMtu(0, 500);
        Simulator::Schedule(MicroSeconds(1), [net = m_net] { net->SetMtu(0, 2296); });
    }
    static void CountFragments(uint32_t* count, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t) {
        Ipv4Header ip;
        p->PeekHeader(ip);
        if (ip.GetFragmentOffset() != 0) ++*count;
    }
    Net* m_net = nullptr;
    std::map<std::pair<Ipv4Address, uint32_t>, Ipv4Address> m_firstHop;
    uint32_t m_resends = 0;

    static void CountRouteErrors(uint32_t* count, const Ipv4Header&, Ptr<const Packet>,
                                 Ipv4L3Protocol::DropReason reason, Ptr<Ipv4>, uint32_t) {
        if (reason == Ipv4L3Protocol::DROP_ROUTE_ERROR) ++*count;
    }
};

/// A relay goes down and starts again (#92): on the chain 0 - 1 - 2 with data
/// both ways, node 1 goes down at 10 s and is back at 15 s.
class NodeRestartTestCase : public TestCase {
public:
    explicit NodeRestartTestCase(SwarmLifecycleOp down)
        : TestCase(std::string("lifecycle: a relay restarts after a ") +
                   (down == SwarmLifecycleOp::Crash ? "crash" : "shutdown")),
          m_down(down) {}

private:
    struct Result {
        std::vector<std::string> trace;
        uint32_t before = 0;  ///< data delivered by 10 s
        uint32_t down = 0;    ///< by 15 s
        uint32_t back0 = 0;   ///< delivered to node 0 from 15 s to 40 s
        uint32_t back2 = 0;   ///< and to node 2
        bool knewBefore = false;
        bool knewDown = false;
        bool knewAtStart = false;
    };

    Result RunOnce(uint32_t seed, bool restart) const {
        Net net({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, seed);
        net.Send(2.0, 0.25, 144, 0, net.Addr(2));
        net.Send(2.1, 0.25, 144, 2, net.Addr(0));
        Result r;
        const auto delivered = [&net] { return net.received[0] + net.received[2]; };
        const auto knows = [&net] { return net.Knows(1, 0) || net.Knows(1, 2); };
        Simulator::Schedule(Seconds(9.999), [&] {
            r.before = delivered();
            r.knewBefore = knows();
        });
        if (restart) {
            net.Lifecycle(10.0, 1, m_down);
            net.Lifecycle(15.0, 1, SwarmLifecycleOp::Start);
        }
        Simulator::Schedule(Seconds(14.999), [&] {
            r.down = delivered();
            r.back0 = net.received[0];
            r.back2 = net.received[2];
            r.knewDown = knows();
        });
        // The same instant as the start, scheduled after it: before any frame.
        Simulator::Schedule(Seconds(15.0), [&] { r.knewAtStart = knows(); });
        net.Run(40.0);
        r.back0 = net.received[0] - r.back0;
        r.back2 = net.received[2] - r.back2;
        r.trace = net.trace;
        return r;
    }

    void DoRun() override {
        const Result a = RunOnce(1, true);
        NS_TEST_EXPECT_MSG_EQ(a.knewBefore, true, "the relay had routes");
        NS_TEST_EXPECT_MSG_GT(a.before, 40u, "delivery before (64 sent)");
        NS_TEST_EXPECT_MSG_EQ(a.knewDown, false, "a node that is down knows nothing");
        NS_TEST_EXPECT_MSG_LT_OR_EQ(a.down - a.before, 1u,
                                    "no delivery through a relay that is down (one may be in "
                                    "flight)");
        NS_TEST_EXPECT_MSG_EQ(a.knewAtStart, false, "no route survives the restart");
        // 92 are sent each way after the restart; the ends find the relay again
        // by hellos, or at the latest by seeds (one per 30 s).
        NS_TEST_EXPECT_MSG_GT(a.back0, 30u, "delivery recovers from node 2 to node 0");
        NS_TEST_EXPECT_MSG_GT(a.back2, 30u, "delivery recovers from node 0 to node 2");
        for (const auto& line : a.trace) {
            std::istringstream in(line);
            int64_t ns = 0;
            std::string node;
            in >> ns >> node;
            const bool decidedDown = node == "n1" && ns > 10'000'000'000 && ns < 15'000'000'000;
            NS_TEST_EXPECT_MSG_EQ(decidedDown, false, "no decision while down: " << line);
        }
        NS_TEST_EXPECT_MSG_EQ((RunOnce(1, true).trace == a.trace), true,
                              "same seed, same failure schedule: identical");
        NS_TEST_EXPECT_MSG_EQ((RunOnce(1, false).trace != a.trace), true,
                              "without the failure: another run");
    }

    SwarmLifecycleOp m_down;
};

/// Shut down before the simulation runs, started at 5 s (#92): nothing is sent
/// before, and then one hello per period.
class NodeStartsLateTestCase : public TestCase {
public:
    NodeStartsLateTestCase()
        : TestCase("lifecycle: a node shut down before the run begins at its start") {}

private:
    void ControlTx(uint8_t, bool, uint32_t) {
        ++(Simulator::Now() < Seconds(5.0) ? m_before : m_after);
    }

    void DoRun() override {
        Net n({{0, 0, 0}}, 1);
        n.Proto(0)->TraceConnectWithoutContext(
            "ControlTx", MakeCallback(&NodeStartsLateTestCase::ControlTx, this));
        n.Proto(0)->Shutdown();
        Simulator::Schedule(Seconds(5.0), [&] { n.Proto(0)->Start(); });
        n.Run(8.5);
        NS_TEST_EXPECT_MSG_EQ(m_before, 0u, "a node that is down says nothing");
        NS_TEST_EXPECT_MSG_EQ(m_after, 4u, "then a hello a second");
    }

    uint32_t m_before = 0;
    uint32_t m_after = 0;
};

/// A trace takes the node down as its first held packet leaves (#92): none of
/// the held packets leaves, and each is dropped once.
class CrashInReleaseTestCase : public TestCase {
public:
    explicit CrashInReleaseTestCase(bool restart)
        : TestCase(std::string("lifecycle: a crash") + (restart ? " and restart" : "") +
                   " while held packets are released"),
          m_restart(restart) {}

private:
    void Data(Ipv4Address, uint32_t, uint8_t action, Ipv4Address) {
        if (m_crashed || action != static_cast<uint8_t>(swarm::core::RouteAction::Unicast)) return;
        m_crashed = true;
        m_proto->Crash();
        if (m_restart) m_proto->Start();
    }
    void Forwarded(const Ipv4Header&, Ptr<const Packet>, uint32_t) { ++m_forwarded; }
    void Dropped(const Ipv4Header& header, Ptr<const Packet>, Ipv4L3Protocol::DropReason, Ptr<Ipv4>,
                 uint32_t) {
        if (header.GetDestination() == m_destination)
            ++m_dropped;  // not control that finds it down
    }

    void DoRun() override {
        Net n({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1);
        m_proto = n.Proto(0);
        m_destination = n.Addr(2);
        m_proto->TraceConnectWithoutContext("Data",
                                            MakeCallback(&CrashInReleaseTestCase::Data, this));
        n.L3(0)->TraceConnectWithoutContext("UnicastForward",
                                            MakeCallback(&CrashInReleaseTestCase::Forwarded, this));
        n.L3(0)->TraceConnectWithoutContext("Drop",
                                            MakeCallback(&CrashInReleaseTestCase::Dropped, this));
        n.Send(0.5, 0.0, 3, 0, n.Addr(2));
        uint32_t held = 0;
        Simulator::Schedule(Seconds(0.5001), [&] { held = m_proto->GetDeferredQueue()->Size(); });
        n.Run(1.0);
        NS_TEST_EXPECT_MSG_EQ(held, 3u, "three packets held");
        NS_TEST_EXPECT_MSG_EQ(m_crashed, true, "the reply released them");
        NS_TEST_EXPECT_MSG_EQ(m_forwarded, 0u, "none leaves a node that went down");
        NS_TEST_EXPECT_MSG_EQ(m_dropped, 3u, "each is dropped once");
        NS_TEST_EXPECT_MSG_EQ(m_proto->GetDeferredQueue()->Size(), 0u, "none is left held");
        m_proto = nullptr;
    }

    bool m_restart;
    bool m_crashed = false;
    uint32_t m_forwarded = 0;
    Ipv4Address m_destination;
    uint32_t m_dropped = 0;
    Ptr<ns3::termite::RoutingProtocol> m_proto;
};

/// swarm-adapter-ns3 lets a trace sink call Shutdown, Crash and Start: the core
/// that reports is then still at work (#370). On the chain 0 - 1 - 2, one node
/// goes down at its first or second report of each trace source, and is up
/// again from the same sink or 0.5 s later. Nothing of the old life is sent or
/// kept, and delivery resumes.
class DownFromSinkTestCase : public TestCase {
public:
    DownFromSinkTestCase() : TestCase("lifecycle: a trace sink may take its node down and up") {}

private:
    struct Run {
        std::string on;   ///< the trace source
        uint32_t node;    ///< whose
        uint32_t report;  ///< its how-many-th report takes the node down
        double downFor;   ///< seconds; 0: up again from the same sink
        SwarmLifecycleOp op;
        uint8_t kind = 0;  ///< count only control of this kind; 0: any
        Net* net = nullptr;
        uint32_t seen = 0;
        double at = -1;          ///< when the node went down (s)
        bool knew = false;       ///< it holds a route when the instant ends
        uint32_t sent = 0;       ///< UDP packets it sent in that instant, once down
        uint32_t delivered = 0;  ///< at node 2, by the time it was up again
    };

    static void Report(Run* r) {
        if (++r->seen != r->report) return;
        r->at = Simulator::Now().GetSeconds();
        const auto proto = PeekPointer(r->net->Proto(r->node));
        if (r->op == SwarmLifecycleOp::Crash) {
            proto->Crash();
        } else {
            proto->Shutdown();
        }
        Simulator::ScheduleNow([r] {
            for (uint32_t d = 0; d < r->net->Size(); ++d)
                r->knew = r->knew || r->net->Knows(r->node, d);
        });
        Simulator::Schedule(Seconds(r->downFor), [r] { r->delivered = r->net->received[2]; });
        if (r->downFor > 0) {
            Simulator::Schedule(Seconds(r->downFor), [proto] { proto->Start(); });
        } else {
            proto->Start();
        }
    }
    static void Route(Run* r, Ipv4Address, Ipv4Address, bool) { Report(r); }
    static void Decided(Run* r, Ipv4Address, swarm::core::RouteAction) { Report(r); }
    static void Size(Run* r, uint32_t, uint32_t) { Report(r); }
    static void Sent(Run* r, uint8_t kind, bool, uint32_t) {
        if (r->kind == 0 || r->kind == kind) Report(r);
    }
    static void Heard(Run* r, uint8_t kind, uint32_t) {
        if (r->kind == 0 || r->kind == kind) Report(r);
    }
    /// UDP only (Termite's data and control): IPv4 answers a lost packet with ICMP.
    static void Tx(Run* r, Ptr<const Packet> p, Ptr<Ipv4>, uint32_t) {
        if (r->at != Simulator::Now().GetSeconds()) return;
        Ipv4Header ip;
        p->PeekHeader(ip);
        if (ip.GetProtocol() == kUdp) ++r->sent;
    }

    static void Connect(Run& r) {
        auto p = r.net->Proto(r.node);
        if (r.on == "RouteChanged")
            p->TraceConnectWithoutContext(r.on, MakeBoundCallback(&Route, &r));
        if (r.on == "DataDecision")
            p->TraceConnectWithoutContext(r.on, MakeBoundCallback(&Decided, &r));
        if (r.on == "StateSize") p->TraceConnectWithoutContext(r.on, MakeBoundCallback(&Size, &r));
        if (r.on == "ControlTx") p->TraceConnectWithoutContext(r.on, MakeBoundCallback(&Sent, &r));
        if (r.on == "ControlRx") p->TraceConnectWithoutContext(r.on, MakeBoundCallback(&Heard, &r));
        r.net->L3(r.node)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&Tx, &r));
    }

    void Check(Run r) {
        // Seeds every 5 s: a relay that restarted and heard only one side
        // finds the other by them.
        Net net({{0, 0, 0}, {200, 0, 0}, {400, 0, 0}}, 1, "10.1.1.0", "0.0.0.1", false,
                [](TermiteHelper& h) { h.Set("SeedPeriod", DoubleValue(5.0)); });
        r.net = &net;
        Connect(r);
        net.Send(1.0, 0.25, 60, 0, net.Addr(2));
        net.Run(17.0);
        const std::string what = r.on + " report " + std::to_string(r.report) + " of kind " +
                                 std::to_string(r.kind) + " at node " + std::to_string(r.node) +
                                 ": ";
        NS_TEST_EXPECT_MSG_GT_OR_EQ(r.at, 0.0, what << "the node went down");
        NS_TEST_EXPECT_MSG_EQ(r.knew, false, what << "no route is left");
        NS_TEST_EXPECT_MSG_EQ(r.sent, 0u, what << "nothing of the old life is sent");
        NS_TEST_EXPECT_MSG_GT(net.received[2], r.delivered + 10, what << "delivery resumes");
    }

    void DoRun() override {
        for (const std::string on :
             {"RouteChanged", "DataDecision", "StateSize", "ControlTx", "ControlRx"}) {
            for (const uint32_t node : {0u, 1u, 2u}) {  // source, relay, destination
                const auto op =
                    node % 2 == 0 ? SwarmLifecycleOp::Crash : SwarmLifecycleOp::Shutdown;
                Check({on, node, 1, 0.0, op});
                Check({on, node, 2, 0.5, op});
            }
        }
        // The relay's own seed, the RREP it answers with, and the RREQ it hears.
        using ::termite::core::PacketType;
        const auto kind = [](PacketType t) { return static_cast<uint8_t>(t); };
        Check({"ControlTx", 1, 1, 0.0, SwarmLifecycleOp::Crash, kind(PacketType::Seed)});
        Check({"ControlTx", 1, 1, 0.0, SwarmLifecycleOp::Crash, kind(PacketType::RouteReply)});
        Check({"ControlRx", 1, 1, 0.0, SwarmLifecycleOp::Crash, kind(PacketType::RouteRequest)});
    }
};

class DeterminismTestCase : public TestCase {
public:
    DeterminismTestCase()
        : TestCase("determinism: multipath on a diamond, same seed same trace, another seed "
                   "another") {}

private:
    void DoRun() override {
        std::vector<std::string> a;
        std::vector<std::string> b;
        std::vector<std::string> c;
        std::set<std::string> firstHops;
        uint32_t delivered = 0;
        {
            const auto n = Diamond(1);
            a = n->trace;
            delivered = n->received[3];
            for (const auto& line : n->trace) {
                // Node 0's own packets: the next hop eq. 4.3 drew.
                if (line.find(" n0 src=10.1.1.1 ") != std::string::npos)
                    firstHops.insert(line.substr(line.find("next=")));
            }
        }
        {
            const auto n = Diamond(1);
            b = n->trace;
        }
        {
            const auto n = Diamond(2);
            c = n->trace;
        }
        NS_TEST_ASSERT_MSG_GT(a.size(), 0u, "something happened");
        NS_TEST_EXPECT_MSG_EQ(delivered, 12u, "every packet delivered");
        NS_TEST_EXPECT_MSG_EQ(firstHops.size(), 2u, "node 0 used both middle nodes");
        NS_TEST_EXPECT_MSG_EQ((a == b), true, "seed 1 twice: identical");
        NS_TEST_EXPECT_MSG_EQ((a != c), true, "seed 2: a different trace");
    }
};

class ObserverTestCase : public TestCase {
public:
    ObserverTestCase()
        : TestCase("observer: the base's trace sources fire and change no output (#41)") {}

private:
    void DoRun() override {
        std::vector<std::string> plain;
        uint32_t plainReceived = 0;
        {
            const auto n = Diamond(1);
            plain = n->trace;
            plainReceived = n->received[3];
        }
        const auto seen = Diamond(1, true);
        NS_TEST_EXPECT_MSG_GT(seen->routeAdded, 0u, "RouteChanged: trails added");
        NS_TEST_EXPECT_MSG_GT(seen->dataDecisions, 0u, "DataDecision: data routed");
        NS_TEST_EXPECT_MSG_GT(seen->stateSizes, 0u, "StateSize: the table changed");
        NS_TEST_EXPECT_MSG_GT(seen->controlEvents, 0u, "ControlTx/Rx: hellos (#201)");
        NS_TEST_EXPECT_MSG_EQ(seen->controlKinds.count(static_cast<uint8_t>(PacketType::Data)), 0u,
                              "a data header is never control");
        NS_TEST_EXPECT_MSG_EQ(ns3::termite::RoutingProtocol::GetKindName(
                                  ns3::termite::RoutingProtocol::GetTypeId(), 4),
                              std::string("RREQ"), "kind 4 named");
        // Connected sources never alter the run (org rule 5, observer contract).
        NS_TEST_EXPECT_MSG_EQ((plain == seen->trace), true, "identical trace");
        NS_TEST_EXPECT_MSG_EQ(plainReceived, seen->received[3], "identical delivery");
    }
};

/// The attributes of core::Config's fields (#100), with the value
/// core::Config{} holds for each, as the attribute's own value type.
struct ConfigAttributes {
    std::vector<std::pair<std::string, double>> doubles;
    std::vector<std::pair<std::string, uint64_t>> uints;
    std::vector<std::pair<std::string, bool>> bools;
};

ConfigAttributes CoreDefaults() {
    const ::termite::core::Config d{};
    return {{{"InitialPheromone", d.initialPheromone},
             {"PheromoneCeiling", d.pheromoneCeiling},
             {"PheromoneFloor", d.pheromoneFloor},
             {"DecayRate", d.decayRate},
             {"DecayPeriod", d.decayPeriod},
             {"Threshold", d.threshold},
             {"Sensitivity", d.sensitivity},
             {"Deposit", d.deposit},
             {"RreqTimeout", d.rreqTimeout},
             {"HelloPeriod", d.helloPeriod},
             {"HelloPhase", d.helloPhase},
             {"HelloReplyJitter", d.helloReplyJitter},
             {"SeedPeriod", d.seedPeriod}},
            {{"DataTtl", d.dataTtl},
             {"RreqsPerRequest", d.rreqsPerRequest},
             {"RreqTtl", d.rreqTtl},
             {"RrepTtl", d.rrepTtl},
             {"SeedTtl", d.seedTtl},
             {"HeldCapacity", d.heldCapacity},
             {"DuplicateListSize", d.duplicateListSize},
             {"DepositRecordSize", d.depositRecordSize},
             {"TableCapacity", d.tableCapacity}},
            {{"DeadEndBounce", d.deadEndBounce}, {"DeterministicMath", d.deterministicMath}}};
}

/// The base's deferred queue limits (MaxPackets, MaxAge in seconds), at the
/// queue's own defaults.
std::pair<uint32_t, double> QueueLimits() {
    Ptr<DeferredPacketQueue> q = CreateObject<DeferredPacketQueue>();
    UintegerValue packets;
    q->GetAttribute("MaxPackets", packets);
    TimeValue age;
    q->GetAttribute("MaxAge", age);
    return {static_cast<uint32_t>(packets.Get()), age.Get().GetSeconds()};
}

class AttributeDefaultsTestCase : public TestCase {
public:
    AttributeDefaultsTestCase()
        : TestCase("attributes: one per core::Config field, each defaulting to core::Config{} "
                   "(#100)") {}

private:
    void DoRun() override {
        const ConfigAttributes all = CoreDefaults();
        const TypeId tid = ns3::termite::RoutingProtocol::GetTypeId();
        NS_TEST_EXPECT_MSG_EQ(tid.GetAttributeN(),
                              all.doubles.size() + all.uints.size() + all.bools.size(),
                              "one attribute per core::Config field, no other");
        // Built through its TypeId, as a helper builds it.
        Ptr<ns3::termite::RoutingProtocol> p = CreateObject<ns3::termite::RoutingProtocol>();
        for (const auto& [name, want] : all.doubles) {
            DoubleValue v;
            p->GetAttribute(name, v);
            NS_TEST_EXPECT_MSG_EQ(v.Get(), want, name);
        }
        for (const auto& [name, want] : all.uints) {
            UintegerValue v;
            p->GetAttribute(name, v);
            NS_TEST_EXPECT_MSG_EQ(v.Get(), want, name);
        }
        for (const auto& [name, want] : all.bools) {
            BooleanValue v;
            p->GetAttribute(name, v);
            NS_TEST_EXPECT_MSG_EQ(v.Get(), want, name);
        }
        const auto [packets, age] = QueueLimits();
        NS_TEST_EXPECT_MSG_EQ(ns3::termite::RoutingProtocol::ConfigError({}, packets, age),
                              std::string(), "core::Config{} runs on the base's default queue");
    }
};

class AttributeInvalidTestCase : public TestCase {
public:
    AttributeInvalidTestCase()
        : TestCase("attributes: a combination a router cannot run with is refused with a "
                   "message (#100)") {}

private:
    static std::string Error(const std::function<void(::termite::core::Config&)>& change) {
        ::termite::core::Config c;
        change(c);
        const auto [packets, age] = QueueLimits();
        return ns3::termite::RoutingProtocol::ConfigError(c, packets, age);
    }

    void DoRun() override {
        using ::termite::core::Config;
        const std::string zero = Error([](Config& c) {
            c.pheromoneFloor = 0.0;
            c.threshold = 0.0;
        });
        NS_TEST_EXPECT_MSG_NE(zero.find("PheromoneFloor + Threshold"), std::string::npos,
                              "floor 0 with K = 0: eq. 4.3 would divide by 0: " << zero);
        NS_TEST_EXPECT_MSG_EQ(Error([](Config& c) {
                                  c.pheromoneFloor = 0.0;
                                  c.threshold = 0.5;
                              }),
                              std::string(), "floor 0 with K > 0 runs");
        const std::string ceiling = Error([](Config& c) { c.pheromoneCeiling = 0.05; });
        NS_TEST_EXPECT_MSG_NE(ceiling.find("PheromoneCeiling"), std::string::npos,
                              "a ceiling below the floor: " << ceiling);
        const std::string initial = Error([](Config& c) { c.initialPheromone = 0.01; });
        NS_TEST_EXPECT_MSG_NE(initial.find("InitialPheromone"), std::string::npos,
                              "an initial pheromone below the floor: " << initial);
        // The base's deferred queue holds what the core holds (#200).
        const auto [packets, age] = QueueLimits();
        const std::string held = Error([packets](Config& c) { c.heldCapacity = packets + 1; });
        NS_TEST_EXPECT_MSG_NE(held.find("HeldCapacity"), std::string::npos,
                              "more held packets than the queue holds: " << held);
        const std::string timeout = Error([age](Config& c) { c.rreqTimeout = age; });
        NS_TEST_EXPECT_MSG_NE(timeout.find("RreqTimeout"), std::string::npos,
                              "a wait the queue does not outlast: " << timeout);
        NS_TEST_EXPECT_MSG_EQ(Error([packets, age](Config& c) {
                                  c.heldCapacity = packets;
                                  c.rreqTimeout = age / 2;
                              }),
                              std::string(), "within the queue's limits runs");
        // A single value out of range is refused by its attribute's checker.
        Ptr<ns3::termite::RoutingProtocol> p = CreateObject<ns3::termite::RoutingProtocol>();
        NS_TEST_EXPECT_MSG_EQ(p->SetAttributeFailSafe("Deposit", DoubleValue(0.0)), false,
                              "a deposit of 0");
        NS_TEST_EXPECT_MSG_EQ(p->SetAttributeFailSafe("Sensitivity", DoubleValue(-1.0)), false,
                              "a negative F");
        NS_TEST_EXPECT_MSG_EQ(p->SetAttributeFailSafe("TableCapacity", UintegerValue(0)), false,
                              "a table of no cell");
        NS_TEST_EXPECT_MSG_EQ(p->SetAttributeFailSafe("DataTtl", UintegerValue(0)), false,
                              "a data TTL of 0");
    }
};

class AttributeRunTestCase : public TestCase {
public:
    AttributeRunTestCase()
        : TestCase("attributes: every default set explicitly changes nothing; Sensitivity "
                   "changes the forwarding (#100)") {}

private:
    /// How often node 0 sent its own packets through node 2, the less
    /// reinforced middle node of the skewed diamond.
    static uint32_t ThroughTwo(const Net& n) {
        uint32_t count = 0;
        for (const auto& line : n.trace) {
            if (line.find(" n0 src=10.1.1.1 ") != std::string::npos &&
                line.find("next=10.1.1.3") != std::string::npos)
                ++count;
        }
        return count;
    }

    void DoRun() override {
        std::vector<std::string> plain;
        {
            const auto n = Diamond(1);
            plain = n->trace;
        }
        // Every attribute set to the value it already has: the run is the
        // default run, decision for decision.
        const auto setAll = [](TermiteHelper& h) {
            const ConfigAttributes all = CoreDefaults();
            for (const auto& [name, v] : all.doubles)
                h.Set(name, DoubleValue(v));
            for (const auto& [name, v] : all.uints)
                h.Set(name, UintegerValue(v));
            for (const auto& [name, v] : all.bools)
                h.Set(name, BooleanValue(v));
        };
        {
            const auto n = Diamond(1, false, setAll);
            NS_TEST_ASSERT_MSG_GT(plain.size(), 0u, "something happened");
            NS_TEST_EXPECT_MSG_EQ((n->trace == plain), true, "explicit defaults: identical trace");
        }
        // Node 0 holds about 3 for node 3 through node 1 and 2 through node
        // 2. F = 0 weighs them alike (eq. 4.3); F = 20 gives node 2
        // (2/3)^20, about 3e-4 of node 1's weight.
        const auto sensitivity = [](double f) {
            return [f](TermiteHelper& h) { h.Set("Sensitivity", DoubleValue(f)); };
        };
        // One network at a time: each takes the same addresses.
        for (const double f : {0.0, 20.0}) {
            const auto n = Diamond(1, false, sensitivity(f), true);
            if (f == 0.0) {
                // F = 0 weighs every neighbour alike at nodes 1 and 2 too, so
                // some packets wander between them; delivery is not asserted.
                NS_TEST_EXPECT_MSG_GT(ThroughTwo(*n), 0u, "F = 0: node 2 carries some");
            } else {
                NS_TEST_EXPECT_MSG_EQ(n->received[3], 12u, "F = 20: every packet delivered");
                NS_TEST_EXPECT_MSG_EQ(ThroughTwo(*n), 0u, "F = 20: node 1 carries all");
            }
        }
    }
};

class TermiteTestSuite : public TestSuite {
public:
    TermiteTestSuite() : TestSuite("termite", Type::UNIT) {
        for (const auto& t : ::termite::core::test::AllTests()) {
            AddTestCase(new TermiteCoreTestCase(t), TestCase::Duration::QUICK);
        }
        AddTestCase(new HeaderRoundtripTestCase, TestCase::Duration::QUICK);
        AddTestCase(new HeaderFuzzTestCase, TestCase::Duration::QUICK);
        AddTestCase(new ChainTestCase, TestCase::Duration::QUICK);
        AddTestCase(new TtlDropTraceTestCase, TestCase::Duration::QUICK);
        AddTestCase(new TtlDropResendTestCase, TestCase::Duration::QUICK);
        AddTestCase(new RouteDiscoveryTestCase(false), TestCase::Duration::QUICK);
        AddTestCase(new RouteDiscoveryTestCase(true), TestCase::Duration::QUICK);
        AddTestCase(new UnknownDestinationTestCase, TestCase::Duration::QUICK);
        AddTestCase(new HeldTwiceTestCase, TestCase::Duration::QUICK);
        AddTestCase(new HeldTwiceDropTestCase, TestCase::Duration::QUICK);
        AddTestCase(new HelloSeedGridTestCase, TestCase::Duration::QUICK);
        AddTestCase(new HelloRestartTestCase, TestCase::Duration::QUICK);
        AddTestCase(new ControlFuzzTestCase, TestCase::Duration::QUICK);
        AddTestCase(new LinkBreakTestCase, TestCase::Duration::QUICK);
        AddTestCase(new ResendFromDataOnlyTestCase, TestCase::Duration::QUICK);
        AddTestCase(new ControlLookalikeTestCase, TestCase::Duration::QUICK);
        AddTestCase(new OverhearTestCase, TestCase::Duration::QUICK);
        AddTestCase(new ObserverTestCase, TestCase::Duration::QUICK);
        AddTestCase(new NodeRestartTestCase(SwarmLifecycleOp::Crash), TestCase::Duration::QUICK);
        AddTestCase(new NodeRestartTestCase(SwarmLifecycleOp::Shutdown), TestCase::Duration::QUICK);
        AddTestCase(new FragmentTestCase, TestCase::Duration::QUICK);
        AddTestCase(new NodeStartsLateTestCase, TestCase::Duration::QUICK);
        AddTestCase(new CrashInReleaseTestCase(false), TestCase::Duration::QUICK);
        AddTestCase(new CrashInReleaseTestCase(true), TestCase::Duration::QUICK);
        AddTestCase(new DownFromSinkTestCase, TestCase::Duration::QUICK);
        AddTestCase(new DeterminismTestCase, TestCase::Duration::QUICK);
#ifdef TERMITE_ROUTING_BENCH
        AddTestCase(MakeTermiteBenchDropsTestCase(), TestCase::Duration::QUICK);
#endif
        AddTestCase(new AttributeDefaultsTestCase, TestCase::Duration::QUICK);
        AddTestCase(new AttributeInvalidTestCase, TestCase::Duration::QUICK);
        AddTestCase(new AttributeRunTestCase, TestCase::Duration::QUICK);
    }
};

TermiteTestSuite g_termiteTestSuite;

}  // namespace
