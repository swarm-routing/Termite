// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
#include "termite-routing-protocol.h"

#include "termite-header.h"
#include "termite-router.h"

#include "ns3/boolean.h"
#include "ns3/ipv4.h"
#include "ns3/log.h"
#include "ns3/loopback-net-device.h"
#include "ns3/node.h"
#include "ns3/swarm-ns3-ports.h"
#include "ns3/udp-header.h"

#include <deque>
#include <map>

namespace ns3 {
namespace termite {

NS_LOG_COMPONENT_DEFINE("TermiteRoutingProtocol");
NS_OBJECT_ENSURE_REGISTERED(RoutingProtocol);

namespace {

/// EtherType of IPv4, the frames the promiscuous handler reads. Spelled out:
/// ns-3 deprecates its protocol-number constants between releases.
constexpr uint16_t kIpv4EtherType = 0x0800;

using swarm::core::RouteAction;
using Decision = swarm::core::RouteDecision<core::PacketHeader>;

/// A control packet: the core's header alone, the UDP payload of a control
/// socket on kTermitePort.
Ptr<Packet> EncodeControl(const core::PacketHeader& h) {
    Ptr<Packet> p = Create<Packet>();
    p->AddHeader(TermiteHeader(h));
    return p;
}

}  // namespace

/// The core's route-discovery sends (#200), carried out by the adapter.
class RoutingProtocol::Output : public core::IRouterOutput {
public:
    explicit Output(RoutingProtocol& protocol) : m_protocol(protocol) {}
    void sendControl(const Decision& decision) override { m_protocol.SendControl(decision); }
    void release(core::NodeAddress destination, const std::vector<Decision>& decisions) override {
        m_protocol.Release(destination, decisions);
    }
    void discard(core::NodeAddress destination, std::size_t /*count*/) override {
        // Fidelity "ch. 4: unknown destination": the rreq timeout passed; the
        // base drops every packet held for it through its error callback.
        m_protocol.DiscardDeferred(ToIpv4Address(destination));
    }

private:
    RoutingProtocol& m_protocol;
};

TypeId RoutingProtocol::GetTypeId() {
    static TypeId tid =
        TypeId("ns3::termite::RoutingProtocol")
            .SetParent<SwarmRoutingBase>()
            .SetGroupName("Termite")
            .AddConstructor<RoutingProtocol>()
            .AddAttribute("DeterministicMath",
                          "Use swarm-core's deterministic exp and pow (the same bits on every "
                          "platform) for the decay factor and the forwarding weights, not the "
                          "libm's. Off by default (fidelity: ch. 4 deterministic math, #259).",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_deterministicMath),
                          MakeBooleanChecker())
            .AddTraceSource("Data",
                            "A data decision this node carried out (source, message ID, "
                            "RouteAction byte, next hop).",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_dataTrace),
                            "ns3::termite::RoutingProtocol::DataCallback");
    // The packet kinds' names for the observer's ControlTx/ControlRx readers (#41),
    // registered once with the TypeId: a table set later through
    // SwarmRoutingHelper::SetKindNames replaces it and is not reset here.
    [[maybe_unused]] static const bool kindNames = [] {
        SwarmRoutingBase::SetKindNames(tid, core::kPacketKindNames);
        return true;
    }();
    return tid;
}

RoutingProtocol::RoutingProtocol() = default;

RoutingProtocol::~RoutingProtocol() = default;

void RoutingProtocol::DoInitialize() {
    // The interfaces are up by now (addresses are assigned before the
    // simulation starts), so the node's address is known. The protocol
    // constants are core::Config's defaults, each sourced in docs/fidelity.md.
    core::Config config;
    config.deterministicMath = m_deterministicMath;
    m_router = std::make_unique<core::Router>(ToNodeAddress(MainAddress()), config, Rng(),
                                              Timers());
    m_output = std::make_unique<Output>(*this);
    m_router->setObserver(&Observer());
    m_router->setOutput(m_output.get());
    m_router->start();
    // Promiscuous reception ([R05] §4.2.2): frames addressed to other nodes,
    // on every device but the loopback.
    if (Ptr<Node> node = GetObject<Node>()) {
        for (uint32_t i = 0; i < node->GetNDevices(); ++i) {
            Ptr<NetDevice> dev = node->GetDevice(i);
            if (DynamicCast<LoopbackNetDevice>(dev)) continue;
            node->RegisterProtocolHandler(MakeCallback(&RoutingProtocol::Overhear, this),
                                          kIpv4EtherType, dev, true);
        }
    }
    SwarmRoutingBase::DoInitialize();
}

