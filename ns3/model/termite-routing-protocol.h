// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// Termite's ns-3 adapter: an ns3::SwarmRoutingBase that hosts one
// core::Router (core/termite-router.h) per node and carries out its decisions
// (golden rule 10). It only converts: the core's header to and from the bytes
// every data packet carries (TermiteHeader, right after the UDP header, or in
// front of any other transport header), IPv4 addresses to core addresses, and the router's
// RouteDecisions into sends, deliveries and drops. Time, randomness and timers
// are swarm-core's ports over ns-3 (Simulator::Schedule, a stream
// AssignStreams pins), so a fixed seed gives byte-identical runs (org rule 5).
// The protocol constants are attributes, one per core::Config field (#100),
// whose defaults are read from core::Config{}: each sourced in
// docs/fidelity.md, and the adapter repeats none of them. DoInitialize builds
// the router from the attribute values and refuses a combination a router
// cannot run with (ConfigError). Written fresh on
// swarm-core; the UDP port is the one AntHocNet's `termite` arm used.
//
// What the core decides, the adapter does:
//  - data this node originates: SelectNextHop answers no next hop, so
//    SwarmRoutingBase sends the packet through the loopback device to
//    RouteInput, where the transport header is in place; there the core's
//    originate() gives the header to add and the next hop. The IPv4 TTL is
//    given back the decrement that loopback hop cost, as the base does.
//  - data received from a neighbour: the header is read and removed, and
//    core::Router::onReceive decides: Deliver hands the packet without the
//    header to the local transport; Unicast sends it on with the core's new
//    header; Drop drops it through the error callback.
//  - Queue (the destination is unknown, #200): the core holds the header and
//    runs a route request; the adapter holds the packet, the core's header on,
//    in the base's deferred queue (SwarmRoutingBase::Defer). When the core
//    releases the destination (core::IRouterOutput::release), each held
//    packet leaves with the header the core gives it for that hop, or is
//    dropped through its error callback; at the rreq timeout
//    (IRouterOutput::discard) the base drops them (DiscardDeferred).
//  - a datagram this node originates that would exceed the MTU with the
//    header on is cut into IPv4 fragments first, each a packet of its own to
//    the core, with its own header (#98): after the UDP header in the first
//    fragment, at the front of the IPv4 payload in the others. The destination
//    takes each header off and IPv4 reassembles the datagram. A relay whose
//    link has a smaller MTU than the source's drops the packet through its
//    error callback (ERROR_MSGSIZE); a resend above the new link's MTU is lost
//    with a log line, its MAC drop being reported already.
//  - control packets (RREQ, RREP, #200; hello, seed, #201): the core's header
//    alone, as the UDP payload of swarm-core's control sockets on
//    kTermitePort. A hello is a one-hop broadcast (BroadcastControl); every
//    other one goes to a one-hop neighbour (UnicastControl), both through
//    Execute at IP TTL 1, and is sent on hop by hop by the core at each node,
//    so none needs relaying at the IP layer (#156). RecvControl hands a
//    received one to onReceive.
//  - promiscuous reception ([R05] §4.2.2): every 802.11 frame addressed to
//    another node is read too, and a valid header goes to onReceive, which
//    deposits and returns None.
//  - a link failure (swarm-core's WifiLinkMonitor): core::Router::onLinkLost;
//    and a data packet the MAC gave up on (OnDataUndelivered, #202):
//    core::Router::onUndelivered picks another neighbour and the packet is
//    resent with the core's header (ForwardData, on the forwarding callback
//    of the data path), or it is lost.
//  - decay, hellos and seeds: core::Router::start(), on the Timers() port.
//  - node lifecycle (SwarmRoutingBase's Shutdown, Crash and Start, #92): going
//    down clears the core (core::Router::reset) and sends nothing, since ch. 4
//    has no packet for leaving; while down the node neither routes nor
//    overhears; Start runs core::Router::start() again, on the empty table a
//    fresh node has, its phases drawn from the seeded stream.
#ifndef TERMITE_ROUTING_PROTOCOL_H
#define TERMITE_ROUTING_PROTOCOL_H

