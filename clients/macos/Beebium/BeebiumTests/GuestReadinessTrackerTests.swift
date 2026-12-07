// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

import XCTest
@testable import Beebium

/// Issue #232: Caps Lock is synced host -> guest only on the rising edge of the
/// guest's input readiness (TypingStatus.guest_ready), and never between a reset
/// and it. These pin the edge detection that KeyboardClient uses to decide when
/// to tap, and -- with LockSyncPolicy.shouldTapGuest -- that it taps only on
/// disagreement. No test here touches the real keyboard or cursor.
final class GuestReadinessTrackerTests: XCTestCase {

    /// A sync fires exactly on a rising edge reported by the tracker; it then
    /// taps the guest only when host and guest disagree (the client pairs the
    /// edge with LockSyncPolicy). This mirrors KeyboardClient.applyTypingStatus.
    private func syncsOnEdge(hostCapsOn: Bool, guestCapsOn: Bool, rose: Bool) -> Bool {
        guard rose else { return false }
        return LockSyncPolicy.shouldTapGuest(
            hostSynced: true, syncEnabled: true, hostOn: hostCapsOn, guestOn: guestCapsOn)
    }

    // MARK: - No sync before readiness

    func testNoEdgeBeforeReadiness() {
        var tracker = GuestReadinessTracker()
        XCTAssertFalse(tracker.ready, "starts not ready")
        // The stream pushes progress while the guest is still booting
        // (guest_ready false): no edge, no sync, so no tap and no latch read.
        XCTAssertFalse(tracker.update(guestReady: false))
        XCTAssertFalse(tracker.update(guestReady: false))
        XCTAssertFalse(tracker.ready)
    }

    // MARK: - Exactly one sync on the edge, only on disagreement

    func testEdgeOnFirstReadinessTapsWhenHostAndGuestDisagree() {
        var tracker = GuestReadinessTracker()
        // Booting: not ready yet.
        XCTAssertFalse(tracker.update(guestReady: false))
        // The guest asks the MOS for input: the one edge. Host caps OFF, the MOS
        // reset the guest's caps ON -> they disagree -> one tap.
        let rose = tracker.update(guestReady: true)
        XCTAssertTrue(rose)
        XCTAssertTrue(tracker.ready)
        XCTAssertTrue(syncsOnEdge(hostCapsOn: false, guestCapsOn: true, rose: rose))
    }

    func testEdgeDoesNotTapWhenHostAndGuestAgree() {
        var tracker = GuestReadinessTracker()
        let rose = tracker.update(guestReady: true)
        XCTAssertTrue(rose)
        // Host caps OFF and the guest already OFF: the edge fires, but there is
        // nothing to tap.
        XCTAssertFalse(syncsOnEdge(hostCapsOn: false, guestCapsOn: false, rose: rose))
    }

    // MARK: - No sync across a run of ready statuses (e.g. lock-LED churn)

    func testNoFurtherEdgeWhileStayingReady() {
        var tracker = GuestReadinessTracker()
        XCTAssertTrue(tracker.update(guestReady: true), "the edge")
        // The guest's own caps latch changes during use drive a flurry of status
        // pushes, all with guest_ready still true. None is an edge, so none taps:
        // the guest's latch is followed by the display reflection, not fought.
        for _ in 0..<4 {
            XCTAssertFalse(tracker.update(guestReady: true))
        }
        XCTAssertTrue(tracker.ready)
    }

    // MARK: - A reset re-arms the edge: two boots, two syncs

    func testResetLowersReadinessThenRisesAgain() {
        var tracker = GuestReadinessTracker()
        XCTAssertTrue(tracker.update(guestReady: true), "boot edge")

        // A reset (Break / Ctrl-Break / power-on) clears readiness. The status
        // that reports it is not an edge, and lowers readiness so a key held
        // during the new reset is not driven.
        XCTAssertFalse(tracker.update(guestReady: false))
        XCTAssertFalse(tracker.ready)

        // The guest becomes ready again: a fresh edge -> a second sync.
        let rose = tracker.update(guestReady: true)
        XCTAssertTrue(rose, "second edge after the reset")
        XCTAssertTrue(tracker.ready)
    }

    func testStreamDropResetReArmsTheEdge() {
        var tracker = GuestReadinessTracker()
        XCTAssertTrue(tracker.update(guestReady: true))
        // The connection drops (disconnect() calls reset()); a reconnect to an
        // already-ready machine reports guest_ready true first, which is an edge
        // again because the drop re-armed it.
        tracker.reset()
        XCTAssertFalse(tracker.ready)
        XCTAssertTrue(tracker.update(guestReady: true))
    }
}
