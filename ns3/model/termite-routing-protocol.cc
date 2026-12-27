// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
#include "termite-routing-protocol.h"

#include "termite-header.h"
#include "termite-router.h"

#include "ns3/abort.h"
#include "ns3/boolean.h"
#include "ns3/double.h"
#include "ns3/ipv4.h"
#include "ns3/log.h"
#include "ns3/loopback-net-device.h"
#include "ns3/node.h"
#include "ns3/nstime.h"
#include "ns3/swarm-deferred-packet-queue.h"
#include "ns3/swarm-ns3-ports.h"
#include "ns3/udp-header.h"
#include "ns3/uinteger.h"

#include <algorithm>
#include <deque>
#include <limits>
#include <map>
#include <sstream>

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
    // One attribute per core::Config field (#100), each default read from
    // core::Config{}: the adapter repeats no constant (docs/fidelity.md).
    static const core::Config d{};
    static TypeId tid =
        TypeId("ns3::termite::RoutingProtocol")
            .SetParent<SwarmRoutingBase>()
            .SetGroupName("Termite")
            .AddConstructor<RoutingProtocol>()
            .AddAttribute(
                "InitialPheromone",
                "Pheromone of every cell of a new destination column, and of a new neighbour's "
                "row and column, in [PheromoneFloor, PheromoneCeiling] (fidelity: ch. 4 initial "
                "pheromone, [R05] Table 4.1).",
                DoubleValue(d.initialPheromone),
                MakeDoubleAccessor(&RoutingProtocol::m_initialPheromone),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "PheromoneCeiling",
                "The most a cell holds, >= PheromoneFloor (fidelity: ch. 4 pheromone ceiling, "
                "[R05] Table 4.1).",
                DoubleValue(d.pheromoneCeiling),
                MakeDoubleAccessor(&RoutingProtocol::m_pheromoneCeiling),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "PheromoneFloor",
                "The least a known cell holds, and the value a column or row must reach to be "
                "removed, >= 0; PheromoneFloor + Threshold > 0 (fidelity: ch. 4 pheromone floor, "
                "[R05] Table 4.1).",
                DoubleValue(d.pheromoneFloor),
                MakeDoubleAccessor(&RoutingProtocol::m_pheromoneFloor),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "DecayRate",
                "Decay rate tau: every cell is multiplied by e^(-tau) once per DecayPeriod (eq. "
                "4.2), >= 0 (fidelity: ch. 4 decay rate, [R05] Table 4.1).",
                DoubleValue(d.decayRate), MakeDoubleAccessor(&RoutingProtocol::m_decayRate),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "DecayPeriod",
                "Seconds between two decays, >= 0; 0 never decays (fidelity: ch. 4 decay period, "
                "[R05] Table 4.1).",
                DoubleValue(d.decayPeriod), MakeDoubleAccessor(&RoutingProtocol::m_decayPeriod),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "Threshold",
                "Pheromone threshold K of eq. 4.3, >= 0 (fidelity: ch. 4 pheromone threshold, "
                "[R05] 4.2.5).",
                DoubleValue(d.threshold), MakeDoubleAccessor(&RoutingProtocol::m_threshold),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute("Sensitivity",
                          "Pheromone sensitivity F, the exponent of eq. 4.3, >= 0 (fidelity: ch. 4 "
                          "pheromone sensitivity, [RW03] eq. 3, #6).",
                          DoubleValue(d.sensitivity),
                          MakeDoubleAccessor(&RoutingProtocol::m_sensitivity),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "Deposit",
                "Pheromone deposit per packet gamma_c, the constant of eq. 4.1, > 0 (fidelity: "
                "ch. 4 pheromone deposit per packet, #4, #6).",
                DoubleValue(d.deposit), MakeDoubleAccessor(&RoutingProtocol::m_deposit),
                MakeDoubleChecker<double>(std::numeric_limits<double>::min()))
            .AddAttribute(
                "DeadEndBounce",
                "A data packet whose only neighbour is its arrival link is sent back on it "
                "instead of dropped: a default-off mechanism beyond the paper (fidelity: ch. 4 no "
                "next hop although the destination is known, #4, #6).",
                BooleanValue(d.deadEndBounce),
                MakeBooleanAccessor(&RoutingProtocol::m_deadEndBounce), MakeBooleanChecker())
            .AddAttribute(
                "DataTtl",
                "Hops a data packet may take, >= 1 (fidelity: ch. 4 data TTL, [R05] Table 4.1).",
                UintegerValue(d.dataTtl), MakeUintegerAccessor(&RoutingProtocol::m_dataTtl),
                MakeUintegerChecker<uint8_t>(1))
            .AddAttribute(
                "RreqTimeout",
                "Seconds a route request waits; data held for a destination still unknown by then "
                "is dropped, > 0 (fidelity: ch. 4 rreq timeout, [R05] Table 4.1).",
                DoubleValue(d.rreqTimeout), MakeDoubleAccessor(&RoutingProtocol::m_rreqTimeout),
                MakeDoubleChecker<double>(std::numeric_limits<double>::min()))
            .AddAttribute(
                "RreqsPerRequest",
                "Independent RREQ walks per route request, >= 1 (fidelity: ch. 4 RREQs per route "
                "request, [R05] Table 4.1).",
                UintegerValue(d.rreqsPerRequest),
                MakeUintegerAccessor(&RoutingProtocol::m_rreqsPerRequest),
                MakeUintegerChecker<uint32_t>(1))
            .AddAttribute("RreqTtl",
                          "Hops a RREQ may take, >= 1 (fidelity: ch. 4 RREQ TTL, [R05] Table 4.1).",
                          UintegerValue(d.rreqTtl),
                          MakeUintegerAccessor(&RoutingProtocol::m_rreqTtl),
                          MakeUintegerChecker<uint8_t>(1))
            .AddAttribute("RrepTtl",
                          "Hops a RREP may take, >= 1 (fidelity: ch. 4 RREP TTL, [R05] Table 4.1).",
                          UintegerValue(d.rrepTtl),
                          MakeUintegerAccessor(&RoutingProtocol::m_rrepTtl),
                          MakeUintegerChecker<uint8_t>(1))
            .AddAttribute(
                "HelloPeriod",
                "Seconds between hellos while the table is empty, >= 0; 0 sends none (fidelity: "
                "ch. 4 hello period, [R05] Table 4.1).",
                DoubleValue(d.helloPeriod), MakeDoubleAccessor(&RoutingProtocol::m_helloPeriod),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "HelloPhase",
                "The first hello of a run leaves U[0, this) seconds after start or after the "
                "table empties, >= 0 (fidelity: ch. 4 first hello phase, repo choice, #201).",
                DoubleValue(d.helloPhase), MakeDoubleAccessor(&RoutingProtocol::m_helloPhase),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute("HelloReplyJitter",
                          "A hello reply leaves U[0, this) seconds after the hello is heard, >= 0 "
                          "(fidelity: ch. 4 hello reply delay or jitter, repo choice, #201).",
                          DoubleValue(d.helloReplyJitter),
                          MakeDoubleAccessor(&RoutingProtocol::m_helloReplyJitter),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute(
                "SeedPeriod",
                "Seconds between two seeds, the first U[0, this) after start, >= 0; 0 sends none "
                "(fidelity: ch. 4 seed period, [R05] Table 4.1).",
                DoubleValue(d.seedPeriod), MakeDoubleAccessor(&RoutingProtocol::m_seedPeriod),
                MakeDoubleChecker<double>(0.0))
            .AddAttribute("SeedTtl",
                          "Hops a seed may take, >= 1 (fidelity: ch. 4 seed TTL, [R05] Table 4.1).",
                          UintegerValue(d.seedTtl),
                          MakeUintegerAccessor(&RoutingProtocol::m_seedTtl),
                          MakeUintegerChecker<uint8_t>(1))
            .AddAttribute(
                "HeldCapacity",
                "Data packets held for unknown destinations, all destinations, >= 1 (fidelity: "
                "ch. 4 pending-packet buffer capacity, repo choice, #200; org rule 7).",
                UintegerValue(d.heldCapacity),
                MakeUintegerAccessor(&RoutingProtocol::m_heldCapacity),
                MakeUintegerChecker<uint32_t>(1))
            .AddAttribute(
                "DuplicateListSize",
                "Forwarded message IDs the duplicate list holds, >= 1 (fidelity: ch. 4 duplicate "
                "(message-ID) list size, repo choice, #4; org rule 7).",
                UintegerValue(d.duplicateListSize),
                MakeUintegerAccessor(&RoutingProtocol::m_duplicateListSize),
                MakeUintegerChecker<uint32_t>(1))
            .AddAttribute(
                "DepositRecordSize",
                "Message IDs deposited for, overheard ones included, >= 1 (fidelity: ch. 4 "
                "deposited-ID record size, repo choice, #6; org rule 7).",
                UintegerValue(d.depositRecordSize),
                MakeUintegerAccessor(&RoutingProtocol::m_depositRecordSize),
                MakeUintegerChecker<uint32_t>(1))
            .AddAttribute(
                "TableCapacity",
                "Cells the pheromone table holds, >= 1 (fidelity: ch. 4 pheromone table cap, repo "
                "choice, #6; org rule 7).",
                UintegerValue(d.tableCapacity),
                MakeUintegerAccessor(&RoutingProtocol::m_tableCapacity),
                MakeUintegerChecker<uint32_t>(1))
            .AddAttribute(
                "DeterministicMath",
                "Use swarm-core's deterministic exp and pow (the same bits on every platform) for "
                "the decay factor and the forwarding weights, not the libm's (fidelity: ch. 4 "
                "deterministic math, #259).",
                BooleanValue(d.deterministicMath),
                MakeBooleanAccessor(&RoutingProtocol::m_deterministicMath), MakeBooleanChecker())
            .AddTraceSource("Data",
                            "A data decision this node carried out (source, message ID, "
                            "RouteAction byte, next hop).",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_dataTrace),
                            "ns3::termite::RoutingProtocol::DataCallback")
            .AddTraceSource("TtlDrop",
                            "A data packet dropped on Termite's own spent TTL (IPv4 header, "
                            "the IPv4 payload with Termite's header off), fired before its "
                            "error callback (#6, B1).",
                            MakeTraceSourceAccessor(&RoutingProtocol::m_ttlDropTrace),
                            "ns3::termite::RoutingProtocol::TtlDropCallback");
    // The packet kinds' names for the observer's ControlTx/ControlRx readers (#41),
    // registered once with the TypeId: a table set later through
    // SwarmRoutingHelper::SetKindNames replaces it and is not reset here.
    [[maybe_unused]] static const bool kindNames = [] {
        SwarmRoutingBase::SetKindNames(tid, core::kPacketKindNames);
        return true;
    }();
    return tid;
}

// The attributes' values are set when the object is built through its TypeId
// (CreateObject, an ObjectFactory); these are the same defaults for any other
// construction: core::Config's (#100).
RoutingProtocol::RoutingProtocol()
    : m_initialPheromone(core::Config{}.initialPheromone),
      m_pheromoneCeiling(core::Config{}.pheromoneCeiling),
      m_pheromoneFloor(core::Config{}.pheromoneFloor), m_decayRate(core::Config{}.decayRate),
      m_decayPeriod(core::Config{}.decayPeriod), m_threshold(core::Config{}.threshold),
      m_sensitivity(core::Config{}.sensitivity), m_deposit(core::Config{}.deposit),
      m_deadEndBounce(core::Config{}.deadEndBounce), m_dataTtl(core::Config{}.dataTtl),
      m_rreqTimeout(core::Config{}.rreqTimeout),
      m_rreqsPerRequest(static_cast<uint32_t>(core::Config{}.rreqsPerRequest)),
      m_rreqTtl(core::Config{}.rreqTtl), m_rrepTtl(core::Config{}.rrepTtl),
      m_helloPeriod(core::Config{}.helloPeriod), m_helloPhase(core::Config{}.helloPhase),
      m_helloReplyJitter(core::Config{}.helloReplyJitter), m_seedPeriod(core::Config{}.seedPeriod),
      m_seedTtl(core::Config{}.seedTtl),
      m_heldCapacity(static_cast<uint32_t>(core::Config{}.heldCapacity)),
      m_duplicateListSize(static_cast<uint32_t>(core::Config{}.duplicateListSize)),
      m_depositRecordSize(static_cast<uint32_t>(core::Config{}.depositRecordSize)),
      m_tableCapacity(static_cast<uint32_t>(core::Config{}.tableCapacity)),
      m_deterministicMath(core::Config{}.deterministicMath) {}

RoutingProtocol::~RoutingProtocol() = default;

std::string RoutingProtocol::ConfigError(const core::Config& config, uint32_t queuePackets,
                                         double queueAgeSeconds) {
    std::ostringstream why;
    if (!(config.pheromoneFloor + config.threshold > 0.0)) {
        // Eq. 4.3 divides each weight by the best one, (P + K) of the most
        // reinforced cell: with a floor and K of 0 that can be 0.
        why << "PheromoneFloor + Threshold must be > 0 (eq. 4.3 divides by the best weight), got "
            << config.pheromoneFloor << " + " << config.threshold;
    } else if (config.pheromoneCeiling < config.pheromoneFloor) {
        why << "PheromoneCeiling " << config.pheromoneCeiling << " is below PheromoneFloor "
            << config.pheromoneFloor;
    } else if (config.initialPheromone < config.pheromoneFloor ||
               config.initialPheromone > config.pheromoneCeiling) {
        why << "InitialPheromone " << config.initialPheromone << " is outside [PheromoneFloor "
            << config.pheromoneFloor << ", PheromoneCeiling " << config.pheromoneCeiling << "]";
    } else if (config.heldCapacity > queuePackets) {
        // The base's queue holds the packets the core holds: a smaller one
        // drops what the core has accepted.
        why << "HeldCapacity " << config.heldCapacity << " exceeds the deferred queue's MaxPackets "
            << queuePackets;
    } else if (!(config.rreqTimeout < queueAgeSeconds)) {
        // A held packet must outlive the core's wait, or the base drops it first.
        why << "RreqTimeout " << config.rreqTimeout
            << " s is not below the deferred queue's MaxAge " << queueAgeSeconds << " s";
    }
    return why.str();
}

core::Config RoutingProtocol::MakeConfig() const {
    core::Config c;
    c.initialPheromone = m_initialPheromone;
    c.pheromoneCeiling = m_pheromoneCeiling;
    c.pheromoneFloor = m_pheromoneFloor;
    c.decayRate = m_decayRate;
    c.decayPeriod = m_decayPeriod;
    c.threshold = m_threshold;
    c.sensitivity = m_sensitivity;
    c.deposit = m_deposit;
    c.deadEndBounce = m_deadEndBounce;
    c.dataTtl = m_dataTtl;
    c.rreqTimeout = m_rreqTimeout;
    c.rreqsPerRequest = m_rreqsPerRequest;
    c.rreqTtl = m_rreqTtl;
    c.rrepTtl = m_rrepTtl;
    c.helloPeriod = m_helloPeriod;
    c.helloPhase = m_helloPhase;
    c.helloReplyJitter = m_helloReplyJitter;
    c.seedPeriod = m_seedPeriod;
    c.seedTtl = m_seedTtl;
    c.heldCapacity = m_heldCapacity;
    c.duplicateListSize = m_duplicateListSize;
    c.depositRecordSize = m_depositRecordSize;
    c.tableCapacity = m_tableCapacity;
    c.deterministicMath = m_deterministicMath;
    return c;
}

void RoutingProtocol::DoInitialize() {
    // The interfaces are up by now (addresses are assigned before the
    // simulation starts), so the node's address is known. The protocol
    // constants are the attributes' values (#100): core::Config's defaults,
    // each sourced in docs/fidelity.md, unless a script set them.
    const core::Config config = MakeConfig();
    UintegerValue queuePackets;
    GetDeferredQueue()->GetAttribute("MaxPackets", queuePackets);
    TimeValue queueAge;
    GetDeferredQueue()->GetAttribute("MaxAge", queueAge);
    const std::string error =
        ConfigError(config, static_cast<uint32_t>(queuePackets.Get()), queueAge.Get().GetSeconds());
    NS_ABORT_MSG_IF(!error.empty(), "ns3::termite::RoutingProtocol: " << error);
    const core::NodeAddress self = ToNodeAddress(MainAddress());
    m_router = std::make_unique<core::Router>(self, config, Rng(), Timers());
    m_output = std::make_unique<Output>(*this);
    m_router->setObserver(&Observer());
    m_router->setOutput(m_output.get());
    // Shut down before the simulation started: Start() begins (#92).
    if (!IsDown()) m_router->start();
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

void RoutingProtocol::SetIpv4(Ptr<Ipv4> ipv4) {
    m_ip = ipv4;
    SwarmRoutingBase::SetIpv4(ipv4);
}

void RoutingProtocol::DoDispose() {
    // The base cancels the core's pending timers first; then the router goes.
    SwarmRoutingBase::DoDispose();
    m_router.reset();
    m_output.reset();
    m_ip = nullptr;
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
    const uint32_t life = m_life;
    const auto lose = [](const DeferredPacket& e, Ptr<const Packet> payload) {
        Ipv4Header out = e.header;
        out.SetPayloadSize(payload->GetSize());
        if (!e.ecb.IsNull()) e.ecb(payload, out, Socket::ERROR_NOROUTETOHOST);
    };
    for (DeferredPacket& e : GetDeferredQueue()->Release(ToIpv4Address(destination))) {
        const uint8_t protocol = TransportOf(e.header);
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
        // A trace or an error callback of an earlier packet took the node
        // down: the rest are lost with it, as the base loses what it holds.
        if (life != m_life) {
            lose(e, payload);
            continue;
        }
        if (!decision || decision->action != RouteAction::Unicast) {
            // Dropped by the core (TTL, a dead end), or a packet it no
            // longer holds: dropped through its error callback.
            if (held) {
                m_dataTrace(ToIpv4Address(held->source), held->messageId,
                            static_cast<uint8_t>(RouteAction::Drop), Ipv4Address());
            }
            lose(e, payload);
            continue;
        }
        const Decision& d = *decision;
        const Ipv4Address next = ToIpv4Address(d.nextHop);
        m_dataTrace(ToIpv4Address(held->source), held->messageId,
                    static_cast<uint8_t>(RouteAction::Unicast), next);
        if (life != m_life) {
            lose(e, payload);
            continue;
        }
        Ptr<Packet> q = AddPacketHeader(payload, protocol, *d.message);
        Ipv4Header out = e.header;
        out.SetPayloadSize(q->GetSize());
        // Counted as forwarded only when Forward will send it.
        if (FitsMtu(q, out, next)) GetDeferredQueue()->NoteForwarded(e);
        Forward(q, out, next, e.ucb, e.ecb);
    }
}

void RoutingProtocol::DoNodeShutdown() {
    // Fidelity "ch. 4: a node leaves or restarts": no leaving control.
    ++m_life;
    if (m_router) m_router->reset();
}

void RoutingProtocol::DoNodeCrash() {
    ++m_life;
    if (m_router) m_router->reset();
}

void RoutingProtocol::DoNodeStart() {
    if (m_router) m_router->start();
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
    const uint8_t protocol = TransportOf(header);
    const auto sent = ReadPacketHeader(p, protocol);
    if (!sent) return;
    const uint32_t life = m_life;
    const Decision d = m_router->onUndelivered(*sent, ToNodeAddress(prev));
    if (life != m_life) return;  // a trace took the node down: lost with it
    const Ipv4Address next =
        d.action == RouteAction::Unicast ? ToIpv4Address(d.nextHop) : Ipv4Address();
    m_dataTrace(ToIpv4Address(sent->source), sent->messageId, static_cast<uint8_t>(d.action), next);
    // A resend the spent TTL stops ends the packet on its TTL, not at the MAC.
    if (d.action == RouteAction::Drop && m_router->droppedOnTtl())
        m_ttlDropTrace(header, StripPacketHeader(p, protocol));
    if (d.action != RouteAction::Unicast || !d.message) return;  // lost, as before #202
    if (life != m_life) return;
    Ptr<Packet> q = AddPacketHeader(StripPacketHeader(p, protocol), protocol, *d.message);
    Ipv4Header out = header;
    out.SetPayloadSize(q->GetSize());
    // One above the MTU of the new link is lost with a log line only, as any
    // resend that finds no neighbour: its MAC drop is already reported (#98).
    // Forward with the callback captured on the data path, not
    // ResendData: the base's callback is set only once this node has
    // received control through the base's RouteInput (CodeRabbit on #253).
    if (!m_dataUcb.IsNull()) Forward(q, out, next, m_dataUcb, ErrorCallback());
}

bool RoutingProtocol::RouteInput(Ptr<const Packet> p, const Ipv4Header& header,
                                 Ptr<const NetDevice> idev, const UnicastForwardCallback& ucb,
                                 const MulticastForwardCallback& mcb,
                                 const LocalDeliverCallback& lcb, const ErrorCallback& ecb) {
    const Ipv4Address dst = header.GetDestination();
    bool control = false;
    if (TransportOf(header) == kUdpProtocol) {
        UdpHeader udp;
        // A control packet leaves a control socket bound to kTermitePort, so
        // both its ports are kTermitePort. A data packet keeps its own UDP
        // header first (the Termite header rides right after it, #95), so its
        // ports are the application's.
        control = p->PeekHeader(udp) && udp.GetSourcePort() == kTermitePort &&
                  udp.GetDestinationPort() == kTermitePort;
    }
    // Control packets, broadcast and multicast are the base's; so is a node
    // that is down, for which it refuses every packet (#92).
    if (IsDown() || !m_router || !m_ip || !idev || control || dst.IsBroadcast() ||
        dst.IsMulticast()) {
        return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
    }
    const int32_t iif = m_ip->GetInterfaceForDevice(idev);
    // The forwarding callback for resends (#202): the base keeps its own only
    // from its RouteInput, which Termite's data never passes through.
    if (!ucb.IsNull()) m_dataUcb = ucb;
    if (DynamicCast<const LoopbackNetDevice>(idev)) {
        if (m_ip->IsDestinationAddress(dst, iif)) {
            return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
        }
        // This node's own data, sent here by RouteOutput. It leaves through
        // ucb -> IpForward, which decrements the TTL for a hop no radio
        // carried: add it back (as SwarmRoutingBase does for its loopback).
        Ipv4Header own = header;
        own.SetTtl(header.GetTtl() + 1);
        const uint32_t life = m_life;
        const auto pieces = Fragments(p, own);
        // Fidelity "ch. 4: a datagram above the MTU" (#353): fragments that
        // would not all find room in the hold are dropped as one datagram.
        if (pieces.size() > 1 && !m_router->knows(ToNodeAddress(dst)) &&
            m_router->held() + pieces.size() > m_heldCapacity) {
            NS_LOG_DEBUG("no room to hold the " << pieces.size() << " fragments for " << dst);
            if (!ecb.IsNull()) ecb(p, own, Socket::ERROR_NOROUTETOHOST);
            return true;
        }
        for (const auto& [piece, h] : pieces) {
            // A fragment that took the node down takes the rest with it.
            const auto d =
                life == m_life ? m_router->originate(ToNodeAddress(dst)) : Decision::drop();
            const core::PacketHeader in{core::PacketType::Data, ToNodeAddress(MainAddress())};
            Carry(life, d, d.message ? *d.message : in, piece, h, iif, ucb, lcb, ecb);
        }
        return true;
    }
    // From a neighbour: the Termite header rides after the UDP header (in
    // front of any other transport header).
    const uint8_t protocol = TransportOf(header);
    const auto h = ReadPacketHeader(p, protocol);
    // A later fragment without a data header is payload (ReadFrameHeader).
    if (!h || h->destination != ToNodeAddress(dst) ||
        (header.GetFragmentOffset() != 0 && h->type != core::PacketType::Data)) {
        NS_LOG_DEBUG("no valid Termite header on a data packet for " << dst);
        return false;
    }
    const uint32_t life = m_life;
    const Decision d = m_router->onReceive(*h);
    Carry(life, d, *h, StripPacketHeader(p, protocol), header, iif, ucb, lcb, ecb);
    return true;
}

uint32_t RoutingProtocol::SmallestMtu() const {
    uint32_t mtu = std::numeric_limits<uint32_t>::max();
    for (uint32_t i = 0; i < m_ip->GetNInterfaces(); ++i)
        if (m_ip->IsUp(i)) mtu = std::min<uint32_t>(mtu, m_ip->GetMtu(i));
    return mtu;
}

bool RoutingProtocol::FitsMtu(Ptr<const Packet> p, const Ipv4Header& header,
                              Ipv4Address next) const {
    const int32_t out = ResolveNextHop(next).ifIdx;  // the interface ForwardData sends on
    return out < 0 ||
           p->GetSize() + header.GetSerializedSize() <= m_ip->GetMtu(static_cast<uint32_t>(out));
}

std::vector<std::pair<Ptr<const Packet>, Ipv4Header>>
RoutingProtocol::Fragments(Ptr<const Packet> payload, const Ipv4Header& header) const {
    // Fidelity "ch. 4: a datagram above the MTU" (#98). Which interface each
    // fragment leaves on is decided per fragment, so it must fit them all.
    const uint32_t overhead =
        header.GetSerializedSize() + static_cast<uint32_t>(core::kPacketWireSize);
    const uint32_t mtu = SmallestMtu();
    // Every fragment but the last carries a multiple of 8 bytes (RFC 791).
    const uint32_t room = mtu > overhead ? (mtu - overhead) & ~uint32_t{7} : 0;
    if (payload->GetSize() + overhead <= mtu || room == 0) return {{payload, header}};
    std::vector<std::pair<Ptr<const Packet>, Ipv4Header>> out;
    for (uint32_t at = 0; at < payload->GetSize(); at += room) {
        const uint32_t size = std::min(room, payload->GetSize() - at);
        Ipv4Header h = header;
        h.SetFragmentOffset(static_cast<uint16_t>(header.GetFragmentOffset() + at));
        if (at + size < payload->GetSize()) h.SetMoreFragments();  // the last keeps the flag it had
        h.SetPayloadSize(static_cast<uint16_t>(size));
        out.emplace_back(payload->CreateFragment(at, size), h);
    }
    return out;
}

void RoutingProtocol::Forward(Ptr<const Packet> p, const Ipv4Header& header, Ipv4Address next,
                              const UnicastForwardCallback& ucb, const ErrorCallback& ecb) {
    // IPv4 would cut a packet above this link's MTU into fragments of which
    // only the first has Termite's header. The source has made it fit its own
    // links, so only a relay with a smaller MTU gets here (#98).
    if (!FitsMtu(p, header, next)) {
        NS_LOG_WARN("packet of " << p->GetSize() << " bytes from " << header.GetSource() << " to "
                                 << header.GetDestination() << " is above the MTU towards " << next
                                 << ": dropped");
        if (!ecb.IsNull()) ecb(p, header, Socket::ERROR_MSGSIZE);
        return;
    }
    ForwardData(p, header, next, ucb);
}

void RoutingProtocol::Carry(uint32_t life, const swarm::core::RouteDecision<core::PacketHeader>& d,
                            const core::PacketHeader& in, Ptr<const Packet> payload,
                            const Ipv4Header& header, int32_t iif,
                            const UnicastForwardCallback& ucb, const LocalDeliverCallback& lcb,
                            const ErrorCallback& ecb) {
    const Ipv4Address next =
        d.action == RouteAction::Unicast ? ToIpv4Address(d.nextHop) : Ipv4Address();
    if (life == m_life)
        m_dataTrace(ToIpv4Address(in.source), in.messageId, static_cast<uint8_t>(d.action), next);
    Ipv4Header out = header;
    // A trace took the node down since it was handed the packet: lost with it.
    if (life != m_life) {
        out.SetPayloadSize(payload->GetSize());
        if (d.action != RouteAction::None && !ecb.IsNull())
            ecb(payload, out, Socket::ERROR_NOROUTETOHOST);
        return;
    }
    switch (d.action) {
    case RouteAction::Unicast: {
        // The core's header for this hop, right after the UDP header (in
        // front of any other transport header).
        Ptr<Packet> q = AddPacketHeader(payload, TransportOf(header), *d.message);
        out.SetPayloadSize(q->GetSize());
        Forward(q, out, next, ucb, ecb);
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
        Ptr<Packet> q = AddPacketHeader(payload, TransportOf(header), *d.message);
        out.SetPayloadSize(q->GetSize());
        Defer(q, out, ucb, ecb);
        return;
    }
    default:
        // Drop (a full held buffer, the TTL, a dead end, a duplicate).
        out.SetPayloadSize(payload->GetSize());
        if (m_router && m_router->droppedOnTtl()) m_ttlDropTrace(out, payload);
        if (!ecb.IsNull()) ecb(payload, out, Socket::ERROR_NOROUTETOHOST);
        return;
    }
}

void RoutingProtocol::Overhear(Ptr<NetDevice> /*device*/, Ptr<const Packet> frame,
                               uint16_t /*protocol*/, const Address& /*from*/,
                               const Address& /*to*/, NetDevice::PacketType type) {
    // Only frames addressed to another node: the rest arrive through RouteInput.
    if (type != NetDevice::PACKET_OTHERHOST || !m_router || IsDown()) return;
    const auto h = ReadFrameHeader(frame);
    if (!h || h->nextHop == m_router->self()) return;
    m_router->onReceive(*h);  // deposits once; an overheard frame is never forwarded
}

}  // namespace termite
}  // namespace ns3
