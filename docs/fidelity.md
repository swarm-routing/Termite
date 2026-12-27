# Termite: fidelity sheet

What the paper specifies, what this implementation does, and where they differ.
Every row cites its source (`[KEY] §x`, `Table N`, `Fig. N`, `eq. N`), or says
`repo choice: <why>`, or `unknown`. Checked by
`swarm-routing/.github` `tools/fidelity/fidelity.py check`.

**State (#4):** every section is written. `core/`'s first slice (#6) implements
the data path: the table, eq. 4.1 on every packet, promiscuous reception, decay
and its removals, link loss, eq. 4.3, the dead end, the duplicate list, the TTL
and the header. The ns-3 module `termite` (`ns3/`) carries that slice out on
swarm-core's `SwarmRoutingBase` with no constant of its own: the header rides
on every data packet right after the UDP header (in front of any other
transport header), frames
addressed to other nodes are read promiscuously, and route discovery (#200:
RREQ walks, the answer rule, the RREP, held data released or dropped at the
rreq timeout) runs in `core/` and in the adapter, whose RREQs and RREPs go one
hop at a time on swarm-core's control sockets (rows "packet fields",
"unknown destination", "route request", "route reply"), as do hello and seed
(#201: hellos while a table is empty, one reply per hello, a seed walk per
seed period; rows "hello", "seed"). For the other rows the
Implementation column of `## Mechanisms` is still the plan; it says, for each mechanism, whether AntHocNet's `termite`
arm implements it.
The four readings the dissertation does not settle (the deposit, who answers
a RREQ, data at a dead end, the duplicate list) were decided by the maintainer
on 2026-11-10 ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)); their rows say so. The dead end was decided again
on 2026-11-24, after the 2003 paper [RW03] was read: dropped, as that paper
says, with the bounce as a default-off option. The papers not read are
reviewed in #22. `## Open for #5` lists the facts the
anchor-miss pre-registration (#5) needs; the analysis itself is #5's. Its
outcome, run S as the anchor, is under `### Anchor of record: run S`.

## Which Termite

Roth's dissertation [R05] describes three versions, with different constants:

| Version | Where | What sets it apart |
|---|---|---|
| ch. 4 Termite | §4.2 (pp. 70–77), Table 4.1 (p. 84) | periodic decay every 1 s, pheromone floor/ceiling/initial value, five packet types (data, hello, seed, RREQ, RREP); RREQs are random walks; forwarding never returns to the arrival link (eq. 4.3) |
| ch. 5 Termite | §5.2 (pp. 93–99), §5.4.1 (pp. 104–105) | no control traffic at all (p. 98); true continuous decay; a cumulative path metric piggybacked on every packet; source pheromone repel R (eq. 5.2); no duplicate detection (p. 99); eleven pheromone update rules compared (§5.3) |
| ch. 7 ReTermite | §7.2 (pp. 144–153), §7.3.1 (pp. 153–154) | ch. 5's forwarding and accounting (γPF, γ̄PF or pBF) plus RREQ flooding and RREP (§7.2.4); the only version compared with AODV |

AntHocNet's `termite` arm followed ch. 4 with Table 4.1, but took F (and,
in effect, its γ) from outside ch. 4. Its v2.5.0 anchor was §4.4's speed
trend for the ch. 4 protocol (goodput and path length against speed), and it
missed: the trend pointed the right way but the CIs spanned zero.

**This repository implements ch. 4** (decided in #4, 2026-11-09): the version
Table 4.1 gives constants for, the one the arm implemented, and the one §4.4's
trend measures. Every row below is still prefixed with its chapter; the ch. 5
and ch. 7 rows are reference only (their Status says `not implemented`). Before
`core/`, #5 must explain the anchor miss with evidence (AGENTS.md rule 12: the
arm, the scenario, or power). Rows prefixed `scenario` are the simulation
setups, kept for the anchor; they are not protocol constants.

