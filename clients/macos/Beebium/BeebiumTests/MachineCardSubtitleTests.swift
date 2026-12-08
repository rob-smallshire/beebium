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

/// Issue #337: a saved-machine card's secondary line carries the model name
/// (when the server gives one) and the last-used time. These pin the pure
/// composition; the exact date string is locale-dependent, so only the branch
/// and prefix are asserted.
final class MachineCardSubtitleTests: XCTestCase {

    func testSubtitleCarriesModelNameThenLastUsed() {
        XCTAssertEqual(
            MachineCard.subtitle(modelName: "BBC Master 128", lastUsedText: "Last used today"),
            "BBC Master 128 \u{2022} Last used today")
    }

    func testSubtitleOmitsModelNameWhenAbsent() {
        // An older server gives no model_name: the line is the last-used text
        // alone, with no leading bullet.
        XCTAssertEqual(
            MachineCard.subtitle(modelName: nil, lastUsedText: "Not run yet"),
            "Not run yet")
    }

    func testLastUsedTextNotRunYetWhenNoDate() {
        XCTAssertEqual(MachineCard.lastUsedText(date: nil), "Not run yet")
    }

    func testLastUsedTextNamesTheTimeWhenRun() {
        let text = MachineCard.lastUsedText(date: Date(timeIntervalSince1970: 1_700_000_000))
        XCTAssertTrue(text.hasPrefix("Last used "))
        XCTAssertGreaterThan(text.count, "Last used ".count)
    }
}
