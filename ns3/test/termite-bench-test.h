// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// The test case of the harness arm (termite-bench-test.cc), for the module's
// suite. Only where CMakeLists.txt defines TERMITE_ROUTING_BENCH.
#ifndef TERMITE_BENCH_TEST_H
#define TERMITE_BENCH_TEST_H

#include "ns3/test.h"

namespace ns3 {

TestCase* MakeTermiteBenchDropsTestCase();

}  // namespace ns3

#endif  // TERMITE_BENCH_TEST_H
