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

/// The deliberate-press hold on the host Break key: a tap shorter than the hold
/// sends nothing, a key held past it asserts Break once and releases on up,
/// auto-repeat is ignored, and a zero hold fires at once (today's behaviour).
/// These pin the pure timing state machine KeyboardClient drives; no test here
/// touches the real keyboard.
final class BreakHoldTests: XCTestCase {

    // MARK: - A tap shorter than the hold sends nothing

    func testDownThenUpInsideTheHoldSendsNothing() {
        var hold = BreakHold(fireImmediately: false)
        XCTAssertEqual(hold.receive(.down), .armHold)
        XCTAssertTrue(hold.isActive)
        // Up before the hold elapses: a fumble, nothing goes to the machine.
        XCTAssertEqual(hold.receive(.up), .nothing)
        XCTAssertFalse(hold.isActive)
        XCTAssertFalse(hold.isAsserted)
    }

    // MARK: - Held past the hold asserts once and releases on up

    func testHeldPastTheHoldAssertsOnceAndReleasesOnUp() {
        var hold = BreakHold(fireImmediately: false)
        XCTAssertEqual(hold.receive(.down), .armHold)
        XCTAssertEqual(hold.receive(.holdElapsed), .assert)
        XCTAssertTrue(hold.isAsserted)
        // A second timer fire (there should not be one) never double-asserts.
        XCTAssertEqual(hold.receive(.holdElapsed), .nothing)
        XCTAssertEqual(hold.receive(.up), .release)
        XCTAssertFalse(hold.isActive)
    }

    // MARK: - Ctrl across the hold gives Ctrl-Break

    func testCtrlHeldAcrossTheHoldStillAssertsBreak() {
        // The hold decides only WHEN Break is asserted; it carries no modifier
        // of its own. Because Break is asserted through the usual path only when
        // the hold elapses, whatever BBC Ctrl/Shift matrix keys are held at that
        // moment are live -- so holding host Ctrl across the hold yields
        // Ctrl-Break, exactly as for an immediate Break. Here we pin that the
        // hold does assert when held past it (the moment Ctrl is sampled live).
        var hold = BreakHold(fireImmediately: false)
        XCTAssertEqual(hold.receive(.down), .armHold)
        XCTAssertEqual(hold.receive(.holdElapsed), .assert)
        XCTAssertTrue(hold.isAsserted)
        XCTAssertEqual(hold.receive(.up), .release)
    }

    // MARK: - Auto-repeat during the hold is ignored

    func testRepeatDuringTheHoldIsIgnored() {
        var hold = BreakHold(fireImmediately: false)
        XCTAssertEqual(hold.receive(.down), .armHold)
        // Auto-repeat key-downs while armed do nothing and do not re-arm.
        XCTAssertEqual(hold.receive(.down), .nothing)
        XCTAssertEqual(hold.receive(.down), .nothing)
        XCTAssertTrue(hold.isActive)
        XCTAssertFalse(hold.isAsserted)
        // The original hold still elapses to a single assert.
        XCTAssertEqual(hold.receive(.holdElapsed), .assert)
        // A repeat after assertion is ignored too.
        XCTAssertEqual(hold.receive(.down), .nothing)
        XCTAssertEqual(hold.receive(.up), .release)
    }

    // MARK: - A zero hold behaves as today

    func testZeroHoldFiresAtOnce() {
        var hold = BreakHold(fireImmediately: true)
        // Down asserts immediately -- no arm, no wait.
        XCTAssertEqual(hold.receive(.down), .assert)
        XCTAssertTrue(hold.isAsserted)
        XCTAssertEqual(hold.receive(.up), .release)
        XCTAssertFalse(hold.isActive)
    }

    func testZeroHoldIgnoresRepeatAndStaleTimer() {
        var hold = BreakHold(fireImmediately: true)
        XCTAssertEqual(hold.receive(.down), .assert)
        // A repeat while asserted, and any stray timer, are ignored.
        XCTAssertEqual(hold.receive(.down), .nothing)
        XCTAssertEqual(hold.receive(.holdElapsed), .nothing)
        XCTAssertEqual(hold.receive(.up), .release)
    }

    // MARK: - Stale events are safe

    func testStaleTimerAfterCancelDoesNothing() {
        var hold = BreakHold(fireImmediately: false)
        XCTAssertEqual(hold.receive(.down), .armHold)
        XCTAssertEqual(hold.receive(.up), .nothing)   // cancels the hold
        // A timer that fires after the key was released (the client cancels it,
        // but belt and braces) asserts nothing.
        XCTAssertEqual(hold.receive(.holdElapsed), .nothing)
        XCTAssertFalse(hold.isActive)
    }
}
