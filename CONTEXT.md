# CONTEXT.md — orientation and history

Background an agent or a new contributor needs that does not belong in
`AGENTS.md`: domain notes, current state, glossary, open questions. Read the
section a task needs, not the whole file.

## Current state

The released version and what works are in the README's [Status](README.md#status), the plan in [`docs/roadmap.md`](docs/roadmap.md); how the code is laid out is in [`docs/architecture.md`](docs/architecture.md).

Where it comes from: before this repository, Termite existed only as AntHocNet's `termite` comparator arm (GPL-2.0-only, `ns3/baselines/adaptive/`). In AntHocNet v2.5.0 it built, passed the delivery smoke (19.6 %) and **missed its anchor** (the trend points the right way; the CIs span zero), so it shipped as an infeasibility verdict. Its fidelity sheet was written from Roth's 2005 dissertation (chapter 4, Table 4.1; anchor from §4.4); the GLOBECOM 2003 paper and the SIDM 2005 copy were never read (swarm-routing/AntHocNet#587). This repository has since read the GLOBECOM 2003 paper's algorithm section, which gives F, γc and the dead-end rule (#22, 2026-11-24). The SIDM 2005 copy is still unread: #22 reviews [`docs/fidelity.md`](docs/fidelity.md) against it once it is in hand.

## Glossary

Terms as [`docs/fidelity.md`](docs/fidelity.md) uses them, for the ch. 4 version this repository implements; the row named there has the source and the value.

- **Pheromone table**: a node's routing state, entries P(i, d): the pheromone on neighbour i for destination d ([R05] §4.2.1). `core/` keys it (destination, neighbour) on swarm-core's table.
- **Row**: one neighbour's entries, across every known destination. A row whose entries have all decayed to the floor removes the neighbour.
- **Column**: one destination's entries, across every neighbour. A column whose entries have all decayed to the floor is removed, and the destination is unknown again; a neighbour's own column stays until its row has gone too.
- **γc**: the constant a packet deposits (eq. 4.1): a packet from source s arriving from previous hop r adds γc to P(r, s) at every node that receives or overhears it, once per node: a later copy of the same packet (same source and message ID, while the capped deposited-ID record still holds it) deposits nothing. Ch. 4 gives no value; `core/` uses 1, the 2003 paper's nominal value (#6).
- **F**: the pheromone sensitivity, the exponent of eq. 4.3's forwarding draw: F > 1 sharpens the preference for the strongest link, F = 1 only normalises. Ch. 4 gives no value; `core/` uses the 2003 paper's nominal 2 (#6).
- **K**: the pheromone threshold added to every entry in eq. 4.3 before the exponent, so weaker links keep some probability. Nominal value 0.
- **Floor, ceiling**: the bounds of an entry (0.1 and 10000, Table 4.1); no entry decays below the floor or exceeds the ceiling.
- **Decay**: every entry is multiplied by e^(−τ) once per decay period (eq. 4.2; τ = 0.105, period 1 s).
- **Bounce**: what a node does with a data packet whose destination it knows but for which the only neighbour is the arrival link: it sends the packet back on that link. The node that gets it back sets its entry for that destination through the dead-end neighbour to the floor; the return is exempt from the duplicate list. Off by default (`Config::deadEndBounce`): the 2003 paper drops such a packet, and so does `core/` (maintainer decision 2026-11-24, #6).
- **Duplicate list**: the capped list of message IDs a node has forwarded; a copy whose ID is on it is dropped without a table update.
- **Seed**: a control packet that walks at random (TTL 4, every 30 s) to advertise its origin, so destinations stay known.

## Open questions

- What do the papers not yet read (SIDM and others) change in [`docs/fidelity.md`](docs/fidelity.md)? #22 reviews the sheet against them once they are in hand.

Answered: why AntHocNet's arm missed its anchor (pre-registered on #5). Under #5's Amendment 1 the outcome is H3, power; H1, that the arm caused it, is not supported: [`docs/roadmap.md`](docs/roadmap.md) and [`docs/fidelity.md`](docs/fidelity.md#anchor-of-record-run-s).
