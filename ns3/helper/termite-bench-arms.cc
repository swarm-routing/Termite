// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// Termite as an arm of swarm-routing/ns3-tools' comparison harness
// (routing-bench, AntHocNet ADR-0027): compiled only when routing-bench is
// installed beside this module (CMakeLists.txt). routing-compare finds this
// file and calls RegisterArms_termite() at start-up; the arm's name is
// `termite`, the token AntHocNet's `adaptive` arm used, so v2.5.0's command
// lines run the new module unchanged. The two never share a build: a
// duplicate name aborts.
#include "ns3/routing-bench-arm.h"
#include "ns3/simulator.h"
#include "ns3/termite-helper.h"
#include "ns3/termite-routing-protocol.h"

#include <type_traits>

namespace ns3 {
namespace termite {
namespace {

class TermiteArm : public bench::Arm {
public:
    std::string Name() const override { return "termite"; }
    void InstallRouting(InternetStackHelper& internet, bench::RunContext&) override {
        internet.SetRoutingHelper(m_helper);
    }
    int64_t AssignStreams(bench::RunContext& run, int64_t stream) override {
        return m_helper.AssignStreams(run.nodes, stream);
    }
    // InstallRouting only names the helper; the monitors TermiteHelper::Install
    // would add (a WifiLinkMonitor per wifi node) are added here instead.
    void AfterStack(bench::RunContext& run) override { SwarmMonitorHelper().Install(run.nodes); }
    // A data packet dropped on Termite's own TTL reaches IPv4 as a no-route
    // error; the arm books its fate as a TTL expiry, so ##DROPID##'s termTtl
    // counts it (#6 B1; swarm-routing/sim-tools#507). It writes the
    // harness's book only: no traffic, and nothing a protocol reads.
    //
    // The booking runs in a ScheduleNow event, after every sink of the event
    // that dropped the packet. A resend stopped by the spent TTL is reported
    // from inside the MAC's DroppedMpdu trace (swarm-core's WifiLinkMonitor,
    // installed in AfterStack, before the harness connects its own
    // CountMacDataDrop to the same trace), and the harness's Mac fate, written
    // after it, would replace a booking made there.
    void ConnectTraces(bench::RunContext& run, bench::Measurement& m) override {
        // Termite resends a packet the MAC gave up on (#202), so its loss
        // events outnumber its lost packets: `# drops` takes its causes from
        // the per-packet book (#347). The book has no key under TCP.
        if (run.transport != "tcp") m.TrackPacketFate();
        BookTtlDrops(run, m);
    }

private:
    /// The 3rd parameter type of a member function: BookPacketFate's fate
    /// enum, named without naming bench::PacketFate.
    template <typename F> struct ThirdArg;
    template <typename C, typename R, typename A, typename B, typename T>
    struct ThirdArg<R (C::*)(A, B, T)> {
        using type = T;
    };
    template <typename M, typename = void> struct CanBook : std::false_type {};
    template <typename M>
    struct CanBook<M, std::void_t<decltype(&M::BookPacketFate)>> : std::true_type {};

    /// routing-bench gained BookPacketFate in sim-tools v1.3.0; a harness
    /// before it (a benchmark cell still pinned to an older commit) builds
    /// this arm unchanged and books nothing.
    template <typename M> static void BookTtlDrops(bench::RunContext& run, M& m) {
        if constexpr (CanBook<M>::value) {
            using Fate = typename ThirdArg<decltype(&M::BookPacketFate)>::type;
            M* mp = &m;
            for (uint32_t i = 0; i < run.nodes.GetN(); ++i) {
                Ptr<RoutingProtocol> p = run.nodes.Get(i)->GetObject<RoutingProtocol>();
                if (!p) continue;
                p->TraceConnectWithoutContext(
                    "TtlDrop", Callback<void, const Ipv4Header&, Ptr<const Packet>>(
                                   [mp](const Ipv4Header& ip, Ptr<const Packet> pkt) {
                                       Simulator::ScheduleNow([mp, ip, pkt] {
                                           mp->BookPacketFate(ip, pkt, Fate::Ttl);
                                       });
                                   }));
            }
        }
    }

    TermiteHelper m_helper;
};

Ptr<bench::Arm> MakeTermiteArm() {
    return Create<TermiteArm>();
}

}  // namespace
}  // namespace termite

namespace bench {

void RegisterArms_termite();

void RegisterArms_termite() {
    RegisterArm("termite",
                "Termite, standalone on swarm-core (Roth & Wicker 2003; Roth 2005 ch. 4)",
                &termite::MakeTermiteArm);
}

}  // namespace bench
}  // namespace ns3
