// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// Termite's per-packet header in ns-3: core/termite-packet.h's header as an
// ns3::Header. The bytes are core/'s wire format (version byte, little
// endian, kPacketWireSize bytes; org rule 3), written and read by core/'s
// codec on swarm-core's bounds-checked helpers, so ns-3 and the standalone
// core share one encoder and one decoder. Written fresh for this module.
//
// Termite's routing state rides inside data packets ([R05] §4.2.6): every
// data packet carries this header on every hop (docs/fidelity.md, "ch. 4:
// packet fields"). In a UDP datagram it rides right after the UDP header, so
// whatever reads the ports on the way (routing-bench counts routing control
// as UDP not addressed to the data port, #95) still sees a data packet; in
// any other IPv4 payload it rides in front of the transport header. The IPv4
// protocol field keeps naming the transport; the adapter adds the header
// where a packet enters the radio and removes it before local delivery.
//
// A received packet is untrusted input: the adapter reads it with
// ReadPacketHeader, which refuses a wrong version, an unknown type or a short
// payload. TermiteHeader::Deserialize cannot fail in ns-3's API, so it
// records whether the bytes decoded instead.
#ifndef TERMITE_HEADER_H
#define TERMITE_HEADER_H

#include "termite-packet.h"

#include "ns3/header.h"
#include "ns3/ipv4-header.h"
#include "ns3/packet.h"
#include "ns3/ptr.h"

#include <cstdint>
#include <optional>
#include <span>

namespace ns3 {
namespace termite {

/// Termite's simulator-free core (core/), from inside ns3::termite.
namespace core = ::termite::core;

class TermiteHeader : public Header {
public:
    TermiteHeader() = default;
    explicit TermiteHeader(const core::PacketHeader& h) : m_header(h), m_valid(true) {}

    static TypeId GetTypeId();
    TypeId GetInstanceTypeId() const override;
    uint32_t GetSerializedSize() const override;
    void Serialize(Buffer::Iterator start) const override;
    /// Reads kPacketWireSize bytes, or what is left if fewer; IsValid() says
    /// whether they decoded.
    uint32_t Deserialize(Buffer::Iterator start) override;
    void Print(std::ostream& os) const override;

    const core::PacketHeader& Get() const { return m_header; }
    bool IsValid() const { return m_valid; }

private:
    core::PacketHeader m_header;
    bool m_valid = false;
};

/// IANA protocol number of UDP: the transport the header rides behind.
inline constexpr uint8_t kUdpProtocol = 17;

/// The `protocol` the functions below take for a packet with IPv4 header `ip`:
/// its protocol, or 0 for a fragment that is not the first, which starts in
/// the middle of the transport payload: Termite's header rides at its front
/// (#98).
inline uint8_t TransportOf(const Ipv4Header& ip) {
    return ip.GetFragmentOffset() == 0 ? ip.GetProtocol() : 0;
}

/// The header of an IPv4 payload of `protocol` (after the UDP header for UDP;
/// at the front otherwise), or nullopt when the kPacketWireSize bytes there
/// are not one valid header (core::decodePacket's rules; a shorter payload is
/// refused). The bytes after it are not read.
std::optional<core::PacketHeader> ReadPacketHeader(Ptr<const Packet> p, uint8_t protocol);

/// The same over the payload's first bytes (what follows the header may be
/// missing).
std::optional<core::PacketHeader> ReadPacketHeader(std::span<const uint8_t> payload,
                                                   uint8_t protocol);

/// The header of a whole IPv4 frame, its IPv4 header first: what the
/// promiscuous handler reads on every frame it hears, so without a packet
/// copy or an allocation (#42). nullopt too for bytes that are not an IPv4
/// header, and for a later fragment whose bytes are not a data header for the
/// frame's own destination.
std::optional<core::PacketHeader> ReadFrameHeader(Ptr<const Packet> frame);

/// A copy of `payload` (an IPv4 payload of `protocol`: transport header and
/// data) carrying `h` where ReadPacketHeader looks for it; its tags come along.
/// The UDP length grows by the header, so a first fragment still names its
/// whole datagram's (#98).
Ptr<Packet> AddPacketHeader(Ptr<const Packet> payload, uint8_t protocol,
                            const core::PacketHeader& h);

/// A copy of `p` without the kPacketWireSize bytes of the header
/// ReadPacketHeader accepted, the UDP length back to what it was.
Ptr<Packet> StripPacketHeader(Ptr<const Packet> p, uint8_t protocol);

}  // namespace termite
}  // namespace ns3

#endif  // TERMITE_HEADER_H
