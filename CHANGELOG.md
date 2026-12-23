## v0.2.0 (2026-12-23)
### Release status

v0.2.0 is Termite's first gated release: it clears the three gates of org golden rule 6. The fidelity sheet cites a dissertation section, a repo choice or `unknown` for every mechanism and parameter (`docs/fidelity.md`, #4). The per-PR delivery smoke runs in `ns3.yml`. The anchor, run S, reproduces the speed trend of §4.4 of Roth's dissertation at a field and speeds scaled 25 times: PASS (2026-12-09, `docs/fidelity.md` "Anchor of record", #295). That verdict rests on Amendment 1 of the pre-registration (#5). Under the first rule, stage 1 read WRONG-WAY on path length (#59); the amendment judges path length relative to AODV in the same cells, was accepted before run S was dispatched, and does not re-score stage 1. The run on AntHocNet's former arm does not support the hypothesis that the arm caused the v2.5.0 miss (H1, #317). The release ships `core/` (MIT OR GPL-2.0-only, with `core/LICENSE`), the ns-3 contrib module `termite` (`ns3/`, GPL-2.0-only) and `docs/`. The wire format and the `core/` API are not frozen; that is v1.0.0 (#80).


### Feat

- **bench**: read run h1 (anchor-h1-5662a8a) with its scripted reading (#317)
- **bench**: run h1's plan and antHocNet's termite-ahn arm in the cell (#314)
- **ns3**: book termite's own ttl drops as termttl in routing-bench (#309)
- **ns3**: report a drop on termite's own ttl on a ttldrop trace (#306)
- **bench**: score h1 on #6's run under amendment 1 (#298)
- **bench**: record run s under amendment 1, anchor-s-amend1-a554afe (#295)
- **bench**: pre-register run s under amendment 1 on the shared ns-3.49 image (#291)
- **bench**: pre-register run S under #5 amendment 1 (#288)
- **bench**: pre-register the link-change manipulation check (#5, stage 2) (#286)
- **ns3**: every core::Config field an ns-3 attribute, defaults from core::Config{} (#274)
- **core**: deterministicmath on by default (#264)
- **core**: deterministicMath switch for exp and pow, default off (#262)
- **core**: resend a data packet whose next hop has gone (#253)
- **core**: hello and seed packets, and an example that delivers (#250)
- **ns3**: carry route requests and replies in the adapter (#248)
- **core**: route discovery: route requests and replies, held data (#221)
- **core**: pheromone sensitivity F = 2 and γc = 1 from the 2003 paper (#217)
- **core**: drop data at a dead end, as the 2003 paper; the bounce becomes a default-off option (#218)
- **core**: take swarm-core from its vcpkg port (manifest mode) (#167)
- **release**: each release opens the termite-core port pr in swarm-routing/vcpkg-registry (#138)
- **core**: core/ installs as the cmake package termite-core, for its vcpkg port (#136)
- **core**: build core/ at C++23, the standard of the ns-3 release the org supports (#128)
- **core**: consume swarm-core by release: swarm-core.lock, URL + URL_HASH, ns-3 dependencies on tags with a canary on main (#127)
- **bench**: benchmark pipeline: a caller of the reusable cell and the change-test smoke plan (#89)
- **ns3**: report through swarm-core's router observer (#56)
- **ns3**: the termite contrib module on swarm-core: header on data packets, adapter, helper, arm, tests (#37)
- **observer**: report through swarm-core's router observer (#47)

### Fix

- **ci**: campaign-tag hardens the runner, tags with the bot token, checks the ref name (#277)
- **make**: the vcpkg branch of core-test clears a cached SWARM_CORE_DIR (#170)
- **make**: core-test builds each swarm-core source in its own directory (#168)
- **ns3**: carry the termite header after the udp header, so routing-bench counts data as data (#103)
- **bench**: re-pin the termite smoke base to 334b76c (#94)
- **ns3**: build the core's observer tests into the termite test library (#55)

## v0.1.0 (2026-11-11)
### Release status

v0.1.0 is cut before the comparator gates (maintainer decision 2026-11-10). It has **not** cleared the three gates of org golden rule 6 (a fidelity sheet from its source, the per-PR delivery smoke, and an anchor reproducing the source's own trend). The anchor is pending, and so is the ns-3 contrib module `termite`: it is still being written, and an `ns3/` directory in this release's archive, if there is one, is that work in progress as it stood on `main`. No result from this release counts as a benchmark number, and it does not enter the benchmarks suite until a release clears the gates; that gated release is proposed as v0.2.0 (swarm-routing/.github ROADMAP "Releases"). It ships `core/` (MIT OR GPL-2.0-only, with `core/LICENSE`) and `docs/` (plus `ns3/` if it exists), as they stand on `main` at the release commit.


### Feat

- **core**: the ch. 4 data path on swarm-core: deposit, duplicate list, eq. 4.3, dead-end bounce, decay (#28)
