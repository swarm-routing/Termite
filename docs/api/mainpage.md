# Termite {#mainpage}

Termite (Roth & Wicker, 2003/2005) as a standalone swarm routing protocol for
MANETs: routing state rides inside data packets (stigmergy), with no control
ants and randomised multipath forwarding.

This is the class documentation of the public API:

- **`core/`**: the simulator-free C++23 algorithm: the packet header and its
  versioned wire format (`termite-packet.h`), the ch. 4 constants
  (`termite-config.h`) and the per-node router (`termite-router.h`). It builds
  on swarm-core's `core/` primitives.
- **`ns3/model`, `ns3/helper`**: the ns-3 contrib module `termite`: the core's
  header as an `ns3::Header`, the routing protocol adapter, and `TermiteHelper`.

How the layers and ports fit together is in the
[architecture](https://github.com/swarm-routing/Termite/blob/main/docs/architecture.md);
every parameter, with its default, unit and source, is in the
[configuration table](https://github.com/swarm-routing/Termite/blob/main/docs/configuration.md).

Install it with the [install guide](https://github.com/swarm-routing/Termite/blob/main/docs/install.md).
The repository's [README](https://github.com/swarm-routing/Termite#readme)
has the project's status and how to cite it; what the implementation follows
from the papers is the
[fidelity sheet](https://github.com/swarm-routing/Termite/blob/main/docs/fidelity.md).
