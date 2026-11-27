# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
#
# termite-grid: a fresh static grid that delivers (hello, seed and route
# discovery; #200, #201); CI's determinism gate runs it (ns3.yml).
build_lib_example(
  NAME termite-grid
  SOURCE_FILES termite-grid.cc
  LIBRARIES_TO_LINK ${libtermite} ${libswarm-core} ${libwifi} ${libmobility} ${libinternet}
)