void RoutingProtocol::DoDispose() {
    // The base cancels the core's pending timers first; then the router goes.
    SwarmRoutingBase::DoDispose();
    m_router.reset();
    m_output.reset();
}

double RoutingProtocol::Pheromone(Ipv4Address destination, Ipv4Address neighbor) const {
    if (!m_router) return 0.0;
    const auto d = ToNodeAddress(destination);
    const auto n = ToNodeAddress(neighbor);
    return m_router->table().contains(d, n) ? m_router->table().get(d, n) : 0.0;
}

Ipv4Address RoutingProtocol::SelectNextHop(Ipv4Address /*dst*/, Ipv4Address /*src*/,
                                           Ipv4Address /*prev*/, Ptr<const Packet> /*p*/) {
    // No next hop in RouteOutput: the transport header is added after it, and
    // the Termite header goes right after a UDP header (in front of any other
    // transport header), so it needs the transport header on. The base sends
    // the packet through the loopback device to RouteInput, which originates it.
    return Ipv4Address();
}

void RoutingProtocol::StartDiscovery(Ipv4Address /*dst*/) {
    // Defer calls it for every packet held; the core started the route
    // request (or joined a pending one) when it returned Queue (#200).
}

void RoutingProtocol::RecvControl(Ptr<Packet> p, Ipv4Address from, Ipv4Address /*receiver*/) {
    // A control packet is the header alone: kPacketWireSize bytes, no more.
    if (!m_router || p->GetSize() != core::kPacketWireSize) return;
    TermiteHeader th;
    p->RemoveHeader(th);
    // A control packet is the header alone; data never comes this way.
    if (!th.IsValid() || th.Get().type == core::PacketType::Data) {
        NS_LOG_DEBUG("no valid Termite control header from " << from);
        return;
    }
    SendControl(m_router->onReceive(th.Get()));
}

void RoutingProtocol::SendControl(const Decision& d) {
    // A RREQ, RREP, seed or hello reply: Unicast to a one-hop neighbour; a
    // hello: Broadcast on every interface (#201). Both at IPv4 TTL 1 (#156).
    // None and Drop send nothing.
    if (d.action == RouteAction::Unicast || d.action == RouteAction::Broadcast)
        Execute(d, EncodeControl);
}

void RoutingProtocol::Release(core::NodeAddress destination,
                              const std::vector<Decision>& decisions) {
    // The held packets carry the header the core held them with, so each is
    // matched to its decision by (source, destination, message ID).
    // A copy that arrived twice before the destination was known is held
    // twice under one key, each with its own decision (its own arrival link
    // excluded): both lists are in hold order, so each entry takes the next
    // decision of its key.
    std::map<core::PacketKey, std::deque<const Decision*>> byKey;
    for (const Decision& d : decisions) {
        if (d.message) byKey[core::keyOf(*d.message)].push_back(&d);
    }
    for (DeferredPacket& e : GetDeferredQueue()->Release(ToIpv4Address(destination))) {
        const uint8_t protocol = e.header.GetProtocol();
        const auto held = ReadPacketHeader(e.packet, protocol);
        const Decision* decision = nullptr;
        if (held) {
            auto it = byKey.find(core::keyOf(*held));
            if (it != byKey.end() && !it->second.empty()) {
                decision = it->second.front();
                it->second.pop_front();
            }
        }
        const Ptr<Packet> payload = held ? StripPacketHeader(e.packet, protocol) : e.packet->Copy();
        Ipv4Header out = e.header;
        if (!decision || decision->action != RouteAction::Unicast) {
            // Dropped by the core (TTL, a dead end), or a packet it no
            // longer holds: dropped through its error callback.
            if (held) {
                m_dataTrace(ToIpv4Address(held->source), held->messageId,
                            static_cast<uint8_t>(RouteAction::Drop), Ipv4Address());
            }
            out.SetPayloadSize(payload->GetSize());
            if (!e.ecb.IsNull()) e.ecb(payload, out, Socket::ERROR_NOROUTETOHOST);
            continue;
        }
        const Decision& d = *decision;
        const Ipv4Address next = ToIpv4Address(d.nextHop);
        m_dataTrace(ToIpv4Address(held->source), held->messageId,
                    static_cast<uint8_t>(RouteAction::Unicast), next);
        Ptr<Packet> q = AddPacketHeader(payload, protocol, *d.message);
        out.SetPayloadSize(q->GetSize());
        GetDeferredQueue()->NoteForwarded(e);
        ForwardData(q, out, next, e.ucb);
    }
}

