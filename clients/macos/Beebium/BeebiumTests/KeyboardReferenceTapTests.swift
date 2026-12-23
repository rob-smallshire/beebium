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

/// Clicking a keyboard-reference row taps the BBC key it names, with the host
/// modifiers held at the click wrapped around the tap (#288). The ordered steps
/// are a pure function, tested here directly. (The BBC Shift and Ctrl matrix ik
/// numbers are 0x00 and 0x01.)
final class KeyboardReferenceTapTests: XCTestCase {

    private let shiftIk: UInt8 = 0x00
    private let ctrlIk: UInt8 = 0x01

    func testBreakRowProducesABreakTap() {
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: true, matrixIk: nil, shiftHeld: false, ctrlHeld: false),
            [.breakTap])
    }

    func testMatrixRowProducesThatKeysDownThenUp() {
        // .matrixTap carries the key's ik and is executed as down, scan delay, up.
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: false, matrixIk: 0x25, shiftHeld: false, ctrlHeld: false),
            [.matrixTap(0x25)])
    }

    func testShiftHeldWhileClickingBreakGivesShiftBreakShiftUp() {
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: true, matrixIk: nil, shiftHeld: true, ctrlHeld: false),
            [.bbcModifierDown(shiftIk), .breakTap, .bbcModifierUp(shiftIk)])
    }

    func testCtrlHeldWhileClickingBreakGivesCtrlBreak() {
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: true, matrixIk: nil, shiftHeld: false, ctrlHeld: true),
            [.bbcModifierDown(ctrlIk), .breakTap, .bbcModifierUp(ctrlIk)])
    }

    func testBothModifiersWrapInOrderAndReleaseInReverse() {
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: true, matrixIk: nil, shiftHeld: true, ctrlHeld: true),
            [.bbcModifierDown(shiftIk), .bbcModifierDown(ctrlIk), .breakTap,
             .bbcModifierUp(ctrlIk), .bbcModifierUp(shiftIk)])
    }

    func testModifiersWrapAMatrixTapToo() {
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: false, matrixIk: 0x25, shiftHeld: true, ctrlHeld: false),
            [.bbcModifierDown(shiftIk), .matrixTap(0x25), .bbcModifierUp(shiftIk)])
    }

    func testAnUnresolvedMatrixKeyProducesNoStepsEvenWithModifiers() {
        // A row whose key this machine lacks has nothing to tap, and no stray
        // modifier press is left asserted.
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: false, matrixIk: nil, shiftHeld: true, ctrlHeld: true),
            [])
    }

    func testCtrlAlreadyHeldByKeyboardPathLeavesTheClickFromTouchingCtrl() {
        // The display keeps focus, so a physically-held Ctrl is already down on
        // the BBC. A Ctrl-click Break must tap Break with Ctrl still down and
        // never release the Ctrl the user is still holding (R10): no Ctrl up
        // from the click, no redundant Ctrl down.
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: true, matrixIk: nil, shiftHeld: false, ctrlHeld: true,
                bbcShiftAlreadyDown: false, bbcCtrlAlreadyDown: true),
            [.breakTap])
    }

    func testShiftAlreadyHeldLeavesTheClickFromTouchingShift() {
        // Same for a matrix key with a physically-held Shift: tap only.
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: false, matrixIk: 0x25, shiftHeld: true, ctrlHeld: false,
                bbcShiftAlreadyDown: true, bbcCtrlAlreadyDown: false),
            [.matrixTap(0x25)])
    }

    func testTheClickAssertsOnlyTheModifierTheKeyboardPathDoesNotHold() {
        // Ctrl is physically held (already down); the click also wants Shift,
        // which the keyboard path does not hold. Only Shift is asserted and
        // released; Ctrl is left exactly as the keyboard path has it.
        XCTAssertEqual(
            KeyboardClient.referenceKeyTapSteps(
                isBreak: true, matrixIk: nil, shiftHeld: true, ctrlHeld: true,
                bbcShiftAlreadyDown: false, bbcCtrlAlreadyDown: true),
            [.bbcModifierDown(shiftIk), .breakTap, .bbcModifierUp(shiftIk)])
    }
}
