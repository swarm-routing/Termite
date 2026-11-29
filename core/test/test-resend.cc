// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// Next-hop failure (#202): a data packet whose next hop could not be reached
// is resent on another neighbour ([R05] §4.3.4), the failed row removed, the
// resends bounded by the neighbours left, never back on the arrival link.
#include "termite-core-tests.h"

namespace termite::core::test {

void TestUndeliveredResend(Checker& c) {
    // Node 0 knows 9 through each of its neighbours 1, 2 and 3.
    Harness h(0);
    for (NodeAddress n : {1, 2, 3}) {
        h.router.onReceive(dataFrame(n, 0, n, 0, 1));
        h.router.onReceive(dataFrame(9, 0, n, 0, 10 + static_cast<std::uint32_t>(n)));
    }
    const Decision first = h.router.originate(9);
    c.check(first.action == RouteAction::Unicast && first.message, "sent");
    const NodeAddress failed = first.nextHop;
    const PacketKey key = keyOf(*first.message);

    const Decision again = h.router.onUndelivered(*first.message, kInvalidAddress);
    c.check(h.router.neighbors().count(failed) == 0 && !h.router.table().contains(9, failed),
            "the failed neighbour's row is gone");
    c.check(again.action == RouteAction::Unicast && again.nextHop != failed &&
                again.message->ttl == first.message->ttl &&
                again.message->messageId == first.message->messageId &&
                again.message->previousHop == 0 && again.message->nextHop == again.nextHop,
            "resent to another neighbour, same packet, same TTL");
    c.check(h.router.forwarded().nextHopOf(key) == again.nextHop,
            "the duplicate list holds the new next hop");

    // The bound: one resend per neighbour left, then the dead end drops it.
    const Decision third = h.router.onUndelivered(*again.message, kInvalidAddress);
    c.check(third.action == RouteAction::Unicast && third.nextHop != failed &&
                third.nextHop != again.nextHop,
            "the last neighbour");
    const Decision last = h.router.onUndelivered(*third.message, kInvalidAddress);
    c.check(last.action == RouteAction::Drop, "no neighbour left: dropped, not held");
    c.check(h.router.held() == 0 && !h.router.requesting(9), "a resend starts no request");

    // A failed neighbour stays excluded for the packet even when its row
    // comes back (CodeRabbit on #253): with neighbours a and b, the packet
    // fails at a, then at b, and a's row has returned in between.
    Harness back(0);
    for (NodeAddress n : {1, 2}) {
        back.router.onReceive(dataFrame(n, 0, n, 0, 1));
        back.router.onReceive(dataFrame(9, 0, n, 0, 30 + static_cast<std::uint32_t>(n)));
    }
    const Decision out = back.router.originate(9);
    const NodeAddress a = out.nextHop;
    const Decision toB = back.router.onUndelivered(*out.message, kInvalidAddress);
    c.check(toB.action == RouteAction::Unicast && toB.nextHop != a, "resent to b");
    back.router.onReceive(dataFrame(a, 0, a, 0, 2));  // a is heard again: its row returns
    c.check(back.router.table().contains(9, a), "a's row is back");
    c.check(back.router.onUndelivered(*toB.message, kInvalidAddress).action == RouteAction::Drop,
            "failed at b too: not back to a, which failed for this packet");

    // A relay never resends on the link the packet arrived on.
    Harness r(0);
    for (NodeAddress n : {1, 2}) {
        r.router.onReceive(dataFrame(n, 0, n, 0, 1));
        r.router.onReceive(dataFrame(9, 0, n, 0, 20 + static_cast<std::uint32_t>(n)));
    }
    const Decision relayed = r.router.onReceive(dataFrame(5, 9, 1, 0, 77, 20));
    c.check(relayed.action == RouteAction::Unicast && relayed.nextHop == 2, "relayed to 2");
    c.check(r.router.onUndelivered(*relayed.message, 1).action == RouteAction::Drop,
            "only the arrival link left: the dead end drops it");

    // Nothing else is resent.
    PacketHeader control = *first.message;
    control.type = PacketType::RouteRequest;
    c.check(h.router.onUndelivered(control, kInvalidAddress).action == RouteAction::Drop,
            "control is not resent");
    PacketHeader other = *first.message;
    other.previousHop = 4;
    c.check(h.router.onUndelivered(other, kInvalidAddress).action == RouteAction::Drop,
            "a packet this node did not send is not resent");
}

}  // namespace termite::core::test