void RoutingProtocol::OnLinkFailure(Ipv4Address neighbor) {
    if (m_router) m_router->onLinkLost(ToNodeAddress(neighbor));
}

void RoutingProtocol::OnDataUndelivered(Ptr<const Packet> p, const Ipv4Header& header,
                                        Ipv4Address /*failedNext*/, Ipv4Address prev) {
    // Fidelity "ch. 4: a packet whose next hop has gone may be resent"
    // ([R05] §4.3.4; #202). OnLinkFailure has removed the row already; the
    // core's header on the packet names the next hop it left for.
    if (!m_router) return;
    const uint8_t protocol = header.GetProtocol();
    const auto sent = ReadPacketHeader(p, protocol);
    if (!sent) return;
    const Decision d = m_router->onUndelivered(*sent, ToNodeAddress(prev));
    const Ipv4Address next =
        d.action == RouteAction::Unicast ? ToIpv4Address(d.nextHop) : Ipv4Address();
    m_dataTrace(ToIpv4Address(sent->source), sent->messageId, static_cast<uint8_t>(d.action), next);
    if (d.action != RouteAction::Unicast || !d.message) return;  // lost, as before #202
    Ptr<Packet> q = AddPacketHeader(StripPacketHeader(p, protocol), protocol, *d.message);
    Ipv4Header out = header;
    out.SetPayloadSize(q->GetSize());
    // ForwardData with the callback captured on the data path, not
    // ResendData: the base's callback is set only once this node has
    // received control through the base's RouteInput (CodeRabbit on #253).
    if (!m_dataUcb.IsNull()) ForwardData(q, out, next, m_dataUcb);
}

bool RoutingProtocol::RouteInput(Ptr<const Packet> p, const Ipv4Header& header,
                                 Ptr<const NetDevice> idev, const UnicastForwardCallback& ucb,
                                 const MulticastForwardCallback& mcb,
                                 const LocalDeliverCallback& lcb, const ErrorCallback& ecb) {
    const Ipv4Address dst = header.GetDestination();
    Ptr<Ipv4> ipv4 = idev ? idev->GetNode()->GetObject<Ipv4>() : nullptr;
    bool control = false;
    if (header.GetProtocol() == kUdpProtocol) {
        UdpHeader udp;
        // A control packet leaves a control socket bound to kTermitePort, so
        // both its ports are kTermitePort. A data packet keeps its own UDP
        // header first (the Termite header rides right after it, #95), so its
        // ports are the application's.
        control = p->PeekHeader(udp) && udp.GetSourcePort() == kTermitePort &&
                  udp.GetDestinationPort() == kTermitePort;
    }
    // Control packets, broadcast and multicast are the base's.
    if (!m_router || !ipv4 || control || dst.IsBroadcast() || dst.IsMulticast()) {
        return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
    }
    const int32_t iif = ipv4->GetInterfaceForDevice(idev);
    // The forwarding callback for resends (#202): the base keeps its own only
    // from its RouteInput, which Termite's data never passes through.
    if (!ucb.IsNull()) m_dataUcb = ucb;
    if (DynamicCast<const LoopbackNetDevice>(idev)) {
        if (ipv4->IsDestinationAddress(dst, iif)) {
            return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
        }
        // This node's own data, sent here by RouteOutput. It leaves through
        // ucb -> IpForward, which decrements the TTL for a hop no radio
        // carried: add it back (as SwarmRoutingBase does for its loopback).
        Ipv4Header own = header;
        own.SetTtl(header.GetTtl() + 1);
        const auto d = m_router->originate(ToNodeAddress(dst));
        const core::PacketHeader in{core::PacketType::Data, ToNodeAddress(MainAddress())};
        Carry(d, d.message ? *d.message : in, p, own, iif, ucb, lcb, ecb);
        return true;
    }
    // From a neighbour: the Termite header rides after the UDP header (in
    // front of any other transport header).
    const uint8_t protocol = header.GetProtocol();
    const auto h = ReadPacketHeader(p, protocol);
    if (!h || h->destination != ToNodeAddress(dst)) {
        NS_LOG_DEBUG("no valid Termite header on a data packet for " << dst);
        return false;
    }
    Carry(m_router->onReceive(*h), *h, StripPacketHeader(p, protocol), header, iif, ucb, lcb, ecb);
    return true;
}

