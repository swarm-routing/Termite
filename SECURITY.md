# Security Policy

`swarm-routing/Termite` is research code for network simulation. This document records its
security posture honestly; it promises nothing the code does not do. The
org-wide policy is [swarm-routing/.github SECURITY.md](https://github.com/swarm-routing/.github/blob/main/SECURITY.md).

## Trust boundary

<!-- Which input is untrusted, the only code that parses it, and what that
code guarantees. A protocol: its wire-format decoder (org invariant 3). A
tool: the parsers of files it reads. If nothing parses untrusted input, say
so in one line. -->
The bytes a node receives from the network are untrusted. The packet decoder,
`decodePacket` (`core/termite-packet.cc`), is the only code here that parses
Termite's header, on every data and control packet a node receives and on
every frame it overhears. The ns-3 adapter only locates the header's bytes
(`ns3/model/termite-header.cc`) and hands them to it; in an IPv4 fragment
that is not the first, it accepts only a data header for the packet's own
destination.

What it guarantees: it reads through swarm-core's bounds-checked little-endian
reader and fails closed. A wrong version byte, an unknown packet type, a short
buffer or trailing bytes give no header, and the packet is not acted on. What
an accepted header adds is bounded: the pheromone table, the duplicate,
deposit and failure records and the held packets each have a configured cap
(`core/termite-config.h`). Covered by the roundtrip, fail-closed and seeded
fuzz tests in `core/test/test-packet-codec.cc`, the control-packet fuzz in
`core/test/test-hello-seed.cc`, and the header and control fuzz cases of
`ns3/test/termite-test-suite.cc`.

## Known, by-design limitations (out of scope)

- **Headers are not authenticated.** Any node in radio range can forge a
  source, a previous hop, a destination or a message ID, and nothing here
  detects it.
- **A forged or replayed packet can change routing state.** Termite learns
  from packets of every type, data included, received or overheard. One that
  names the node itself as its previous hop, no previous hop or source, or no
  destination where its type needs one deposits nothing. Any other that is no
  duplicate deposits pheromone toward its claimed source, through its claimed
  previous hop. The duplicate list drops a copy of a packet this node has
  forwarded; the deposit record stops a second deposit, not a second delivery,
  so a repeated data packet addressed to this node is delivered again. Both
  work only while they hold the message ID, and neither is a replay defence.

Both follow from the published protocol. Secure variants are planned work
(swarm-routing/.github#272), not a property of any release.

<!-- org-sync:begin reporting -->
## Reporting a vulnerability

Report privately through GitHub's private vulnerability reporting: the
repository's **Security** tab, then **Report a vulnerability**. If that is
not available, open an issue that only asks for a private contact, and put
no vulnerability details in it. This is a research project maintained on a
best-effort basis: expect an acknowledgement within a few days, not an SLA.
<!-- org-sync:end reporting -->

## Verifying what it ships

Nothing is released yet, so there is nothing to verify.