#include "ns3/net-device.h"
#include "ns3/swarm-route-decision.h"
#include "ns3/swarm-routing-base.h"
#include "ns3/traced-callback.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace termite::core {
class Router;
struct Config;
struct PacketHeader;
}  // namespace termite::core

namespace ns3 {
namespace termite {

/// Termite's simulator-free core (core/), from inside ns3::termite.
namespace core = ::termite::core;

class RoutingProtocol : public SwarmRoutingBase {
public:
    /// UDP port of Termite's control packets (AntHocNet's `termite` arm: 5542):
    /// RREQ and RREP (#200), hello and seed (#201).
    static constexpr uint16_t kTermitePort = 5542;

    static TypeId GetTypeId();
    RoutingProtocol();
    ~RoutingProtocol() override;

    /// The pheromone this node holds for reaching `destination` through
    /// `neighbor`, or 0 when its table has no such cell (or the protocol has
    /// not started).
    double Pheromone(Ipv4Address destination, Ipv4Address neighbor) const;

    /// Why `config` cannot run a router, or "" when it can: the checks
    /// across fields the attributes' checkers cannot make (#100). The
    /// eq. 4.3 weights need pheromoneFloor + threshold > 0 (a best weight of
    /// 0 divides by 0), and pheromoneFloor <= initialPheromone <=
    /// pheromoneCeiling. The base's deferred queue holds the data the core
    /// holds (#200), so it must hold as many packets (heldCapacity <=
    /// `queuePackets`, its MaxPackets) for longer than the core waits
    /// (rreqTimeout < `queueAgeSeconds`, its MaxAge), or held data is lost
    /// before the core decides.
    static std::string ConfigError(const core::Config& config, uint32_t queuePackets,
                                   double queueAgeSeconds);

    /// A data decision this node carried out: the packet's (source, message
    /// ID), the swarm::core::RouteAction as its byte, and the next hop
    /// (Ipv4Address() unless the action is Unicast).
    typedef void (*DataCallback)(Ipv4Address source, uint32_t messageId, uint8_t action,
                                 Ipv4Address nextHop);
    /// A data packet dropped on Termite's own spent TTL (core::Router::
    /// droppedOnTtl): its IPv4 header and the IPv4 payload (from the transport
    /// header on, the UDP header for UDP data), Termite's header off.
    /// The drop reaches IPv4 as a no-route error; this says it was the TTL (#6, B1).
    typedef void (*TtlDropCallback)(const Ipv4Header& header, Ptr<const Packet> packet);

    bool RouteInput(Ptr<const Packet> p, const Ipv4Header& header, Ptr<const NetDevice> idev,
                    const UnicastForwardCallback& ucb, const MulticastForwardCallback& mcb,
                    const LocalDeliverCallback& lcb, const ErrorCallback& ecb) override;
    void SetIpv4(Ptr<Ipv4> ipv4) override;

protected:
    void DoInitialize() override;
    void DoDispose() override;

    uint16_t ControlPort() const override { return kTermitePort; }
    Ipv4Address SelectNextHop(Ipv4Address dst, Ipv4Address src, Ipv4Address prev,
                              Ptr<const Packet> p) override;
    void StartDiscovery(Ipv4Address dst) override;
    void RecvControl(Ptr<Packet> p, Ipv4Address from, Ipv4Address receiver) override;
    void OnLinkFailure(Ipv4Address neighbor) override;
    void OnDataUndelivered(Ptr<const Packet> p, const Ipv4Header& header, Ipv4Address failedNext,
                           Ipv4Address prev) override;
    void DoNodeShutdown() override;
    void DoNodeCrash() override;
    void DoNodeStart() override;

private:
    class Output;  // the core's route-discovery sends (core::IRouterOutput)

