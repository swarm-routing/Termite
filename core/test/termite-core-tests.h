// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// Termite's core test functions. Each records its failures in the Checker;
// the runners (run-core-tests.cc, and the ns-3 suite once ns3/ exists)
// report them.
#ifndef TERMITE_CORE_TESTS_H
#define TERMITE_CORE_TESTS_H

#include "termite-test-support.h"

#include <span>

namespace termite::core::test {

void TestPacketRoundtrip(Checker& c);
void TestPacketDecoderFailsClosed(Checker& c);
void TestPacketFuzz(Checker& c);
void TestDepositOnReception(Checker& c);
void TestPromiscuousDepositOnce(Checker& c);
void TestDuplicateListDrops(Checker& c);
void TestForwardingDistribution(Checker& c);
void TestDeadEndDrops(Checker& c);
void TestDeadEndBounce(Checker& c);
void TestBounceIsExempt(Checker& c);
void TestUnknownDestinationQueues(Checker& c);
void TestTtl(Checker& c);
void TestTtlDropReported(Checker& c);
void TestPeriodicDecay(Checker& c);
void TestDecayOnePass(Checker& c);
void TestDeterministicMath(Checker& c);
void TestLinkLost(Checker& c);
void TestBoundedStructures(Checker& c);
void TestDeliveryOnALine(Checker& c);
void TestDeterminism(Checker& c);
void TestRouteRequestOrigination(Checker& c);
void TestRouteRequestWalk(Checker& c);
void TestRouteRequestAnswer(Checker& c);
void TestRouteReplyReleases(Checker& c);
void TestHeldTimeoutAndCap(Checker& c);
void TestStaleTimersCancelled(Checker& c);
void TestDiscoveryEndToEnd(Checker& c);
void TestHelloWhileEmpty(Checker& c);
void TestHelloReply(Checker& c);
void TestReset(Checker& c);
void TestResetInsideCallback(Checker& c);
void TestHelloOverheardReply(Checker& c);
void TestSeedWalk(Checker& c);
void TestHelloSeedGrid(Checker& c);
void TestControlFuzz(Checker& c);
void TestUndeliveredResend(Checker& c);
void TestObserverCallbacks(Checker& c);
void TestObserverRouteChanges(Checker& c);
void TestObserverIsReadOnly(Checker& c);
void TestReportReentry(Checker& c);
void TestReportReentryRandom(Checker& c);

/// The 3 x 3 grid run of test-network.cc with `obs` on every node (may be null).
std::vector<std::string> RunObservedGrid(std::uint64_t seed, swarm::core::IRouterObserver* obs);

struct NamedTest {
    const char* name;
    void (*run)(Checker&);
};

/// Every core test, in a fixed order.
std::span<const NamedTest> AllTests();

}  // namespace termite::core::test

#endif  // TERMITE_CORE_TESTS_H
