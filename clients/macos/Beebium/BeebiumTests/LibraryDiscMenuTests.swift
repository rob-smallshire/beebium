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

/// Tests for the pure rules behind the Library submenu: unusable items hidden,
/// the rest sorted by title, and an empty result when nothing is usable.
final class LibraryDiscMenuTests: XCTestCase {
    private func disc(_ id: String, _ title: String, usable: Bool = true) -> LibraryDisc {
        LibraryDisc(id: id, title: title, usable: usable)
    }

    func testUsableDiscsAreSortedByTitle() {
        let discs = [
            disc("welcome-b", "Acorn Welcome Disc 1.22"),
            disc("l3fs", "Level 3 File Server"),
            disc("m5000", "Hybrid Music 5000 System Disc 4"),
        ]
        XCTAssertEqual(
            LibraryDiscMenu.visibleDiscs(from: discs).map(\.id),
            ["welcome-b", "m5000", "l3fs"])
    }

    func testSortIsCaseInsensitive() {
        let discs = [
            disc("b", "beta disc"),
            disc("a", "Alpha disc"),
        ]
        XCTAssertEqual(
            LibraryDiscMenu.visibleDiscs(from: discs).map(\.id),
            ["a", "b"])
    }

    func testUnusableDiscsAreHidden() {
        let discs = [
            disc("usable", "A usable disc", usable: true),
            disc("needs-adfs", "A Master disc", usable: false),
        ]
        XCTAssertEqual(
            LibraryDiscMenu.visibleDiscs(from: discs).map(\.id),
            ["usable"])
    }

    func testEqualTitlesBreakTiesById() {
        // Deterministic order even when two items share a title, so the menu
        // does not reshuffle between listings.
        let discs = [
            disc("second", "Same Title"),
            disc("first", "Same Title"),
        ]
        XCTAssertEqual(
            LibraryDiscMenu.visibleDiscs(from: discs).map(\.id),
            ["first", "second"])
    }

    func testEmptyInputGivesEmptyResult() {
        XCTAssertTrue(LibraryDiscMenu.visibleDiscs(from: []).isEmpty)
    }

    func testAllUnusableGivesEmptyResult() {
        // The caller shows "No library discs for this machine" for this case.
        let discs = [
            disc("x", "X", usable: false),
            disc("y", "Y", usable: false),
        ]
        XCTAssertTrue(LibraryDiscMenu.visibleDiscs(from: discs).isEmpty)
    }
}

/// Tests for which occupied-row actions a borrowed disc offers.
final class BorrowedDiscActionsTests: XCTestCase {
    private let listing = [
        LibraryDisc(id: "welcome", title: "Acorn Welcome Disc", usable: true, writable: true),
        LibraryDisc(id: "readonly-item", title: "A Read-only Disc", usable: true, writable: false),
    ]

    func testBorrowedWritableDiscShowsSaveAndRestore() {
        XCTAssertTrue(BorrowedDiscActions.showsSaveAndRestore(
            libraryID: "welcome", in: listing))
    }

    func testBorrowedReadOnlyItemShowsNoActions() {
        XCTAssertFalse(BorrowedDiscActions.showsSaveAndRestore(
            libraryID: "readonly-item", in: listing))
    }

    func testFileBackedDiscShowsNoActions() {
        // A file-backed disc has no library id.
        XCTAssertFalse(BorrowedDiscActions.showsSaveAndRestore(
            libraryID: "", in: listing))
    }

    func testBorrowedDiscMissingFromTheListingShowsNoActions() {
        // Defensive: offer nothing rather than a writable action on an unknown
        // item; the server refuses a read-only item anyway.
        XCTAssertFalse(BorrowedDiscActions.showsSaveAndRestore(
            libraryID: "vanished", in: listing))
    }
}
