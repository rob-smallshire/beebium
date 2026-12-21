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

/// Each Storage-sidebar floppy row must follow its own drive's activity LED, so
/// a `*CAT` of drive 0 does not light drive 1's row (#370). The binding is the
/// pure rule in FloppyActivityIndicator; these pin it at that level.
final class FloppyActivityIndicatorTests: XCTestCase {

    func testNameIsThePerDriveServerName() {
        XCTAssertEqual(FloppyActivityIndicator.name(forDrive: 0), "floppy-0-activity-led")
        XCTAssertEqual(FloppyActivityIndicator.name(forDrive: 1), "floppy-1-activity-led")
    }

    func testDriveZeroActiveDoesNotLightDriveOne() {
        // The server's stream during a drive-0 access: only drive 0's LED is lit.
        let values: [String: UInt32] = ["floppy-0-activity-led": 255, "floppy-1-activity-led": 0]
        XCTAssertTrue(FloppyActivityIndicator.isActive(drive: 0, indicatorValues: values))
        XCTAssertFalse(FloppyActivityIndicator.isActive(drive: 1, indicatorValues: values))
    }

    func testDriveOneActiveDoesNotLightDriveZero() {
        let values: [String: UInt32] = ["floppy-0-activity-led": 0, "floppy-1-activity-led": 255]
        XCTAssertFalse(FloppyActivityIndicator.isActive(drive: 0, indicatorValues: values))
        XCTAssertTrue(FloppyActivityIndicator.isActive(drive: 1, indicatorValues: values))
    }

    func testAnyNonZeroBrightnessIsActive() {
        XCTAssertTrue(FloppyActivityIndicator.isActive(
            drive: 0, indicatorValues: ["floppy-0-activity-led": 1]))
    }

    func testMissingOrZeroLedIsDark() {
        XCTAssertFalse(FloppyActivityIndicator.isActive(drive: 0, indicatorValues: [:]))
        XCTAssertFalse(FloppyActivityIndicator.isActive(
            drive: 0, indicatorValues: ["floppy-0-activity-led": 0]))
    }
}