Read for this sheet: ch. 4 whole (§4.1–§4.5, pp. 70–91), §5.1–§5.5
(pp. 92–117; the results of §5.4.3–§5.4.4 skimmed for the method ranking),
§6.3.2 (p. 129), ch. 7 §7.1–§7.3.4 and §7.4.1 (pp. 144–166), the
bibliography entries [45], [54]–[56], [80], [81], and slide 15 of Roth's
dissertation-defence slides. Of the GLOBECOM 2003 paper [RW03], §2 (the
algorithm; the paper numbers it II) and Table I were read on 2026-11-24
against the dissertation's §4.2 (#22). It follows §4.2 closely, with two
sentences that §4.2 lacks: "The nominal value of F is two" (§2, after eq. 3,
p. 3) and the drop of a packet whose only neighbour is the one it came from
(§2, before eq. 3). The F and dead-end rows rest on those sentences, and the γc
row on eq. 1's "nominal value of γ is one" (p. 2). It also differs from §4.2
in two places (review of 2026-11-28, #251): its §II-A.2 (p. 2) has a node
process only packets addressed to it and calls promiscuous mode "optional",
where [R05] §4.2.2 (p. 72) has every receiver update its table; and its
eq. 3 sums over all N neighbours, where eq. 4.3 excludes the arrival link.
This repository follows [R05] on both (Mechanisms rows). The SIDM 2005 chapter [RW06] was
not read (#22). The dissertation cites its own first Termite report as
Med-Hoc-Net 2003 ([R05] p. 194, ref. [56]). [RW03] cites it too, as ref. [7],
under another title ("Termite: Emergent Ad-Hoc Networking"), so that report
is a separate paper; whether its text overlaps [RW03]'s is not known.

## Sources

<!-- fidelity:sources:begin -->
| Key | Citation | Link |
|---|---|---|
| R05 | Roth, *Termite: A Swarm Intelligent Routing Algorithm For Mobile Wireless Ad-Hoc Networks*, PhD thesis, Cornell University, 2005 | <https://hdl.handle.net/1813/240> |
| RW03 | Roth & Wicker, *Termite: ad-hoc networking with stigmergy*, GLOBECOM '03. IEEE Global Telecommunications Conference (IEEE Cat. No.03CH37489), 2003, pp. 2937–2941 | <https://doi.org/10.1109/glocom.2003.1258772> |
| RW06 | Roth & Wicker, *Termite: A swarm intelligent routing algorithm for mobile wireless Ad-Hoc networks*, Stigmergic Optimization, 2006, pp. 155–184 | <https://doi.org/10.1007/978-3-540-34690-6_7> |
| S97 | Schoonderwoerd et al., *Ant-Based Load Balancing in Telecommunications Networks*, Adaptive Behavior 5(2), 1997, pp. 169–207 | <https://doi.org/10.1177/105971239700500203> |
| SwarmCore | Joppi, *ns3-swarm-core*, Zenodo, 2026 | <https://doi.org/10.5281/zenodo.24138628> |
<!-- fidelity:sources:end -->

The entries live in [`references.bib`](references.bib); the table is
generated from it (`fidelity.py bib sources`). [R05] is the dissertation
(January 2005, 209 pp.), the source of every row except the three [RW03]
settles (γc, F, the dead end). Roth's dissertation-defence
slides (Cornell University, 44 slides) are a secondary source, superseded by
[R05]; slide 15 is cited below by name. They have no public record, so they
have no entry. [RW03] is read in part (#22): the γc, F and dead-end rows rest on it.
[RW06] was not read: no row rests on it. [S97]
(ABC) is background only, for ch. 5's ABC+X; [R05] dates it 1996 (p. 193,
ref. [45]), the publisher's record 1997. Not read.

## Mechanisms

The Implementation column is this repository's plan, then `Arm:` whether
AntHocNet's `termite` arm (`ns3/baselines/adaptive/model/termite-routing-protocol.{h,cc}`
and the shared `adaptive-routing-base`, `adaptive-tables.h`) does it.

| Mechanism | Source | Implementation | Status |
|---|---|---|---|
| ch. 4: pheromone table, one row per neighbour, one column per known destination, entries P(i, d) | [R05] §4.2.1, Fig. 4.1 | `core/` table keyed (destination, neighbour); `swarm-core` `PheromoneTable` if it fits. Arm: yes (`BoundedPheromoneTable`) | as written |
| ch. 4: pheromone on every packet: a packet from source s arriving from previous hop r adds γc to P(r, s), at every node that receives it | [R05] §4.2.2, eq. 4.1 | Deposit on reception, for all five packet types. Arm: yes, data and every control type | as written (γc's value: the Parameters row) |
| ch. 4: what a packet deposits: a constant γc (eq. 4.1) or an amount set by the utility of the path it has travelled (p. 71) | [R05] §4.2, p. 71, eq. 4.1 | The constant γc of eq. 4.1. The path-utility deposit is ch. 5's (γPF, eq. 5.4), not implemented; it may come later as a default-off mechanism with its own A/B. Arm: the constant, γc = 1 | as written, eq. 4.1 (maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)): p. 71 says "Packet pheromone is proportional to the utility of the path", but eq. 4.1 adds a constant, ch. 4 has no utility field in the packet (§4.2.6), and ch. 5 (p. 94) calls ch. 4's description "vague"; the constant is the only deposit ch. 4 specifies |
| ch. 4: promiscuous reception: nodes not addressed also update their table from the packet | [R05] §4.2.2, p. 72, §4.3.9 | Overheard frames deposit, then are dropped. Arm: yes (data through its `PrevHopTag`, control through the IP source or the walk's origin) | as written; [RW03] §II-A.2 (p. 2) processes only addressed packets and makes promiscuous mode "optional" (#251) |
| ch. 4: periodic decay: every cell multiplied by e^(−τ) once per decay period | [R05] §4.2.3, eq. 4.2 | A decay tick through the injected timer port. Arm: no, continuous decay e^(−τ·Δt) evaluated on read | as written (arm: deviation, see Differences) |
| ch. 4: a destination column is removed when all of it has decayed to the minimum value; a neighbour's column only once its row has decayed too; a decayed row removes the neighbour | [R05] §4.2.3, p. 73 | Checked at each decay tick. Arm: yes, every 1 s | as written; reading: the "minimum value" is the floor (Parameters row) |
| ch. 4: a neighbour lost by communications failure has its row removed at once | [R05] §4.2.3, p. 73 | Through an `ILinkState`-style port fed by the adapter. Arm: yes, a MAC retry-limit drop or an unanswered ARP | as written (the detector: Parameters row, unknown) |
| ch. 4: a node leaves or restarts | repo choice ([#92](https://github.com/swarm-routing/Termite/issues/92)): none of the five packet types of [R05] §4.2.6 (p. 75) announces a departure, and this sheet's reading of ch. 4 records no rule for a node that restarts | A node that shuts down or crashes sends nothing and forgets everything it learned (`Router::reset`: the table, the neighbours, the duplicate, deposit and failure records, the pending requests; the adapter's base drops the held packets). Its neighbours find out as for any lost neighbour: a MAC failure (§4.2.3, row above) or decay. Started again, it is an isolated node (row "hello"): `Router::start()` with fresh hello and seed phases. Arm: not checked | repo choice |
| ch. 4: bounds: new cells start at the initial pheromone (a new non-neighbour source adds a column; a new neighbour a row and a column); no cell decays below the floor or exceeds the ceiling | [R05] §4.2.4, pp. 73–74 | Clamp on deposit and on decay. Arm: yes | as written |
| ch. 4: forwarding: next hop drawn from eq. 4.3 over the neighbours except the arrival link r | [R05] §4.2.5, eq. 4.3 | Proportional draw through the injected RNG port. Arm: yes | as written; [RW03] eq. 3 sums over all N neighbours, though its §2 never sends a packet back to its arrival link (#251) |
| ch. 4: no next hop although the destination is known (the only neighbour is the arrival link, N − r empty) | [RW03] §2; [R05] §4.2.5, §4.2.6, p. 98 | [RW03]'s section II: a packet is never sent back to the neighbour it came from, and is dropped if that is its only neighbour ([#22](https://github.com/swarm-routing/Termite/issues/22#issuecomment-7089283580)). The dissertation's ch. 4 says nothing; §4.2.6 (p. 76) drops a RREQ that cannot be forwarded, and ch. 5 (p. 98) sends data back to the previous hop or drops it. **Default: dropped** ([RW03]; maintainer decision 2026-11-24, [#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7142394274), replacing the bounce of 2026-11-10; `TestDeadEndDrops`). A copy coming back from the neighbour this node forwarded it to is then an ordinary duplicate. **Option `Config::deadEndBounce`** (default off; a mechanism beyond the paper, from ch. 5): send the data packet back on the arrival link; the data TTL (32) bounds any loop. The return to the previous hop A is not a second deposit (A deposited when it first received the packet; one deposit per packet per node, duplicate-list row): its effect is a penalty, lowering A's pheromone for the packet's destination d through the dead-end neighbour B, P(B, d). If A is the packet's source it has not deposited, and the return deposits nothing either: its deposit would be for A itself, a column the table never holds (§4.2.1); A records the ID of a packet it originates as forwarded, so the return is the exempt bounce and the same penalty applies (reading). Arm: the packet is held in the shared queue (64 packets, 30 s) until a new neighbour appears; no route request is sent, since the destination is known | as written ([RW03]) by default. The option is a deviation: ch. 5's rule (p. 98) applied to ch. 4, decided on 2026-11-10 ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)) before [RW03] was read; its A/B against the default on paired seeds waits for a network that delivers (#200). With the option on, the bounced copy returns to a node that has forwarded its ID; that return is exempt from the duplicate list (maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757064677)): the node processes it normally (lowers pheromone towards the dead-end neighbour, forwards to another neighbour, or bounces it further back if none), and the TTL bounds repeated bounces. The cell is P(B, d) (reading of "lowers pheromone towards that neighbour" for the destination it was forwarded to); the amount is not in ch. 4 (eq. 4.1 only adds): `core/` sets P(B, d) to the floor, the least a known cell holds (repo choice, #6; `TestBounceIsExempt`). A neighbour that only overheard the first send forwards the bounced packet when it is chosen as next hop, since the list holds forwarded IDs only ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757156388); duplicate-list row below) |
| ch. 4: unknown destination: the data packet is buffered and a route request issued; no reply within the rreq timeout and the packet is dropped | [R05] §4.2.6, p. 75 | Buffer per destination, dropped at the rreq timeout. Any node may request: the source, or a relay whose column has gone (§4.2.6, "if a node does not know how to forward a packet"). One pending request per destination; data for a destination already pending joins its held set (Parameters rows). When the destination becomes known at a node for any reason (a RREP, data or a seed, received or overheard), its held packets are released and forwarded by eq. 4.3, and the request ends (reading of "intermediate nodes on the return path automatically discover the requested node", pre-registered on [#200](https://github.com/swarm-routing/Termite/issues/200#issuecomment-7143335202)). In ns-3 the held packet waits, the core's header on, in swarm-core's deferred queue (`SwarmRoutingBase::Defer`; its `MaxPackets` and `MaxAge`, 64 packets and 30 s by default, must hold at least the core's cap and outlast its timeout, which the adapter checks at start-up and refuses otherwise, [#100](https://github.com/swarm-routing/Termite/issues/100)); the core's release sends each with the header it gives that hop, and its timeout drops them (`DiscardDeferred`, a route drop). Arm: yes, but held packets live in the shared queue (64, 30 s): a reply flushes them; at the timeout they are dropped only if the destination is still unknown | as written (buffer cap: Parameters row) |
| ch. 4: route request: RREQs random-walk (uniform, never back to the arrival link, pheromone ignored) until a node with pheromone for the destination is found; one that cannot be forwarded is dropped; several per request | [R05] §4.2.6, p. 76 | As written, RREQs per request from Table 4.1. A RREQ's source is the requester, its destination the sought node, its TTL 32; like every packet it deposits for its source, which lays the trail its RREP follows back. Each of the walks draws its first hop uniformly among all the requester's neighbours, then uniformly among the neighbours but the arrival link. A RREQ whose ID the node has already forwarded is dropped, as data is: a walk that comes back to a node ends there (reading of §4.3.9, pp. 81–82, which drops "a packet seen again" for packets in general; pre-registered on [#200](https://github.com/swarm-routing/Termite/issues/200#issuecomment-7143335202)). Arm: yes; also one request per destination at a time (not in the dissertation); no duplicate list | as written |
| ch. 4: which node answers a RREQ: one "containing pheromone" for the destination. With a floor of 0.1, every known column holds pheromone | [R05] §4.2.6, p. 76, §4.2.4 | Only a node with a cell of the destination's column above the floor answers (or the destination itself): a column held at the floor carries no route information. Arm: any node that has the destination's column, or the destination itself; only the node the RREQ was sent to answers, not a node overhearing it | as written, pre-registered reading of ch. 4's intent (maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)): "some pheromone" is either any column (it never falls below the floor until removed) or a cell above the floor; this repository takes the second. With τ = 0.105 a cell decays from 1 to the floor in about 22 s and from 2 (one deposit on a fresh cell) in about 29 s; more deposits last longer, and a column goes only when every cell has decayed (for a neighbour, its row too) |
| ch. 4: route reply: its source is the requested destination and its destination the requester, routed by eq. 4.3, so it lays the destination's trail back to the requester | [R05] §4.2.6, p. 76 | As written: never back on the arrival link; a dead end drops it, as data. A node with no column for the requester drops it, since control is not held (repo choice, [#200](https://github.com/swarm-routing/Termite/issues/200#issuecomment-7143335202)). At the requester it is consumed: it deposits, and nothing goes to the transport. Its message ID: Parameters row "RREP message ID". Arm: yes; every node on the way flushes held packets for that destination | as written |
| ch. 4: hello: an isolated node (empty table) broadcasts hellos every hello period until a reply; every node hearing a hello replies; hellos stop until the table is empty again | [R05] §4.2.6, p. 77 | As written, in `core/` and the adapter (#201): a node whose table is empty broadcasts a hello every hello period, the first after the "first hello phase"; the run stops once the table is not empty, whatever made it so, and restarts (same phase) when decay or a link loss empties it. A hello is a link broadcast with no destination: source and previous hop the sender, TTL 1 (reading). Every node that receives a broadcast hello replies once with a unicast hello to its sender, after the "hello reply delay or jitter"; a reply (unicast) is never answered, or the exchange would not end, and an overheard reply is not either (reading). Like every packet a hello deposits, so the hearer learns its sender as a neighbour. So a node that overhears a reply before its own first hello sends none, and the replier learns it only from a later seed or other traffic: on a quiet static line some links stay known one way for up to a seed period, one more for each seed lost on the link (TRM-002, [#260](https://github.com/swarm-routing/Termite/issues/260); `TestHelloOverheardReply`). In ns-3 the hello goes through `BroadcastControl`, the reply through `UnicastControl`, both at IPv4 TTL 1 (pre-registered on [#201](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)). Arm: yes; every node starts isolated (first hello in U[0, 100 ms)), replies jittered U[0, 10 ms) | as written (phase and reply delay: Parameters rows); the consequence of TRM-002 kept as written, no deviation (maintainer decision 2026-12-02, [#260](https://github.com/swarm-routing/Termite/issues/260#issuecomment-7346869521)) |
| ch. 4: seed: a random walk that advertises its origin, so destinations stay known | [R05] §4.2.6, p. 77, Table 4.1 | As written, in `core/` and the adapter (#201): one seed per seed period, the first at the "seed start phase". A seed has no destination, its source and previous hop are the sender, TTL 4. It walks as a RREQ does: uniform over the neighbours but the arrival link (the first hop over all), one draw per hop, none for a single candidate. No candidate drops it; a spent seed (TTL 0) is consumed; a seed this node already forwarded is dropped (the duplicate list, as for RREQs). Its deposit at every node that hears it, overhearers included, is the advertisement. A node with no neighbour sends none that period and draws nothing (readings, pre-registered on [#201](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)). Arm: yes, every seed period, TTL 4, start phase U[0, 30 s) | as written (seeds per period, phase: Parameters rows) |
| ch. 4: packet fields: source, destination, previous hop, next hop, message ID, TTL; previous and next hop may come from the MAC header | [R05] §4.2.6, p. 75 | One POD, versioned header (org rule 3), carrying previous and next hop itself rather than reading the MAC header. In ns-3 it travels on every data packet right after the UDP header, or in front of any other transport header (the IPv4 protocol field still names the transport, and the UDP ports stay the application's, so the harness, which counts routing control as UDP not addressed to the data port, sees data as data), is replaced on every hop and removed before local delivery. Arm: control packets carry their own header (type, TTL, sequence, origin, target, hops); data carries no Termite header, only a `PrevHopTag` standing in for the MAC source, and no message ID | as written (widths: Parameters row, unknown); the ns-3 placement between the IPv4 and the transport header accepted by the maintainer on 2026-11-11 ([#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-6783813875)), moved after the UDP header so routing-bench does not count data as control (#95, approved by the maintainer on 2026-11-13; swarm-routing/HOPNET#85 did the same) |
| ch. 4: a datagram above the MTU | repo choice ([#98](https://github.com/swarm-routing/Termite/issues/98)), a simulator mapping: this sheet's reading of ch. 4 records nothing on fragmentation | The source cuts a datagram that would exceed its MTU with the header on into IPv4 fragments before the header goes on, so every fragment carries its own: in the first after the UDP header, in the others at the front of the IPv4 payload. Each is a packet of its own to the core (`originate`, message ID, eq. 4.3, holding, resends); the destination strips each header and IPv4 reassembles. A relay whose link has a smaller MTU drops the packet with a logged reason and an `ERROR_MSGSIZE` error callback; a resend (#202) above the MTU of the new link is lost with a log line, since its MAC drop is already reported. Reason: a header on the first fragment only leaves the others unroutable, and stripping it at the destination breaks their offsets. Cost: 23 header bytes per fragment; a datagram of n fragments makes n route decisions, takes n places in the bounded lists and lays trail n times at each node (eq. 4.1); its fragments may take different routes, and losing one loses the datagram, as in IPv4. A datagram that fits is unchanged. Arm: data carries no header, so the case does not arise | repo choice |
| ch. 4: duplicate list: with message IDs, a node keeps the packets it has forwarded or overheard and drops a packet seen again, without updating its table, which prevents counting an overheard packet twice and kills loops | [R05] §4.3.2, p. 78, §4.3.9, pp. 81–82 | On, with a message ID on every packet; the list is capped (org rule 7; size: Parameters row) and records the IDs this node has forwarded (accepted as next hop), not IDs it only overheard ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757156388)). An overheard copy deposits once (one deposit per packet per node) and is never forwarded; the first copy addressed to the node is processed and forwarded even if its ID was overheard, without a second deposit; a copy whose ID the node has forwarded is dropped without updating its table. Exempt, with the default-off bounce on: a packet coming back from the neighbour this node just forwarded it to (the dead-end bounce, row above; [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757064677)). No header change. Arm: no; every received or overheard copy deposits, loops end only at the TTL Arm: no; every received or overheard copy deposits, loops end only at the TTL | deviation: on (maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)), but the list holds forwarded IDs only, not overheard ones as §4.3.2 and §4.3.9 describe; §4.3.9's aim (no double counting) is kept by the one-deposit rule ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757156388)). §4.3.2 makes the list optional ("If loops cannot be tolerated"), §4.3.9 says a promiscuous node "should maintain" the list, §4.2.6 calls the ID "not required"; ch. 4 always runs promiscuous, so §4.3.9 applies (arm: deviation, see Differences) |
| ch. 4: TTL: every packet type carries one; it bounds loops and wrong turns | [R05] §4.3.2, p. 78, Table 4.1 | Per-type TTLs from Table 4.1. A data packet dropped on its spent TTL is reported as such (`core::Router::droppedOnTtl`, the adapter's `TtlDrop` trace), since IPv4 sees it only as a route error (#6, B1). Arm: control yes; data no, it uses the harness's IP TTL (64) | as written (arm: deviation, see Differences) |
| ch. 4: a packet whose next hop has gone may be resent to a neighbour that can still be reached | [R05] §4.3.4, p. 79 | In `core/` and the adapter (#202): the adapter hands a data packet the MAC gave up on (`OnDataUndelivered`, after `OnLinkFailure`) to `Router::onUndelivered` with the link it arrived on. The core removes the failed neighbour's row (§4.2.3, p. 73) and forwards by eq. 4.3, never on the arrival link (§4.2.5, p. 74) nor, while the capped failure record still holds the packet, on a neighbour it already failed at; the resend costs a TTL hop. The duplicate list records the new next hop on the packet's key, which keeps its age, so the resend is not a duplicate of its own first send. A dead end drops it ([RW03] §II-B, p. 3; the bounce when `deadEndBounce` is on). A destination no longer known drops it too: a resend is not held. The adapter sends it with `ForwardData` and the forwarding callback it keeps from its own data path (the base's `ResendData` needs a callback the base sets only on control reception). Retry bound and TTL: Parameters rows "resend bound" and "TTL on a resend" (read 2026-11-28, [#202](https://github.com/swarm-routing/Termite/issues/202#issuecomment-7247518321)). Arm: yes (`MacReinject`) | as written (Roth's defence slides, slide 15, say the same); bound and TTL repo choices |
| ch. 4: control packets are forwarded with high priority | unknown | A priority queue for control, if the adapter's MAC allows it. Arm: no, one MAC queue | as written, from Roth's defence slides only (slide 15; no public record, so no `[KEY]`); the dissertation does not say it |
| ch. 4: links are assumed symmetric: a packet heard from a node means packets can go back to it | [R05] §4.3.11, p. 83 | Assumed; no unidirectional-link handling. Arm: the same | as written |
| ch. 5: true continuous decay, evaluated at every observation of a cell (arrival and forwarding) | [R05] §5.2.1, pp. 94–95, eq. 5.3 | None. Arm: its decay is this, applied to ch. 4 | not implemented: ch. 5 only (ch. 4 decays periodically) |
| ch. 5: the cumulative path metric piggybacked on every packet; the deposit is the path utility γ (γPF) | [R05] §5.2.1, p. 95, eq. 5.4 | None. Arm: no | not implemented: ch. 5 only |
| ch. 5: forwarding may return to the previous hop (eq. 5.1), and source pheromone repel R pushes a packet away from its source (eq. 5.2) | [R05] §5.2.2, pp. 96–97, eq. 5.1, eq. 5.2 | None. Arm: no | not implemented: ch. 5 only |
| ch. 5: no control traffic: an unknown destination is forwarded uniformly; no route repair; no loop prevention; no duplicate detection, every copy updates the table | [R05] §5.2.2, pp. 97–99 | None. Arm: no (it is ch. 4) | not implemented: ch. 5 only |
| ch. 5: eleven pheromone update methods (classic filter, γPF, averaging, γ̄PF, pBF, ABC+X ×3, box filter, oracle, random); γPF has the best goodput, γ̄PF the best delivery efficiency | [R05] §5.3, §5.4.6, eq. 5.3, eq. 5.9 | None. ABC+X borrows ABC's forwarding [S97], as [R05] §5.3.6 describes it | not implemented: ch. 5 only |
| ch. 7: table cells start at zero; a neighbour row stays until the link is explicitly lost; a destination column goes when all of it has decayed | [R05] §7.2.1, p. 145 | None | not implemented: ch. 7 only |
| ch. 7: forwarding with source repel over all neighbours | [R05] §7.2.2, eq. 7.1 | None | not implemented: ch. 7 only |
| ch. 7: γPF, γ̄PF or pBF, with continuous decay, a 4-byte piggybacked metric and promiscuous updates (a node not addressed updates and drops) | [R05] §7.2.3, pp. 147–150, eq. 7.2, eq. 7.3, eq. 7.4 | None | not implemented: ch. 7 only |
| ch. 7: route discovery by flooding: only the designated next hop rebroadcasts, any node overhearing with destination pheromone replies, RREPs follow source pheromone, a seen-RREQ list keyed by (source, sequence number); held packets dropped after the hold time | [R05] §7.2.4, pp. 150–151 | None | not implemented: ch. 7 only |
| ch. 7: no route repair, no route error; a packet is dropped only when every neighbour has gone; three packet types (data, RREQ, RREP), no hello or seed | [R05] §7.2.5, p. 151, §7.2.6, pp. 151–153 | None | not implemented: ch. 7 only |

## Parameters

| Parameter | Value | Source | Notes |
|---|---|---|---|
| ch. 4: pheromone deposit per packet, γc (`Config::deposit`; ns-3 attribute `Deposit`) | 1 | [RW03] eq. 1, p. 2 | the 2003 paper's "nominal value" of γ ([#22](https://github.com/swarm-routing/Termite/issues/22#issuecomment-7089283580)); adopted by the maintainer on 2026-11-24 ([#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7142394274)). The dissertation's §4.2.2 (eq. 4.1, p. 72) names a constant γc but gives no value, and Table 4.1 omits it. That the deposit is this constant, not p. 71's path utility, was decided on 2026-11-10 ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)). Ch. 5's classic filter and the arm also use 1 ([R05] p. 108) |
| ch. 4: initial pheromone (`Config::initialPheromone`; ns-3 attribute `InitialPheromone`) | 1 | [R05] Table 4.1, p. 84 | every cell of a new destination column, and of a new neighbour's row and column (§4.2.4, p. 73–74) |
| ch. 4: pheromone ceiling (`Config::pheromoneCeiling`; ns-3 attribute `PheromoneCeiling`) | 10000 | [R05] Table 4.1, p. 84 | no cell may exceed it (§4.2.4, p. 74) |
| ch. 4: pheromone floor (`Config::pheromoneFloor`; ns-3 attribute `PheromoneFloor`) | 0.1 | [R05] Table 4.1, p. 84 | no cell decays below it (§4.2.4, p. 74). Reading: it is also the "minimum value" a column or row must reach to count as decayed and be removed (§4.2.3, p. 73); the paper does not name the two the same |
| ch. 4: decay rate, τ (`Config::decayRate`; ns-3 attribute `DecayRate`) | 0.105 per decay period | [R05] Table 4.1, p. 84 | every cell is multiplied by e^(−τ) ≈ 0.90 once per decay period (eq. 4.2, p. 72). Dimensionless per period here; a rate in s⁻¹ in chs. 5 and 7 |
| ch. 4: decay period (`Config::decayPeriod`; ns-3 attribute `DecayPeriod`) | 1 s | [R05] Table 4.1, p. 84 | "nominal" (§4.2.3, p. 72). Periodic, not continuous |
| ch. 4: pheromone threshold, K (`Config::threshold`; ns-3 attribute `Threshold`) | 0 | [R05] §4.2.5, p. 74 | "nominal value of K is zero". §6.3.2 ([R05] p. 129) argues Termite must have K > 0 so lesser links keep some probability; with the floor at 0.1 no cell is ever 0, so K = 0 does not zero a link in ch. 4 |
| ch. 4: pheromone sensitivity, F (`Config::sensitivity`; ns-3 attribute `Sensitivity`) | 2 | [RW03] eq. 3, p. 3 | the 2003 paper's nominal value, with K = 0 ([#22](https://github.com/swarm-routing/Termite/issues/22#issuecomment-7089283580)); adopted by the maintainer on 2026-11-24 ([#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7142394274)). The dissertation's §4.2.5 (p. 74) gives only its effect (F > 1 sharpens, F = 1 normalises). Ch. 5 finds no gain above F = 10 ([R05] §5.4.5, p. 114); ch. 7 runs F = 10 ([R05] p. 154), and so did the arm; #59 runs one F = 10 cell to compare (#5) |
| ch. 4: rreq timeout (`Config::rreqTimeout`; ns-3 attribute `RreqTimeout`) | 2 s | [R05] Table 4.1, p. 84 | a buffered data packet with no reply by then is dropped (§4.2.6, p. 75) |
| ch. 4: RREQs per route request (`Config::rreqsPerRequest`; ns-3 attribute `RreqsPerRequest`) | 2 | [R05] Table 4.1, p. 84 | "may be tuned" (§4.2.6, p. 76) |
| ch. 4: RREQ retries after the timeout | 0 | [R05] §4.2.6, p. 75 | reading: the text drops the packet at the timeout and describes no re-send |
| ch. 4: data TTL (`Config::dataTtl`; ns-3 attribute `DataTtl`) | 32 hops | [R05] Table 4.1, p. 84 | the arm uses the harness's IP TTL (64) |
| ch. 4: RREQ TTL (`Config::rreqTtl`; ns-3 attribute `RreqTtl`) | 32 hops | [R05] Table 4.1, p. 84 | |
| ch. 4: RREP TTL (`Config::rrepTtl`; ns-3 attribute `RrepTtl`) | 32 hops | [R05] Table 4.1, p. 84 | |
| ch. 4: seed TTL (`Config::seedTtl`; ns-3 attribute `SeedTtl`) | 4 hops | [R05] Table 4.1, p. 84 | random walk (§4.2.6, p. 77) |
| ch. 4: seed period (`Config::seedPeriod`; ns-3 attribute `SeedPeriod`) | 30 s | [R05] Table 4.1, p. 84 | per node, presumably; not said |
| ch. 4: seeds per period | 1 | repo choice ([#201](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)): as the arm | §4.2.6 (p. 77) gives none |
| ch. 4: seed start phase | U[0, seed period) after `start()` | repo choice ([#201](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)): as the arm | not given; one `IRng` draw per node |
| ch. 4: hello period (`Config::helloPeriod`; ns-3 attribute `HelloPeriod`) | 1 s | [R05] Table 4.1, p. 84 | hellos only while the node's table is empty, until a reply (§4.2.6, p. 77) |
| ch. 4: first hello phase (`Config::helloPhase`; ns-3 attribute `HelloPhase`) | U[0, 100 ms) after `start()`, and after the table empties | repo choice ([#201](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)): as the arm | not given; spreads the first hellos of nodes started together; one `IRng` draw per run of hellos (`Config::helloPhase`) |
| ch. 4: hello reply delay or jitter (`Config::helloReplyJitter`; ns-3 attribute `HelloReplyJitter`) | U[0, 10 ms) | repo choice ([#201](https://github.com/swarm-routing/Termite/issues/201#issuecomment-7228077495)): as the arm | every hearer replies (p. 77); no delay given. The jitter spreads the replies of a hello's hearers; one `IRng` draw per reply (`Config::helloReplyJitter`) |
| ch. 4: pending-packet buffer capacity (`Config::heldCapacity`; ns-3 attribute `HeldCapacity`) | 64 packets per node | repo choice ([#200](https://github.com/swarm-routing/Termite/issues/200#issuecomment-7143335202)): the arm's shared queue size; org rule 7 | §4.2.6 (p. 75) buffers but sets no cap. A packet that finds the buffer full is dropped; held packets leave when released or at the rreq timeout |
| ch. 4: dead-end bounce (`Config::deadEndBounce`; ns-3 attribute `DeadEndBounce`) | off | [RW03] §2 | off drops a data packet whose only neighbour is its arrival link, as [RW03] says (maintainer decision 2026-11-24, [#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7142394274)); on sends it back on that link, the 2026-11-10 decision ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)) kept as a default-off mechanism (Mechanisms row "no next hop although the destination is known") |
| ch. 4: deterministic math (`Config::deterministicMath`; ns-3 attribute `DeterministicMath`) | on | repo choice ([#259](https://github.com/swarm-routing/Termite/issues/259#issuecomment-7257673707), RCAPA TRM-001) | not in the paper: the maths is eq. 4.2's factor e^(-τ) and eq. 4.3's weights ((P + K)/best)^F, unchanged. Off (`false`) calls the libm's `std::exp` and `std::pow`, whose last bit differs between libms (glibc, musl); on (the default) calls swarm-core's `swarm::core::det::exp` and `det::pow` (v2.2.0, `swarm-det-math.h`; the same bits on every conforming platform). `rouletteSelect` has no `pow` and no `det::` variant; it is unchanged either way. The default moved to on after the A/B on paired seeds was bit-identical ([#259](https://github.com/swarm-routing/Termite/issues/259#issuecomment-7260889626)) |
| ch. 4: duplicate (message-ID) list size (`Config::duplicateListSize`; ns-3 attribute `DuplicateListSize`) | 64 entries | repo choice (maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)): the paper gives no size and org rule 7 needs a cap | the IDs this node has forwarded ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757156388)); §4.3.2 (p. 78) and §4.3.9 (p. 82) also list overheard ones |
| ch. 4: deposited-ID record size (`Config::depositRecordSize`; ns-3 attribute `DepositRecordSize`) | 256 entries | repo choice (#6): four times the duplicate list, since a node overhears every neighbour (about 13, [R05] p. 90) | one deposit per packet per node ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6757156388)) needs the IDs a node has deposited for, overheard ones included; bounded by org rule 7 |
| ch. 4: duplicate (message-ID) list entry lifetime | — | unknown | not given, and not decided on 2026-11-10; with the 64-entry cap an entry leaves at the latest when evicted |
| ch. 4: pheromone table cap (`Config::tableCapacity`; ns-3 attribute `TableCapacity`) | 4096 cells | repo choice (#6): the paper gives none and org rule 7 needs one; 100 destinations over 40 neighbours | up to N² values (§4.3.3, p. 78). A new neighbour or destination the table cannot hold is not learned |
| ch. 4: resend bound (next-hop failure) | at most once per neighbour, then the dead-end rule: the neighbours a packet failed at are recorded and not chosen for it again while the record holds it; past that, the data TTL ends the chain (each resend costs a hop) | repo choice ([#202](https://github.com/swarm-routing/Termite/issues/202#issuecomment-7247518321)): [R05] §4.3.4 (p. 79) gives no count, limit or timer, and [RW03] says nothing on retries. Each failure removes the failed row ([R05] §4.2.3, p. 73), the arrival link is never a candidate (§4.2.5, p. 74), a dead end drops ([RW03] §II-B, p. 3), and the data TTL is 32 (Table 4.1, p. 84); together they bound a packet's resends at a node by its neighbours while the failure record below holds the packet, and by its data TTL (each resend costs a hop) once the record has evicted it | removing the row alone does not keep the bound, since a failed neighbour heard again gets its row back (CodeRabbit on #253): a record of failed neighbours per packet, capped at the duplicate list's size (org rule 7), excludes them while it holds the packet (an evicted packet may meet a failed neighbour again, and the TTL rule bounds it); no `Config` constant of its own; `TestUndeliveredResend` |
| ch. 4: TTL on a resend | decremented, as for any send | repo choice ([#202](https://github.com/swarm-routing/Termite/issues/202#issuecomment-7247518321), revised on #253): ch. 4 is silent; the nearest rule is ch. 7 ReTermite's TTL, decremented at each visited node ([R05] §7.2.6, p. 153). The pre-registered choice gave the failed hop back (it visited no node); it was revised because the failure record is capped, and only a TTL cost per resend bounds a packet's resends once the record has forgotten it (CodeRabbit on #253) | the IPv4 TTL still drops by one more hop, as on any IP forward |
| ch. 4: neighbour-loss detection (silence time or retries) | — | unknown | a neighbour lost "by means of communications failure" is removed (§4.2.3, p. 73); the paper's perfect MAC never needed a constant |
| ch. 4: header field widths | 23 bytes: version 1, type 1, source 4, destination 4, previous hop 4, next hop 4, message ID 4, TTL 1 | repo choice (#6): org rule 3; addresses as wide as an IPv4 address, a 1-byte TTL as ch. 7's (p. 153) | §4.2.6 (p. 75) lists the six fields (source, destination, previous hop, next hop, message ID, TTL) without sizes; `core/termite-packet.h`, `kPacketWireVersion` 1 |
| ch. 4: concurrent route requests per destination | 1 | repo choice ([#200](https://github.com/swarm-routing/Termite/issues/200#issuecomment-7143335202)): as the arm | §4.2.6 (p. 76) does not say whether a second request may start while one is pending. Data for a pending destination joins the held set and sends no RREQ |
| ch. 4: RREP message ID | the answered RREQ's ID with the top bit set | repo choice ([#200](https://github.com/swarm-routing/Termite/issues/200#issuecomment-7143335202)): the RREP's source is the requested destination, so its ID must not collide with that node's own IDs | the destination's own counter stays below 2³¹ in any run this repository makes. Two requesters can pick the same RREQ ID for the same destination, so the ID alone does not tell their RREPs apart. The duplicate list and the deposited-ID record are therefore keyed by (source, destination, message ID): a RREP's destination is its requester, and (requester, RREQ ID) is unique. For data and RREQs the destination adds nothing, since a packet keeps it hop to hop |
| ch. 4: message IDs across a restart | the counter goes on from where it was | repo choice ([#92](https://github.com/swarm-routing/Termite/issues/92)): neighbours still hold the node's old IDs in their duplicate and deposit records, so a counter restarted at 0 would have its first packets dropped as duplicates and not deposited for | stands for a counter kept in stable storage; everything else the node learned is cleared |
| ch. 5: pheromone deposit, γc (classic filter) | 1 | [R05] p. 108 | stated in the 50-node results discussion; γPF instead deposits the path utility γ (eq. 5.4, p. 101) |
| ch. 5: path metric (link cost) | distance² | [R05] §5.4.1, p. 105 | "a simple energy model" |
| ch. 5: utility as a function of cost | — | unknown | not written out. K50 = 5×10⁻⁵ = 1/(100² + 100²) suggests utility = 1/(path cost): an inference |
| ch. 5: pheromone threshold, K | K50 = 5×10⁻⁵ (50 nodes), K100 = 2.51×10⁻⁵ (100 nodes) | [R05] §5.4.1, p. 105 | "the utility of a hypothetical link spanning the diagonal of the simulation area": derived from the scenario, not a constant |
| ch. 5: pheromone sensitivity, F | swept 1, 2, 5, 10, 20, 50 | [R05] §5.4.1, p. 105 | no default; no gain above F = 10 ([R05] §5.4.5, p. 114) |
| ch. 5: decay rate, τ | swept 0.1, 0.2, 0.5, 1, 2, 5 s⁻¹ | [R05] §5.4.1, p. 105 | no default; continuous decay over observation inter-arrival times (eq. 5.3, p. 100) |
| ch. 5: source repel sensitivity, R | — | unknown | defined, R ≥ 0 (eq. 5.2, p. 97); no value in §5.4.1. Ch. 6's analytic example uses 0.5 ([R05] p. 128); ch. 7 uses 0.5 |
| ch. 5: TTL | 32 hops | [R05] §5.4.1, p. 105 | all packets |
| ch. 5: ABC+X exploration probability | 5 % | [R05] §5.4.1, p. 105 | only for the ABC+X variants (§5.3.6) |
| ch. 5: piggybacked metric size | 8 bytes | [R05] §5.2.1, p. 95 | "on many platforms"; 4 bytes in ch. 7 |
| ch. 7: pheromone update method | γPF, γ̄PF or pBF | [R05] §7.2.3, eq. 7.2, eq. 7.3, eq. 7.4, p. 149–150 | all three are run; none is named the default |
| ch. 7: pheromone deposit, γ | — | unknown | the packet's cumulative path utility (p. 149); for hop count the formula is not written out. K = 1/32 at TTL 32 suggests γ = 1/hops: an inference |
| ch. 7: pheromone threshold, K | 1/32 | [R05] §7.3.1, p. 154 | |
| ch. 7: pheromone sensitivity, F | 10.0 | [R05] §7.3.1, p. 154 | |
| ch. 7: decay rate, τ | 2.0 s⁻¹ | [R05] §7.3.1, p. 154 | continuous decay. Held at 2.0 "to make each scenario directly comparable"; §7.4.1 ([R05] p. 166) finds τ ≈ 0.1 best at 1 m/s and τ ≈ 1.0 at 10 m/s (γ̄PF) |
| ch. 7: source repel sensitivity, R | 0.5 | [R05] §7.3.1, p. 154 | eq. 7.1 (p. 146) |
| ch. 7: maximum TTL | 32 hops | [R05] §7.3.1, p. 154 | all packets, RREQ floods included; 1-byte field (p. 153) |
| ch. 7: route request hold time | 1.28 s | [R05] §7.3.1, p. 154 | AODV's ACTIVE_ROUTE_TIMEOUT in that setup; held packets dropped after it (§7.2.4, p. 151) |
| ch. 7: RREQ retries | — | unknown | §7.2.4 (p. 150–151) describes none |
| ch. 7: held-packet buffer capacity | — | unknown | every packet for the sought destination is cached (p. 151); no cap; org rule 7 needs one |
| ch. 7: seen-RREQ list size and lifetime | — | unknown | keyed by source and sequence number (p. 151); no cap given |
| ch. 7: initial pheromone | 0 | [R05] §7.2.1, p. 145 | new neighbour rows and new destination columns start at zero |
| ch. 7: pheromone floor and ceiling | — | unknown | ch. 7 describes none; γ̄PF bounds itself by averaging (p. 149–150) |
| ch. 7: destination-removal threshold | — | unknown | a column is removed when "all of the pheromone on it decays" (p. 145), but exponential decay never reaches zero, so a threshold is needed |
| ch. 7: header size | 24 bytes | [R05] §7.2.6, p. 152 | type 1, source 4, destination 4, previous hop 4, next hop 4, pheromone 4 (p. 152), TTL 1, data length 2 (p. 153) |
| scenario ch. 4: nodes, duration | 100 nodes, 600 s | [R05] §4.4.1, p. 83 | Opnet; only node speed varies |
| scenario ch. 4: area, range, bit rate | 50 × 50 m, 10 m, 1 Mbit/s | [R05] Table 4.1, p. 84 | |
| scenario ch. 4: mobility | random waypoint, 60 s initial pause, then none; all nodes the same speed | [R05] §4.4.1, p. 85 | |
| scenario ch. 4: traffic | each node, 1 packet every 0.5 s, 64 B, to one random destination; every packet acknowledged | [R05] §4.4.1, p. 85 | the acknowledgement keeps the sink's pheromone alive |
| scenario ch. 4: MAC | perfect: no errors or collisions, queues modelled | [R05] §4.4.1, p. 85 | ns-3 has no equivalent |
| scenario ch. 4: node speeds | 0, 1, 2, 5, 10 m/s | [R05] p. 89 | the speeds of Table 4.2; Fig. 4.4's axis runs 0–10 m/s and Figs. 4.2, 4.3 and 4.5 use a log axis up to 10 m/s. Nothing above 10 m/s |
| scenario ch. 4: link state changes per node per second | 1.18, 2.41, 5.88, 11.25 at 1, 2, 5, 10 m/s | [R05] p. 89 | Table 4.2; 0 at 0 m/s; "approximately linear" in speed |
| scenario ch. 4: mean neighbours per node | slightly under 13 | [R05] p. 90 | "simple calculations based on node density"; a random walk's route confidence is then about 0.08 |
| scenario ch. 4: runs per data point | — | unknown | §4.4 states neither the number of runs nor any spread; the figures carry no error bars |
| scenario ch. 7: nodes, area, radio | 100 nodes, 2200 × 600 m, 802.11b at 2 Mbit/s, 250 m range | [R05] §7.3.1, p. 153 | MAC modified for promiscuous reception and to return failed packets to routing (p. 153–154) |
| scenario ch. 7: mobility, duration | random waypoint, zero pause, uniform speed 1, 5, 10, 20 m/s; 600 s | [R05] §7.3.1, p. 154 | ≥ 2 runs at high speeds, 5 at low |
| scenario ch. 7: traffic | 10 nodes, 512 B, exponential inter-arrival mean 0.5 s, each to a unique partner that acknowledges every packet | [R05] §7.3.1, p. 154 | compared with AODV, its parameters per [R05] ref. [41] (the AODV web page, 2004), not RFC 3561 (ref. [42]); corrected in the review of 2026-11-28 (#251) |

## Differences from AntHocNet's termite arm

What the dissertation's ch. 4 says, what the arm (and its v2.5.0 anchor cell)
does, and the expected effect on §4.4's trend. The protocol rows come from
`ns3/baselines/adaptive/model/termite-routing-protocol.{h,cc}`,
`adaptive-routing-base.cc` and `adaptive-tables.h`; the scenario rows from
`docs/benchmarks/v2.5.0-comparators.md`, the fixture
`ns3/tools/fixtures/termite/termite-anchor.flows` and the `##CONFIG##` line of
`results/cells/anchor-termite-s1-v250c.txt` (AntHocNet `main`). An effect
written "expected" is a hypothesis for #5, not a measurement.

| Paper | Arm | Difference |
|---|---|---|
| ch. 4: γc not given (eq. 4.1); [RW03] eq. 1 gives 1, this repository's default | `Gamma` = 1 | a value ch. 4 does not state; matches ch. 5's classic filter (p. 108). Expected effect: sets the scale F acts on (a fresh column's arrival link goes from 1 to 2, against 1 elsewhere); small on its own |
| ch. 4: F not given (eq. 4.3); [RW03] eq. 3 gives 2, this repository's default | `Sensitivity` = 10 | taken from ch. 7 ReTermite (p. 154), a different version. Expected effect: at F = 10 a 2:1 pheromone ratio becomes 1024:1, so forwarding is nearly deterministic on the most reinforced link; under mobility that link is often stale, so a high F lengthens recovery and data walks. Direction on the trend unknown |
| ch. 4: periodic decay, e^(−τ) every 1 s (eq. 4.2) | continuous e^(−(t − t_last)·τ), τ = 0.105 per second | chs. 5/7's continuous decay with ch. 4's constant: equal at whole periods, up to e^(0.105) ≈ 11 % apart in between, and different in the order of decay and deposit. Expected effect: small |
| ch. 4: data TTL 32 | the harness's IP TTL, 64 | looping data lives twice as long. Expected effect: walks of 33 to 64 hops that ch. 4 would drop are delivered and counted, which raises PDR and the mean data hop count at every speed and widens the hop count's spread; both enter the anchor's two metrics |
| ch. 4: a promiscuous node "should maintain" a list of forwarded and overheard message IDs and drop repeats without updating its table (§4.3.9, pp. 81–82) | no message ID, no duplicate list; every received and overheard copy deposits (this repository: on, 64 entries, maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)) | Expected effect: the misleading gradient §4.3.9 describes (a node credits its downstream neighbour with a path to the source that runs back through itself), so data turns back and loops until the TTL. Candidate cause of the arm's long data paths at low speed (6.65 hops at 1 m/s against AODV's 3.11), which raises the baseline the speed trend is measured from |
| ch. 4: no rule for data at a dead end (N − r empty); [RW03] §2 drops it, this repository's default (maintainer decision 2026-11-24, [#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7142394274); the bounce of 2026-11-10 is a default-off option) | held in the shared queue up to 30 s or 64 packets | Expected effect: some of those packets are delivered late instead of dropped at once, and the rest are dropped after 30 s; slightly higher PDR and delay than [RW03] |
| ch. 4: unknown destination, data dropped at the rreq timeout (2 s, p. 75) | dropped at 2 s only if the destination is still unknown; otherwise kept in the 64-packet, 30 s queue until a next hop exists | Expected effect: slightly higher PDR and delay than ch. 4 |
| ch. 4: nothing on concurrent route requests | one request per destination at a time | Expected effect: fewer RREQs; small |
| ch. 4: control packets at high priority (Roth's defence slides, slide 15) | one MAC queue | Expected effect: RREQs and RREPs wait behind data; mild at the anchor's load |
| ch. 4: hello reply delay not given | U[0, 10 ms); first hello in U[0, 100 ms) | an unrecorded repo choice. Expected effect: none on the trend |
| ch. 4: seed phase not given | uniform in [0, seed period) | an unrecorded repo choice. Expected effect: none on the trend |
| scenario §4.4.1: perfect MAC, no errors or collisions, queues modelled (p. 85) | ns-3 802.11 (`rateManager=constant2`), `propagation=range` at 250 m | Expected effect: collisions and hidden terminals lose data and control, and a lost neighbour is found only at the MAC retry limit. On the anchor's range-propagation cells this loss is small: of the packets offered, 0.90 % end at the MAC at 1 m/s and 4.43 % at 20 m/s, against 46.41 % and 46.54 % expiring on TTL (`##DROPID##` rows of `anchor-termite-s{1,20}-v250c.txt`). The 30 % MAC loss in the v2.5.0 family results is the Nakagami fading grid, not the anchor |
| scenario §4.4.1: every one of the 100 nodes sends 2 packets/s of 64 B to one random destination (p. 85) | 10 pairs (20 of the 100 nodes), 1024 bit/s each way, 64 B packets (fixture) | a fifth of the senders. Expected effect: far less pheromone-laying traffic; 80 nodes are never sources, so most nodes learn a destination only from passing data, replies and seeds (every 30 s, TTL 4), and a column with no new deposit reaches the floor in about 22 to 29 s (cells at 1 or 2), longer with more deposits. Thinner trails mean more random walking at every speed: the stigmergy §4.4 measures is starved |
| scenario §4.4.1: a reply is returned when a packet arrives, simulating an acknowledgement (p. 85) | an independent reply CBR flow at the same rate, starting 0.25 s after the forward flow | Roth's acknowledgement exists only for a delivered packet and leaves the destination at once, along a trail that just worked; the reply flow is sent regardless and routes by its own trail. Expected effect: at high speed the reverse trail tracks delivery less well; PDR is taken over both directions. The arm's README fidelity notes say the anchor uses acknowledged (TCP) traffic; the committed anchor cells ran UDP (`##CONFIG## … transport=udp`) with this reply flow |
| scenario §4.4.1: 60 s stationary start, then zero pause (p. 85) | `pause=0` from t = 0; flows start at 60 s | Roth's tables form on a static topology before nodes move; the anchor's form while moving. Expected effect: a worse start at high speed, which steepens the trend slightly |
| scenario §4.4.1: speeds 0, 1, 2, 5, 10 m/s (Table 4.2), every node at one speed ([R05] §4.4.1, p. 85) | `--speed` 1, 5, 10, 20 m/s; the rule compares 20 with 1 m/s. Each random-waypoint leg draws its speed from U(1, S): the harness's `--speedMin` defaults to 1 (`routing-bench-harness.cc`, `routing-bench-run.cc`), and the `##CONFIG##` line omits it at 1 | not a fixed speed, and not scaled with the 25× field and range (next row). The long-run (steady-state) time-averaged speed of U(a, b) legs is (b − a)/ln(b/a): 1.00, 2.49, 3.91 and 6.34 m/s for the four cells, which is 0.04, 0.10, 0.16 and 0.25 m/s on §4.4's 10 m scale. These are estimates, not measured run averages: plain random waypoint starts outside its stationary distribution, so a 600 s cell averages somewhat faster than the long-run value at 5–20 m/s (the 1 m/s cell is exact). The contrast therefore spanned roughly a 6× speed ratio, not 20×, and all of it sits below §4.4's 1 m/s; §4.4's 1–10 m/s would be 25–250 m/s here. Expected effect: the anchor probes a much slower topology-change regime than §4.4, where the trend may be flat (#5 hypothesis H2a). Pre-registered ([#5](https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757193490), accepted 2026-11-10): run S re-runs the anchor at fixed speeds 25, 50, 125 and 250 m/s (`--speedMin` = `--speed`), seeds 1..25; run P repeats the v2.5.0 1 and 20 m/s command lines at seeds 1..30 on `ns3-dev:3.48-optimized` (not v2.5.0's ns-3.42; the committed rows are not pooled with it) |
| scenario Table 4.1: 50 × 50 m, 10 m range, 1 Mbit/s | 1250 × 1250 m at 250 m (the same 5 × 5 ranges), 802.11 | the geometry is kept: about 12.4 neighbours per node ignoring the border, against [R05] p. 90's "slightly less than thirteen". Expected effect: small on density; speed is not scaled with it (previous row) |
| scenario §4.4: Opnet; runs per point and spread not stated | ns-3.42 optimized, 10 seeds per speed | Expected effect: power. Termite's PDR SD is 7.2 pp at 1 m/s and 3.6 pp at 20 m/s, so a 5 pp fall does not separate from zero at 10 seeds (v2.5.0: −4.91 pp [−10.36, +0.54]) |

## Delivery cost under one-way traffic

The default rules lose about half of one-way traffic, even on a static
network. In the recorded v0.2.0 run (swarm-routing/benchmarks#243, 20 seeds, 50
nodes, 1500 × 300 m, 20 one-way UDP flows), Termite's mean PDR is 53.44 % on
`static-mesh` against AODV's 94.64 %, and 44.26 % on `grid-rwp` against 83.96 %.
46.4 % of the packets offered on `static-mesh` end for want of a route. The
split of those 41,043 drops and its commands are on
[#334](https://github.com/swarm-routing/Termite/issues/334#issuecomment-8039256922).

| Rule that dropped the packet | `static-mesh` | `grid-rwp` |
|---|---|---|
| duplicate list: it came back to a node that had forwarded it | 39,640 | 32,171 |
| rreq timeout | 1,403 | 891 |
| dead end | 0 | 0 |
| pending-packet buffer capacity | 0 | 0 |

The cause is three rows of this sheet acting together, each as written:

- **Pheromone on every packet (eq. 4.1)** deposits for a packet's source, so
  only packets from a destination refresh the trail towards it. A one-way flow
  brings none back after its RREP.
- **Forwarding (eq. 4.3) at F = 2** then has little to follow. One deposit on a
  new column makes a 2:1 ratio, weighted 4:1: with 15 neighbours the best one
  gets 22 % of the draw.
- **The duplicate list** ends such a walk at the first node it visits twice. It
  is where the packets end, not why they are lost: with the list cut to one
  entry, PDR rises by only about 1 to 2 pp.

§4.4's traffic does not have this gap: every packet is acknowledged, which
keeps the sink's pheromone alive (Parameters row "scenario ch. 4: traffic").
A pre-registered run confirms that the missing return traffic is the main cause
(`return-flow-84eaad1`, plan in
[`tools/bench/campaigns/`](../tools/bench/campaigns/return-flow-84eaad1.yaml), 20
paired seeds, 21 to 40). It adds to each of the 20 flows its reverse and reads
the forward PDR: the delivered share of the original flows alone.

| Forward PDR | one-way | with return flow | gain, paired 95 % CI |
|---|---|---|---|
| `static-mesh`, termite (the gate) | 54.09 % | 98.72 % | +44.63 pp [+40.98, +48.29] |
| `static-mesh`, aodv | 94.25 % | 91.78 % | -2.47 pp [-3.62, -1.32] |
| `static-mesh`, olsr | 99.84 % | 99.83 % | -0.01 pp [-0.33, +0.31] |
| `grid-rwp`, termite | 41.06 % | 85.21 % | +44.15 pp [+42.79, +45.52] |
| `grid-rwp`, aodv | 84.32 % | 83.27 % | -1.05 pp [-2.16, +0.07] |
| `grid-rwp`, olsr | 74.34 % | 73.71 % | -0.63 pp [-0.96, -0.30] |

The rule asked for a gain above half of what one-way traffic loses, on
`static-mesh`; the margin over that half is +21.67 pp [+19.91, +23.43]. Only
this row is a verdict; the others are reported. A return cell offers twice the
load, so the two columns compare a cause, not protocol quality. The reading
([`return_flow_reading.py`](../tools/bench/return_flow_reading.py)) was amended
after the cells were collected and before any result was computed: it keeps 7
one-packet count differences, all on `grid-rwp`. The amendment, its reason and
its acceptance are on
[#334](https://github.com/swarm-routing/Termite/issues/334#issuecomment-8069215524);
the cells are in `results/cells/return-flow-84eaad1/`. In the two
`grid-rwp` cells the raw `# drops termite` lines count loss events, not packets
([#347](https://github.com/swarm-routing/Termite/issues/347)), so their shares
sum to more than 100 %; the reading uses neither.

`Config::deadEndBounce` does not reduce this cost: these runs reach no dead
end, so the option never acts.

## Anchor candidate

| Trend | Scenario | Metric | Comparators | Source |
|---|---|---|---|---|
| As node speed rises, data goodput falls and the mean path length of delivered data rises sharply, while RREQ and RREP path lengths stay short and about constant | 100 nodes, 50 × 50 m, 10 m range, 1 Mbit/s perfect MAC; random waypoint, 60 s stationary start then no pause, all nodes at one speed, 0 to 10 m/s; 600 s; every node sends 64 B every 0.5 s to one random destination, which acknowledges each packet; Table 4.1 constants | data goodput (delivered fraction of data packets); mean hop count of delivered data; mean hop count of successful RREQs and RREPs | none: §4.4 runs Termite alone (AODV only as context). The org can rerun it except for the perfect MAC, which ns-3 does not have; the nearest is range propagation at a light load | [R05] §4.4.1, §4.4.2, Fig. 4.2, Fig. 4.3, Table 4.1 |

§4.4 gives the trend as curves only (Figs. 4.2–4.5); the text states no
goodput or hop-count value, so the paper sets no effect size to plan a seed
count against. The headline comparison with AODV (ReTermite at least 95 %
goodput against AODV at least 90 %, degrading more gracefully with speed,
[R05] §7.3.3, Fig. 7.1, p. 157) belongs to ch. 7's ReTermite, a different
version: it is not this repository's anchor.

### Anchor of record: run S

**S is the Termite anchor** (2026-12-09). Under #5's Amendment 1, run S
passes and the manipulation check holds. P's stage-1 PASS stands, so #5's
outcome table gives H3: the v2.5.0 miss was power. H1 is not supported on
#6's run (run H1 below; verdict accepted by the maintainer 2026-12-21), so run
S stays the anchor of record. Sources: the verdict on #5
([comment 7540105464](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7540105464)),
recorded in #295 under
[`results/cells/anchor-s-amend1-a554afe/`](../results/cells/anchor-s-amend1-a554afe/README.md).

| Run | Scenario | Gated metrics and rule | Comparator | Verdict | Source |
|---|---|---|---|---|---|
| S, generation `anchor-s-amend1-a554afe` | §4.4 scaled 25× (rows "scenario" above): 100 nodes, 1250 × 1250 m, 250 m range propagation, 802.11, random waypoint with no pause, every node at one fixed speed (`--speed=X --speedMin=X`, X ∈ {25, 50, 125, 250} m/s, §4.4's 1, 2, 5 and 10 m/s), 600 s, the `termite-anchor.flows` fixture; seeds 1..25 per cell; ns-3.49 optimized | 250 − 25 m/s, Welch 95 % CI. PDR gate: termite's PDR falls, CI below 0. Hops gate (Amendment 1): the difference-in-differences of termite − AODV delivered-data hops, paired by seed, CI above 0. PASS needs both | AODV in the same cells, same seeds; manipulation check: AODV's PDR falls, CI excluding 0 | **PASS**: PDR −19.92 [−20.90, −18.95] pp; hops DiD +0.764 [+0.706, +0.822]; AODV PDR −23.28 [−24.48, −22.07] pp | `reading.txt` of #295 (`anchor_miss_verdict.py --amendment 1`) |

History:

- **AntHocNet v2.5.0** (AntHocNet's arm, U(1, S) speeds, 10 seeds): MISS, the
  trend right but both CIs span zero (swarm-routing/AntHocNet#587).
- **Pre-registration of record** on #5, accepted 2026-11-10; an F = 10 cell
  added for this repository's arm on 2026-11-24.
- **Stage 1, `anchor-miss-609a069`** (#59,
  [comment 7430313400](https://github.com/swarm-routing/Termite/issues/59#issuecomment-7430313400)):
  S WRONG-WAY, P PASS, S-F10 WRONG-WAY. S's delivered-data hops fell with
  speed, as AODV's did in the same cells. The link-state-change rate matches
  Table 4.2 within 4.3 % (`linkchange-609a069`,
  [#59](https://github.com/swarm-routing/Termite/issues/59#issuecomment-7484252992)).
- **Amendment 1** (proposed in
  [comment 7482678376](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7482678376),
  accepted 2026-12-07 in
  [comment 7484289895](https://github.com/swarm-routing/Termite/issues/5#issuecomment-7484289895)):
  S's hops gate is judged relative to AODV. It applies only to runs dispatched
  after its acceptance; stage 1 is not re-scored.
- **`anchor-s-amend1-af48768`** (#288): withdrawn unread on 2026-12-08, when
  every protocol moved to one ns-3.49 image.
- **`anchor-s-amend1-a554afe`** (#291, recorded in #295): S PASS, the anchor
  above.
- **Run H1, `anchor-h1-5662a8a`** (pre-registered on #6 in
  [comment 7553291033](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7553291033),
  plan #314, read in #317, dfea2df; [recorded on #6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7898043865),
  verdict accepted by the maintainer 2026-12-21). S's endpoint cells, seeds
  1..25: AntHocNet's arm, this repository's arm and AODV. Both termite arms
  pass S's rule. **H1 is NOT SUPPORTED** because clause 1 fails: AntHocNet's
  arm's TTL-expiry share is below 40 % at both endpoints and falls with speed.
  H1(a) is NOT SUPPORTED. The numbers are in
  [`results/cells/anchor-h1-5662a8a/reading.txt`](../results/cells/anchor-h1-5662a8a/reading.txt).

## Open for #5

The facts on this sheet that the anchor-miss pre-registration (#5) needs.
None of them is a verdict; #5 decides which hypothesis each supports and which
runs tell them apart. In this section "the anchor" and "the anchor cells" mean
AntHocNet's v2.5.0 cells (its arm, speeds drawn from U(1, S)): historical
results, not run S, which uses fixed, scaled speeds (`### Anchor of record:
run S` above).

- **Arm deviations from ch. 4** that act at every speed (each with its expected
  effect in the
  [Differences table](#differences-from-anthocnets-termite-arm)): no duplicate
  list despite promiscuous reception (§4.3.9); F = 10 from ch. 7; data TTL 64, not 32; continuous, not periodic, decay; dead-end and
  held packets kept up to 30 s; no control priority. The first two and the
  TTL bear directly on the hop-count metric. The missing duplicate list is the
  first suspect (maintainer decision 2026-11-10, [#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)).
  On the anchor cells about 46 % of offered packets expire on TTL at both 1
  and 20 m/s, and under 5 % end at the MAC (`##DROPID##` rows): the loss
  that dominates is looping or wandering data, not the channel.
- **Readings ch. 4 leaves open** that the arm fixed silently: the deposit
  (constant γc or path utility, p. 71 against eq. 4.1); which node may answer
  a RREQ (any known column, or a cell above the floor); data at a dead end.
  Decided for this repository on 2026-11-10 ([#4](https://github.com/swarm-routing/Termite/issues/4#issuecomment-6756868538)): the constant; a
  cell above the floor; send it back on the arrival link (replaced on
  2026-11-24 by [RW03]'s drop, the bounce kept as a default-off option,
  [#6](https://github.com/swarm-routing/Termite/issues/6#issuecomment-7142394274)). The arm took the
  constant, any known column, and a 30 s hold.
- **Scenario deviations** (expected effects in the "scenario" rows of the same
  [table](#differences-from-anthocnets-termite-arm)): an 802.11 MAC instead of
  a perfect one; 20 of the 100 nodes sending instead of all 100; a reply flow instead of a
  per-delivery acknowledgement; speeds not scaled with the 25× field and
  drawn per leg from U(1, S), not fixed, so the anchor's long-run time-averaged
  1–6.34 m/s (an estimate) is 0.04–0.25 m/s on §4.4's scale (§4.4 ran 0–10 m/s, every node
  at one speed); no stationary start; ns-3.42 instead of Opnet. The field
  scaling keeps the neighbour count (about 12.4 against "slightly less than
  thirteen").
- **Pre-registration of record** ([#5](https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757193490), accepted by the maintainer
  on 2026-11-10, [acceptance](https://github.com/swarm-routing/Termite/issues/5#issuecomment-6757485387)): hypotheses H1 arm, H2 scenario and H3 power, with their
  evidence from the committed rows; run S (fixed speeds 25, 50, 125 and
  250 m/s, Termite and AODV, seeds 1..25), run P (the v2.5.0 1 and 20 m/s
  command lines, Termite, seeds 1..30, on `ns3-dev:3.48-optimized`, not pooled
  with the committed ns-3.42 rows), stage 2 only on an S miss; the
  rule is a Welch 95 % CI of highest minus lowest speed on both PDR and
  delivered-data hops, with fixed seed counts. RREQ and RREP path lengths
  are reported for this repository's arm (#6) only.
- **Metric match**: §4.4's goodput counts data packets ([R05] p. 86); the
  anchor's PDR is FlowMonitor's over all 20 flows, reply flows included.
  §4.4's path length is over delivered data, as the anchor's `##ROUTE##` hop
  count is.
- **Power**: §4.4 states no runs per point and no spread, and no number for
  either metric, so the expected effect size has to come from the committed
  v2.5.0 rows (`results/cells/anchor-termite-s{1,5,10,20}-v250c.txt`), not from
  the paper. Done in the pre-registration: at the observed effect both gated
  metrics pass with 80 % probability at about 30 seeds per speed (0.37 at the
  10 seeds v2.5.0 ran).
- **Absolute level**: the arm delivered 42–47 % at every speed, against
  AODV's 67–78 % on the same cells. §4.4 gives no number to compare that with;
  ch. 5's 96 % for γPF at 10 m/s ([R05] p. 108) is a different version on a
  perfect MAC with one flow.
