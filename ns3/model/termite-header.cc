// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
#include "termite-header.h"

#include "ns3/swarm-ns3-ports.h"
#include "ns3/swarm-wire-buffer.h"
#include "ns3/udp-header.h"

#include <array>
#include <cstdint>
#include <span>

namespace ns3 {
namespace termite {

namespace {

/// Bytes of a UDP header (RFC 768), for sizing a stack buffer.
constexpr uint32_t kUdpHeaderSize = 8;

}  // namespace

NS_OBJECT_ENSURE_REGISTERED(TermiteHeader);

TypeId TermiteHeader::GetTypeId() {
    static TypeId tid = TypeId("ns3::termite::TermiteHeader")
                            .SetParent<Header>()
                            .SetGroupName("Termite")
                            .AddConstructor<TermiteHeader>();
    return tid;
}

TypeId TermiteHeader::GetInstanceTypeId() const {
    return GetTypeId();
}

uint32_t TermiteHeader::GetSerializedSize() const {
    return static_cast<uint32_t>(core::kPacketWireSize);
}

void TermiteHeader::Serialize(Buffer::Iterator start) const {
    BufferWireWriter w(start);
    core::writePacket(m_header, w);
}

uint32_t TermiteHeader::Deserialize(Buffer::Iterator start) {
    std::array<uint8_t, core::kPacketWireSize> scratch{};
    const auto bytes = ReadWireBytes(start, scratch, GetSerializedSize());
    const auto h = core::decodePacket(bytes);
    m_valid = h.has_value();
    m_header = h.value_or(core::PacketHeader{});
    return static_cast<uint32_t>(bytes.size());
}

void TermiteHeader::Print(std::ostream& os) const {
    if (!m_valid) {
        os << "invalid termite header";
        return;
    }
    os << "type=" << static_cast<uint32_t>(m_header.type) << " src=" << m_header.source
       << " dst=" << m_header.destination << " prev=" << m_header.previousHop
       << " next=" << m_header.nextHop << " id=" << m_header.messageId
       << " ttl=" << static_cast<uint32_t>(m_header.ttl);
}

namespace {

/// True when the header sits after a UDP header in `p`: a UDP payload long
/// enough to hold one.
bool AfterUdp(Ptr<const Packet> p, uint8_t protocol) {
    return protocol == kUdpProtocol && p->GetSize() >= kUdpHeaderSize;
}

/// Removes the UDP header of `p` for AddHeader to put back with its length
/// field changed by `change` bytes. ns-3 would write the packet's size there,
/// which for a first fragment is not the datagram's.
UdpHeader TakeUdp(Ptr<Packet> p, int change) {
    std::array<uint8_t, kUdpHeaderSize> bytes{};
    p->CopyData(bytes.data(), kUdpHeaderSize);
    const int length = (bytes[4] << 8) | bytes[5];
    UdpHeader udp;
    p->RemoveHeader(udp);
    udp.ForcePayloadSize(static_cast<uint16_t>(length + change));
    return udp;
}

}  // namespace

std::optional<core::PacketHeader> ReadPacketHeader(Ptr<const Packet> p, uint8_t protocol) {
    if (!p) return std::nullopt;
    std::array<uint8_t, kUdpHeaderSize + core::kPacketWireSize> buffer{};
    const uint32_t n = p->CopyData(buffer.data(), static_cast<uint32_t>(buffer.size()));
    return ReadPacketHeader(std::span<const uint8_t>(buffer.data(), n), protocol);
}

std::optional<core::PacketHeader> ReadPacketHeader(std::span<const uint8_t> payload,
                                                   uint8_t protocol) {
    const std::size_t at = protocol == kUdpProtocol ? kUdpHeaderSize : 0;
    if (payload.size() < at + core::kPacketWireSize) return std::nullopt;
    return core::decodePacket(payload.subspan(at, core::kPacketWireSize));
}

std::optional<core::PacketHeader> ReadFrameHeader(Ptr<const Packet> frame) {
    // Enough for the longest IPv4 header, a UDP header and Termite's.
    constexpr uint32_t kMinIpv4 = 20;
    constexpr uint32_t kMaxIpv4 = 60;
    if (!frame) return std::nullopt;
    std::array<uint8_t, kMaxIpv4 + kUdpHeaderSize + core::kPacketWireSize> buffer{};
    const uint32_t n = frame->CopyData(buffer.data(), static_cast<uint32_t>(buffer.size()));
    if (n < kMinIpv4 || (buffer[0] >> 4) != 4) return std::nullopt;
    const uint32_t ipv4 = 4U * (buffer[0] & 0x0FU);  // IHL, in 32-bit words
    if (ipv4 < kMinIpv4 || n < ipv4) return std::nullopt;
    // As TransportOf: the fragment offset is the low 13 bits of bytes 6 and 7.
    const bool first = (buffer[6] & 0x1FU) == 0 && buffer[7] == 0;
    const auto h = ReadPacketHeader(std::span<const uint8_t>(buffer.data() + ipv4, n - ipv4),
                                    first ? buffer[9] : uint8_t{0});
    // A later fragment has no ports to tell what it carries: Termite's is data
    // for the packet's own destination, anything else is payload.
    if (h && !first &&
        (h->type != core::PacketType::Data ||
         h->destination != ToNodeAddress(Ipv4Address::Deserialize(buffer.data() + 16))))
        return std::nullopt;
    return h;
}

Ptr<Packet> AddPacketHeader(Ptr<const Packet> payload, uint8_t protocol,
                            const core::PacketHeader& h) {
    Ptr<Packet> q = payload->Copy();
    UdpHeader udp;
    const bool afterUdp = AfterUdp(q, protocol);
    if (afterUdp) udp = TakeUdp(q, int{core::kPacketWireSize});
    q->AddHeader(TermiteHeader(h));
    if (afterUdp) q->AddHeader(udp);
    return q;
}

Ptr<Packet> StripPacketHeader(Ptr<const Packet> p, uint8_t protocol) {
    Ptr<Packet> q = p->Copy();
    UdpHeader udp;
    const bool afterUdp = AfterUdp(q, protocol);
    if (afterUdp) udp = TakeUdp(q, -int{core::kPacketWireSize});
    q->RemoveAtStart(static_cast<uint32_t>(core::kPacketWireSize));
    if (afterUdp) q->AddHeader(udp);
    return q;
}

}  // namespace termite
}  // namespace ns3
