// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// Termite on a fresh static network: a 4 x 4 802.11b grid, 200 m apart
// (250 m range, so each node hears only the nodes beside it), no trail laid.
// The nodes learn their neighbours from hellos (#201) and other nodes from
// seeds, and data to a node never heard from is found by a route request
// (#200). Three UDP flows across the grid, 64 B every 0.25 s.
//
// Prints one ##FLOW## line per flow (packets sent and received) and one
// ##TRACE## line: the count and an FNV-1a hash of every data decision the
// nodes carried out, in order (the adapter's Data trace). CI's determinism
// gate runs it twice with --seed=1 (byte-identical output) and once with
// --seed=2 (different output); the seed itself is not printed (org rule 5).
#include "ns3/command-line.h"
#include "ns3/inet-socket-address.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/mobility-helper.h"
#include "ns3/simulator.h"
#include "ns3/socket.h"
#include "ns3/string.h"
#include "ns3/swarm-core-module.h"
#include "ns3/termite-helper.h"
#include "ns3/termite-routing-protocol.h"
#include "ns3/udp-socket-factory.h"
#include "ns3/wifi-helper.h"
#include "ns3/yans-wifi-helper.h"

#include <cstdint>
#include <iostream>
#include <sstream>
#include <vector>

using namespace ns3;

namespace {

constexpr uint16_t kPort = 9;
constexpr uint32_t kSide = 4;
constexpr double kSpacing = 200.0;

uint64_t g_decisions = 0;
uint64_t g_hash = 0xCBF29CE484222325ULL;
std::vector<uint32_t> g_received;

void Data(std::string node, Ipv4Address source, uint32_t id, uint8_t action, Ipv4Address next) {
    std::ostringstream os;
    os << Simulator::Now().GetNanoSeconds() << ' ' << node << ' ' << source << ' ' << id << ' '
       << int{action} << ' ' << next << '\n';
    for (char ch : os.str()) {
        g_hash ^= static_cast<uint8_t>(ch);
        g_hash *= 0x100000001B3ULL;
    }
    ++g_decisions;
}

void Receive(uint32_t flow, Ptr<Socket> s) {
    while (s->Recv()) {
        ++g_received[flow];
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    uint32_t seed = 1;
    double time = 40.0;
    CommandLine cmd(__FILE__);
    cmd.AddValue("seed", "run number of the seeded streams", seed);
    cmd.AddValue("time", "simulated seconds", time);
    cmd.Parse(argc, argv);
    SwarmCoreSeed(seed);

    NodeContainer nodes;
    nodes.Create(kSide * kSide);
    MobilityHelper mobility;
    mobility.SetPositionAllocator("ns3::GridPositionAllocator", "MinX", DoubleValue(0.0), "MinY",
                                  DoubleValue(0.0), "DeltaX", DoubleValue(kSpacing), "DeltaY",
                                  DoubleValue(kSpacing), "GridWidth", UintegerValue(kSide),
                                  "LayoutType", StringValue("RowFirst"));
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(nodes);

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211b);
    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode",
                                 StringValue("DsssRate2Mbps"), "ControlMode",
                                 StringValue("DsssRate1Mbps"));
    YansWifiChannelHelper channel;
    channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
    channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange", DoubleValue(250.0));
    YansWifiPhyHelper phy;
    phy.SetChannel(channel.Create());
    WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");
    NetDeviceContainer devs = wifi.Install(phy, mac, nodes);

    TermiteHelper termite;
    termite.Install(nodes);
    Ipv4AddressHelper address;
    address.SetBase("10.1.1.0", "255.255.255.0");
    Ipv4InterfaceContainer ifs = address.Assign(devs);
    int64_t stream = termite.AssignStreams(nodes, 0);
    stream += WifiHelper::AssignStreams(devs, stream);
    InternetStackHelper().AssignStreams(nodes, stream);

    for (uint32_t i = 0; i < nodes.GetN(); ++i) {
        nodes.Get(i)->GetObject<ns3::termite::RoutingProtocol>()->TraceConnect(
            "Data", std::to_string(i), MakeCallback(&Data));
    }

    // Corner to corner both ways, and across the middle: 6, 6 and 3 hops.
    const std::vector<std::pair<uint32_t, uint32_t>> flows{{0, 15}, {15, 0}, {4, 7}};
    g_received.assign(flows.size(), 0);
    std::vector<uint32_t> sent(flows.size(), 0);
    std::vector<Ptr<Socket>> sockets;
    for (uint32_t f = 0; f < flows.size(); ++f) {
        const auto [from, to] = flows[f];
        Ptr<Socket> sink = Socket::CreateSocket(nodes.Get(to), UdpSocketFactory::GetTypeId());
        sink->Bind(InetSocketAddress(Ipv4Address::GetAny(), static_cast<uint16_t>(kPort + f)));
        sink->SetRecvCallback(MakeBoundCallback(&Receive, f));
        sockets.push_back(sink);
        Ptr<Socket> src = Socket::CreateSocket(nodes.Get(from), UdpSocketFactory::GetTypeId());
        sockets.push_back(src);
        for (double t = 2.0 + 0.05 * f; t < time - 2.0; t += 0.25) {
            Simulator::Schedule(Seconds(t), [src, to = ifs.GetAddress(to), f] {
                src->SendTo(Create<Packet>(64), 0,
                            InetSocketAddress(to, static_cast<uint16_t>(kPort + f)));
            });
            ++sent[f];
        }
    }

    Simulator::Stop(Seconds(time));
    Simulator::Run();
    for (uint32_t f = 0; f < flows.size(); ++f) {
        std::cout << "##FLOW## src=" << flows[f].first << " dst=" << flows[f].second
                  << " sent=" << sent[f] << " received=" << g_received[f] << "\n";
    }
    std::cout << "##TRACE## decisions=" << g_decisions << " fnv=" << std::hex << g_hash << std::dec
              << "\n";
    for (auto& s : sockets)
        s->Close();
    Simulator::Destroy();
    return 0;
}