    /// Sends a control decision of the core (Unicast of a RREQ or RREP) on a
    /// control socket; any other action sends nothing.
    void SendControl(const swarm::core::RouteDecision<core::PacketHeader>& d);
    /// Carries out the core's release of `destination`: each held packet
    /// leaves with its decision's header, or is dropped (IRouterOutput::release).
    void Release(swarm::core::NodeAddress destination,
                 const std::vector<swarm::core::RouteDecision<core::PacketHeader>>& decisions);
    /// Carries out the core's decision on a data packet: `payload` is the
    /// IPv4 payload without a Termite header; `in` names the packet for the
    /// Data trace when the decision carries no header; `life` is m_life from
    /// before the core was asked.
    void Carry(uint32_t life, const swarm::core::RouteDecision<core::PacketHeader>& d,
               const core::PacketHeader& in, Ptr<const Packet> payload, const Ipv4Header& header,
               int32_t iif, const UnicastForwardCallback& ucb, const LocalDeliverCallback& lcb,
               const ErrorCallback& ecb);
    /// The smallest MTU of this node's interfaces that are up.
    uint32_t SmallestMtu() const;
    /// True when `p` with `header` fits the MTU of the interface ForwardData
    /// sends it to `next` on.
    bool FitsMtu(Ptr<const Packet> p, const Ipv4Header& header, Ipv4Address next) const;
    /// `payload` and `header` as they are when they fit the MTU with Termite's
    /// header on, else cut into IPv4 fragments that do (#98).
    std::vector<std::pair<Ptr<const Packet>, Ipv4Header>> Fragments(Ptr<const Packet> payload,
                                                                    const Ipv4Header& header) const;
    /// ForwardData, or a drop through `ecb` when the packet is above the MTU
    /// towards `next` (#98).
    void Forward(Ptr<const Packet> p, const Ipv4Header& header, Ipv4Address next,
                 const UnicastForwardCallback& ucb, const ErrorCallback& ecb);
    /// Promiscuous receive handler: frames addressed to other nodes.
    void Overhear(Ptr<NetDevice> device, Ptr<const Packet> frame, uint16_t protocol,
                  const Address& from, const Address& to, NetDevice::PacketType type);

    /// How often this node went down (#92). A trace or an error callback may
    /// take it down while a packet is carried out: code that compares this
    /// with the value it began with sends nothing for the life that ended.
    uint32_t m_life = 0;

    /// The core::Config the attributes name (#100); built in DoInitialize.
    core::Config MakeConfig() const;

    // The attributes, one per core::Config field (#100, #259); their
    // defaults are core::Config{}'s, set in the constructor and GetTypeId.
    double m_initialPheromone;
    double m_pheromoneCeiling;
    double m_pheromoneFloor;
    double m_decayRate;
    double m_decayPeriod;
    double m_threshold;
    double m_sensitivity;
    double m_deposit;
    bool m_deadEndBounce;
    uint8_t m_dataTtl;
    double m_rreqTimeout;
    uint32_t m_rreqsPerRequest;
    uint8_t m_rreqTtl;
    uint8_t m_rrepTtl;
    double m_helloPeriod;
    double m_helloPhase;
    double m_helloReplyJitter;
    double m_seedPeriod;
    uint8_t m_seedTtl;
    uint32_t m_heldCapacity;
    uint32_t m_duplicateListSize;
    uint32_t m_depositRecordSize;
    uint32_t m_tableCapacity;
    bool m_deterministicMath;
    std::unique_ptr<Output> m_output;  // declared before the router: outlives it
    std::unique_ptr<core::Router> m_router;
    TracedCallback<Ipv4Address, uint32_t, uint8_t, Ipv4Address> m_dataTrace;
    TracedCallback<const Ipv4Header&, Ptr<const Packet>> m_ttlDropTrace;
    /// The forwarding callback of the last data packet RouteInput handled,
    /// for resends after a MAC failure (#202).
    UnicastForwardCallback m_dataUcb;
    /// The node's IPv4, kept so RouteInput does not look it up per packet (#42).
    Ptr<Ipv4> m_ip;
};

}  // namespace termite
}  // namespace ns3

#endif  // TERMITE_ROUTING_PROTOCOL_H
