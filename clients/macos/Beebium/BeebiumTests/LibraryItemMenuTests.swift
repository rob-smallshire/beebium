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
final class LibraryItemMenuTests: XCTestCase {
    private func disc(_ id: String, _ title: String, usable: Bool = true,
                      origin: LibraryOrigin = .builtin) -> LibraryEntry {
        LibraryEntry(id: id, title: title, usable: usable, origin: origin)
    }

    func testUsableDiscsAreSortedByTitle() {
        let discs = [
            disc("welcome-b", "Acorn Welcome Disc 1.22"),
            disc("l3fs", "Level 3 File Server"),
            disc("m5000", "Hybrid Music 5000 System Disc 4"),
        ]
        XCTAssertEqual(
            LibraryItemMenu.visibleItems(from: discs).map(\.id),
            ["welcome-b", "m5000", "l3fs"])
    }

    func testSortIsCaseInsensitive() {
        let discs = [
            disc("b", "beta disc"),
            disc("a", "Alpha disc"),
        ]
        XCTAssertEqual(
            LibraryItemMenu.visibleItems(from: discs).map(\.id),
            ["a", "b"])
    }

    func testUnusableDiscsAreHidden() {
        let discs = [
            disc("usable", "A usable disc", usable: true),
            disc("needs-adfs", "A Master disc", usable: false),
        ]
        XCTAssertEqual(
            LibraryItemMenu.visibleItems(from: discs).map(\.id),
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
            LibraryItemMenu.visibleItems(from: discs).map(\.id),
            ["first", "second"])
    }

    func testEmptyInputGivesEmptyResult() {
        XCTAssertTrue(LibraryItemMenu.visibleItems(from: []).isEmpty)
    }

    func testAllUnusableGivesEmptyResult() {
        // The caller shows "No library discs for this machine" for this case.
        let discs = [
            disc("x", "X", usable: false),
            disc("y", "Y", usable: false),
        ]
        XCTAssertTrue(LibraryItemMenu.visibleItems(from: discs).isEmpty)
    }

    // MARK: - Origin grouping (the preset's own library, #321)

    func testVisibleGroupsSplitsOnOriginEachSortedByTitle() {
        // Preset and built-in each sort by title inside their own group, and the
        // preset group leads; the input order and the cross-group titles do not
        // mix the two.
        let discs = [
            disc("builtin-welcome", "Acorn Welcome Disc 1.22", origin: .builtin),
            disc("preset-zeta", "Zeta preset disc", origin: .preset),
            disc("builtin-l3fs", "Level 3 File Server", origin: .builtin),
            disc("preset-alpha", "Alpha preset disc", origin: .preset),
        ]
        let groups = LibraryItemMenu.visibleGroups(from: discs)
        XCTAssertEqual(groups.preset.map(\.id), ["preset-alpha", "preset-zeta"])
        XCTAssertEqual(groups.builtin.map(\.id), ["builtin-welcome", "builtin-l3fs"])
    }

    func testFlatVisibleItemsPutPresetBeforeBuiltin() {
        // The flat list a plain menu or a test reads is preset-first then
        // built-in, even when a built-in title would sort ahead of a preset one.
        let discs = [
            disc("builtin-a", "Aardvark", origin: .builtin),
            disc("preset-z", "Zulu", origin: .preset),
        ]
        XCTAssertEqual(
            LibraryItemMenu.visibleItems(from: discs).map(\.id),
            ["preset-z", "builtin-a"])
    }

    func testSeparatorOnlyWhenBothGroupsPresent() {
        let both = LibraryItemMenu.visibleGroups(from: [
            disc("p", "P", origin: .preset),
            disc("b", "B", origin: .builtin),
        ])
        XCTAssertTrue(both.hasSeparator)

        let presetOnly = LibraryItemMenu.visibleGroups(from: [
            disc("p", "P", origin: .preset),
        ])
        XCTAssertFalse(presetOnly.hasSeparator)
        XCTAssertFalse(presetOnly.isEmpty)

        let builtinOnly = LibraryItemMenu.visibleGroups(from: [
            disc("b", "B", origin: .builtin),
        ])
        XCTAssertFalse(builtinOnly.hasSeparator)
        XCTAssertFalse(builtinOnly.isEmpty)
    }

    func testUnusableItemsDoNotCountTowardsEitherGroup() {
        // An unusable preset item must not keep the preset group non-empty (and
        // so must not force a separator); the server drops it either way.
        let groups = LibraryItemMenu.visibleGroups(from: [
            disc("p", "P", usable: false, origin: .preset),
            disc("b", "B", usable: true, origin: .builtin),
        ])
        XCTAssertTrue(groups.preset.isEmpty)
        XCTAssertEqual(groups.builtin.map(\.id), ["b"])
        XCTAssertFalse(groups.hasSeparator)
    }

    func testBothEmptyGivesEmptyGroups() {
        XCTAssertTrue(LibraryItemMenu.visibleGroups(from: []).isEmpty)
    }
}

/// Tests for which occupied-row actions a borrowed disc offers.
final class BorrowedItemActionsTests: XCTestCase {
    private let listing = [
        LibraryEntry(id: "welcome", title: "Acorn Welcome Disc", usable: true, writable: true),
        LibraryEntry(id: "readonly-item", title: "A Read-only Disc", usable: true, writable: false),
    ]

    func testBorrowedWritableDiscShowsSaveAndRestore() {
        XCTAssertTrue(BorrowedItemActions.showsSaveAndRestore(
            libraryID: "welcome", in: listing))
    }

    func testBorrowedReadOnlyItemShowsNoActions() {
        XCTAssertFalse(BorrowedItemActions.showsSaveAndRestore(
            libraryID: "readonly-item", in: listing))
    }

    func testFileBackedDiscShowsNoActions() {
        // A file-backed disc has no library id.
        XCTAssertFalse(BorrowedItemActions.showsSaveAndRestore(
            libraryID: "", in: listing))
    }

    func testBorrowedDiscMissingFromTheListingShowsNoActions() {
        // Defensive: offer nothing rather than a writable action on an unknown
        // item; the server refuses a read-only item anyway.
        XCTAssertFalse(BorrowedItemActions.showsSaveAndRestore(
            libraryID: "vanished", in: listing))
    }
}