void RoutingProtocol::Carry(const swarm::core::RouteDecision<core::PacketHeader>& d,
                            const core::PacketHeader& in, Ptr<const Packet> payload,
                            const Ipv4Header& header, int32_t iif,
                            const UnicastForwardCallback& ucb, const LocalDeliverCallback& lcb,
                            const ErrorCallback& ecb) {
    const Ipv4Address next =
        d.action == RouteAction::Unicast ? ToIpv4Address(d.nextHop) : Ipv4Address();
    m_dataTrace(ToIpv4Address(in.source), in.messageId, static_cast<uint8_t>(d.action), next);
    Ipv4Header out = header;
    switch (d.action) {
    case RouteAction::Unicast: {
        // The core's header for this hop, right after the UDP header (in
        // front of any other transport header).
        Ptr<Packet> q = AddPacketHeader(payload, header.GetProtocol(), *d.message);
        out.SetPayloadSize(q->GetSize());
        ForwardData(q, out, next, ucb);
        return;
    }
    case RouteAction::Deliver:
        out.SetPayloadSize(payload->GetSize());
        if (!lcb.IsNull()) lcb(payload, out, static_cast<uint32_t>(iif));
        return;
    case RouteAction::None:
        // A frame the core only learns from (not addressed data): nothing to send.
        return;
    case RouteAction::Queue: {
        // Fidelity "ch. 4: unknown destination" (#200): held with the header
        // the core holds, until Release or the rreq timeout (Output::discard).
        Ptr<Packet> q = AddPacketHeader(payload, header.GetProtocol(), *d.message);
        out.SetPayloadSize(q->GetSize());
        Defer(q, out, ucb, ecb);
        return;
    }
    default:
        // Drop (a full held buffer, the TTL, a dead end, a duplicate).
        out.SetPayloadSize(payload->GetSize());
        if (!ecb.IsNull()) ecb(payload, out, Socket::ERROR_NOROUTETOHOST);
        return;
    }
}

void RoutingProtocol::Overhear(Ptr<NetDevice> /*device*/, Ptr<const Packet> frame,
                               uint16_t /*protocol*/, const Address& /*from*/,
                               const Address& /*to*/, NetDevice::PacketType type) {
    // Only frames addressed to another node: the rest arrive through RouteInput.
    if (type != NetDevice::PACKET_OTHERHOST || !m_router) return;
    Ptr<Packet> q = frame->Copy();
    Ipv4Header ip;
    if (q->GetSize() < ip.GetSerializedSize()) return;
    q->RemoveHeader(ip);
    if (ip.GetFragmentOffset() != 0) return;  // only a first fragment carries the header
    const auto h = ReadPacketHeader(q, ip.GetProtocol());
    if (!h || h->nextHop == m_router->self()) return;
    m_router->onReceive(*h);  // deposits once; an overheard frame is never forwarded
}

}  // namespace termite
}  // namespace ns3
