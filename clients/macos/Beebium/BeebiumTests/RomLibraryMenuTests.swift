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

/// Tests for the pure rules behind the configurator's library ROM pickers (spec
/// 5.10): the socket split (MOS versus sideways), the set-offering rule, and the
/// classification of a bank's image as a set part.
final class RomLibraryMenuTests: XCTestCase {
    private func rom(_ id: String, _ title: String, socket: String,
                     usable: Bool = true, couldFit: Bool = false, reason: String = "",
                     parts: Int = 0, origin: LibraryOrigin = .builtin) -> LibraryEntry {
        LibraryEntry(id: id, title: title, usable: usable, reason: reason,
                     couldFit: couldFit, socket: socket, parts: parts, origin: origin)
    }

    // MARK: - MOS picker

    func testMosItemsAreTheUsableMosSocketItemsByTitle() {
        let items = [
            rom("acorn-mos_3_50", "Acorn MOS 3.50", socket: "mos"),
            rom("acorn-mos_3_20", "Acorn MOS 3.20", socket: "mos"),
            rom("acorn-dfs_2_45", "Acorn DFS 2.45", socket: "sideways"),
            rom("acorn-mos_hidden", "Acorn MOS (other machine)", socket: "mos", usable: false),
        ]
        XCTAssertEqual(
            RomLibraryMenu.mosItems(from: items).map(\.id),
            ["acorn-mos_3_20", "acorn-mos_3_50"])
    }

    func testMosItemsEmptyWhenNoneUsable() {
        let items = [rom("acorn-dfs_2_45", "Acorn DFS 2.45", socket: "sideways")]
        XCTAssertTrue(RomLibraryMenu.mosItems(from: items).isEmpty)
    }

    // MARK: - Sideways picker

    func testSidewaysItemsAreTheUsableSidewaysSocketItemsByTitle() {
        let items = [
            rom("acorn-dfs_2_45", "Acorn DFS 2.45", socket: "sideways"),
            rom("acornsoft-bcpl_7_0", "Acornsoft BCPL 7.0", socket: "sideways"),
            rom("acorn-mos_1_20", "Acorn MOS 1.20", socket: "mos"),
            rom("hidden", "Hidden ROM", socket: "sideways", usable: false),
        ]
        // Sorted by title: "Acorn DFS 2.45" precedes "Acornsoft BCPL 7.0"
        // (the space after "Acorn" sorts before the "s" of "Acornsoft").
        XCTAssertEqual(
            RomLibraryMenu.sidewaysItems(from: items).map(\.id),
            ["acorn-dfs_2_45", "acornsoft-bcpl_7_0"])
    }

    func testASetIsOfferedLikeAnyUsableRom() {
        let items = [
            rom("single", "A single ROM", socket: "sideways", parts: 0),
            rom("acornsoft-logo_1_0e", "Acornsoft Logo 1.0e", socket: "sideways", parts: 2),
            rom("big-set", "A three-ROM set", socket: "sideways", parts: 3),
        ]
        // The client no longer gates a set on the free banks below: usability is
        // the server's verdict, which already counts the draft's free sockets, so
        // a usable set is offered whatever its part count.
        XCTAssertEqual(
            Set(RomLibraryMenu.sidewaysItems(from: items).map(\.id)),
            ["single", "acornsoft-logo_1_0e", "big-set"])
    }

    func testAnUnusableSetIsStillWithheld() {
        let items = [
            rom("single", "A single ROM", socket: "sideways", parts: 0),
            rom("acornsoft-logo_1_0e", "Acornsoft Logo 1.0e", socket: "sideways",
                usable: false, parts: 2),
        ]
        // The server withholds a set with no room by marking it unusable; the
        // client drops unusable items as ever.
        XCTAssertEqual(
            RomLibraryMenu.sidewaysItems(from: items).map(\.id), ["single"])
    }

    // MARK: - Withheld "could fit" items (#330, spec 5.10)

    func testSidewaysWithheldAreTheUnusableCouldFitItemsByTitleWithReason() {
        let items = [
            rom("usable-dfs", "Acorn DFS 2.45", socket: "sideways"),
            rom("hibasic", "Hi-BASIC 3", socket: "sideways", usable: false, couldFit: true,
                reason: "Needs a 6502 second processor fitted."),
            rom("ample", "Hybrid AMPLE 1.00", socket: "sideways", usable: false, couldFit: true,
                reason: "Needs the Hybrid Music 5000 fitted."),
            // Model can never take it: not usable, not could_fit -> never counted.
            rom("other-model", "Another model's ROM", socket: "sideways", usable: false,
                couldFit: false, reason: "Not for this model."),
            // Wrong socket, even though could_fit.
            rom("mos-cf", "A MOS that could fit", socket: "mos", usable: false, couldFit: true,
                reason: "Needs a different machine."),
        ]
        let withheld = RomLibraryMenu.sidewaysWithheld(from: items)
        XCTAssertEqual(withheld.map(\.id), ["hibasic", "ample"])   // by title
        XCTAssertEqual(withheld.map(\.reason),
                       ["Needs a 6502 second processor fitted.",
                        "Needs the Hybrid Music 5000 fitted."])
    }

    func testMosWithheldAreTheUnusableCouldFitMosItems() {
        let items = [
            rom("usable-mos", "Acorn MOS 3.20", socket: "mos"),
            rom("cf-mos", "A later MOS", socket: "mos", usable: false, couldFit: true,
                reason: "Needs a Master."),
            rom("sideways-cf", "A sideways that could fit", socket: "sideways",
                usable: false, couldFit: true, reason: "Needs a coprocessor."),
        ]
        XCTAssertEqual(RomLibraryMenu.mosWithheld(from: items).map(\.id), ["cf-mos"])
    }

    func testWithheldIsEmptyWhenNothingCouldFit() {
        let items = [
            rom("usable", "A usable ROM", socket: "sideways"),
            rom("excluded", "An excluded ROM", socket: "sideways", usable: false, couldFit: false),
        ]
        XCTAssertTrue(RomLibraryMenu.sidewaysWithheld(from: items).isEmpty)
        XCTAssertTrue(RomLibraryMenu.mosWithheld(from: items).isEmpty)
    }

    func testAUsableItemIsNeverWithheldEvenIfCouldFitIsSetWrong() {
        // could_fit is false for a usable item; the filter also guards usable.
        let items = [rom("u", "Usable", socket: "sideways", usable: true, couldFit: true)]
        XCTAssertTrue(RomLibraryMenu.sidewaysWithheld(from: items).isEmpty)
    }

    func testWithheldLineLabelCountsTheItems() {
        XCTAssertEqual(LibraryItemMenu.withheldLineLabel(count: 3),
                       "3 more need hardware not yet fitted...")
    }

    func testWithheldLineLabelIsSingularForOne() {
        // Matches the Linux client: "1 more needs ...", "N more need ..." (#330).
        XCTAssertEqual(LibraryItemMenu.withheldLineLabel(count: 1),
                       "1 more needs hardware not yet fitted...")
    }

    // MARK: - Set bank placement (part 1 here, later parts nearest free)

    func testBanksForSetPutsPartTwoInTheLowerNeighbourByPreference() {
        // The spec scenario: a B+ set chosen at slot 11 with slot 10 free puts
        // part 1 in 11 and part 2 in 10.
        XCTAssertEqual(
            RomLibraryMenu.banksForSet(partCount: 2, startBank: 11,
                                       freeBanks: [10, 9, 8]),
            [11, 10])
    }

    func testBanksForSetGoesAboveFromSlotZero() {
        // Slot 0 has no bank below, so part 2 goes to the nearest free above.
        XCTAssertEqual(
            RomLibraryMenu.banksForSet(partCount: 2, startBank: 0, freeBanks: [1, 2]),
            [0, 1])
    }

    func testBanksForSetSkipsATakenLowerNeighbour() {
        // Bank 9 is taken (not free), so part 2 skips to the next free below, 8.
        XCTAssertEqual(
            RomLibraryMenu.banksForSet(partCount: 2, startBank: 10, freeBanks: [8, 7]),
            [10, 8])
    }

    func testBanksForSetGoesAboveWhenNothingIsFreeBelow() {
        // Nothing free below the start bank, so part 2 goes above.
        XCTAssertEqual(
            RomLibraryMenu.banksForSet(partCount: 2, startBank: 5, freeBanks: [6, 7]),
            [5, 6])
    }

    func testBanksForSetExhaustsBelowBeforeAbove() {
        // A three-part set fills the start bank, then the nearest below, then
        // above only once nothing is free below.
        XCTAssertEqual(
            RomLibraryMenu.banksForSet(partCount: 3, startBank: 6, freeBanks: [5, 8, 9]),
            [6, 5, 8])
    }

    func testBanksForSetIsNilWithTooFewFreeBanks() {
        XCTAssertNil(
            RomLibraryMenu.banksForSet(partCount: 2, startBank: 3, freeBanks: []))
    }

    // MARK: - Origin grouping (the preset's own library, #321)

    func testMosGroupsSplitPresetBeforeBuiltinEachByTitle() {
        let items = [
            rom("builtin-3_20", "Acorn MOS 3.20", socket: "mos", origin: .builtin),
            rom("preset-custom", "Custom MOS", socket: "mos", origin: .preset),
            rom("builtin-3_50", "Acorn MOS 3.50", socket: "mos", origin: .builtin),
            rom("acorn-dfs_2_45", "Acorn DFS 2.45", socket: "sideways", origin: .preset),
        ]
        let groups = RomLibraryMenu.mosGroups(from: items)
        XCTAssertEqual(groups.preset.map(\.id), ["preset-custom"])
        XCTAssertEqual(groups.builtin.map(\.id), ["builtin-3_20", "builtin-3_50"])
        XCTAssertTrue(groups.hasSeparator)
        // The flat list stays preset-first then built-in.
        XCTAssertEqual(RomLibraryMenu.mosItems(from: items).map(\.id),
                       ["preset-custom", "builtin-3_20", "builtin-3_50"])
    }

    func testSidewaysGroupsSplitPresetBeforeBuiltinWithSetsAmongThem() {
        let items = [
            rom("builtin-dfs", "Acorn DFS 2.45", socket: "sideways", origin: .builtin),
            rom("preset-logo", "Acornsoft Logo 1.0e", socket: "sideways",
                parts: 2, origin: .preset),
            rom("preset-forth", "Acornsoft Forth 1.03", socket: "sideways", origin: .preset),
        ]
        // A set sits in its group like any other usable ROM, ordered by title.
        let groups = RomLibraryMenu.sidewaysGroups(from: items)
        XCTAssertEqual(groups.preset.map(\.id), ["preset-forth", "preset-logo"])
        XCTAssertEqual(groups.builtin.map(\.id), ["builtin-dfs"])
        XCTAssertTrue(groups.hasSeparator)
    }

    func testSidewaysGroupsNoSeparatorWhenOnlyBuiltin() {
        let items = [
            rom("builtin-dfs", "Acorn DFS 2.45", socket: "sideways", origin: .builtin),
            rom("builtin-bcpl", "Acornsoft BCPL 7.0", socket: "sideways", origin: .builtin),
        ]
        let groups = RomLibraryMenu.sidewaysGroups(from: items)
        XCTAssertTrue(groups.preset.isEmpty)
        XCTAssertFalse(groups.hasSeparator)
        XCTAssertEqual(groups.builtin.map(\.id), ["builtin-dfs", "builtin-bcpl"])
    }

    // MARK: - Set part classification

    private var listing: [LibraryEntry] {
        [
            rom("acornsoft-logo_1_0e", "Acornsoft Logo 1.0e", socket: "sideways", parts: 2),
            rom("acorn-dfs_2_45", "Acorn DFS 2.45", socket: "sideways", parts: 0),
        ]
    }

    func testAResolvedPartFileClassifiesByPartNumber() {
        let part1 = RomLibraryMenu.setPart(ofImage: "acornsoft-logo_1_0e.1.rom", in: listing)
        XCTAssertEqual(part1, RomSetPart(setID: "acornsoft-logo_1_0e",
                                         setTitle: "Acornsoft Logo 1.0e",
                                         partNumber: 1, totalParts: 2))
        let part2 = RomLibraryMenu.setPart(ofImage: "acornsoft-logo_1_0e.2.rom", in: listing)
        XCTAssertEqual(part2?.partNumber, 2)
    }

    func testABareSetIdClassifiesAsPartOne() {
        let part = RomLibraryMenu.setPart(ofImage: "acornsoft-logo_1_0e", in: listing)
        XCTAssertEqual(part?.partNumber, 1)
        XCTAssertEqual(part?.setID, "acornsoft-logo_1_0e")
    }

    func testASingleRomIsNotASetPart() {
        XCTAssertNil(RomLibraryMenu.setPart(ofImage: "acorn-dfs_2_45", in: listing))
        XCTAssertNil(RomLibraryMenu.setPart(ofImage: "acorn-dfs_2_45.rom", in: listing))
    }

    func testAPathIsNotASetPart() {
        // A browsed file named like a part is still a file, not a library set.
        XCTAssertNil(RomLibraryMenu.setPart(
            ofImage: "/Users/me/acornsoft-logo_1_0e.1.rom", in: listing))
    }

    func testAPartNumberBeyondTheSetIsNotASetPart() {
        XCTAssertNil(RomLibraryMenu.setPart(ofImage: "acornsoft-logo_1_0e.3.rom", in: listing))
    }

    // MARK: - Part filenames

    func testSplitPartFilename() {
        guard let (stem, part) = RomLibraryMenu.splitPartFilename("acornsoft-logo_1_0e.2.rom") else {
            return XCTFail("expected a split")
        }
        XCTAssertEqual(stem, "acornsoft-logo_1_0e")
        XCTAssertEqual(part, 2)
    }

    func testSplitPartFilenameRejectsAnOrdinaryRomFile() {
        // An ordinary ROM's version uses underscores, so there is no inner dot.
        XCTAssertNil(RomLibraryMenu.splitPartFilename("acorn-dfs_2_45.rom"))
        XCTAssertNil(RomLibraryMenu.splitPartFilename("acorn-dfs_2_45"))
        XCTAssertNil(RomLibraryMenu.splitPartFilename("acornsoft-logo_1_0e.x.rom"))
    }

    func testPartImagesForASet() {
        let set = rom("acornsoft-logo_1_0e", "Acornsoft Logo 1.0e", socket: "sideways", parts: 2)
        XCTAssertEqual(RomLibraryMenu.partImages(forSet: set),
                       ["acornsoft-logo_1_0e.1.rom", "acornsoft-logo_1_0e.2.rom"])
    }

    // MARK: - Id lookup

    func testItemForID() {
        XCTAssertEqual(RomLibraryMenu.item(forID: "acorn-dfs_2_45", in: listing)?.title,
                       "Acorn DFS 2.45")
        XCTAssertNil(RomLibraryMenu.item(forID: "not-here", in: listing))
    }
}

/// Tests for `MachineDraft.withSidewaysSlotEmptied`, which frees one bank so an
/// occupied slot's Library can be listed as "replace what is here" (spec 5.10).
final class MachineDraftSidewaysEmptyingTests: XCTestCase {
    func testRemovesOnlyTheNamedSlotsEntry() {
        var draft = MachineDraft(model: "model-b")
        draft.sidewaysBank = MachineDraft.SidewaysBank(slots: [
            MachineDraft.SidewaysSlot(slot: 15, type: "rom", imageUri: "bbc-basic_2.rom"),
            MachineDraft.SidewaysSlot(slot: 14, type: "rom", imageUri: "acorn-dfs_2_45.rom"),
        ])
        let emptied = draft.withSidewaysSlotEmptied(14)
        XCTAssertEqual(emptied.sidewaysBank?.slots.map(\.slot), [15])
        XCTAssertEqual(emptied.sidewaysBank?.slots.first?.imageUri, "bbc-basic_2.rom")
        // The original is unchanged.
        XCTAssertEqual(draft.sidewaysBank?.slots.count, 2)
    }

    func testLeavesADraftWithoutThatSlotUntouched() {
        var draft = MachineDraft(model: "model-b")
        draft.sidewaysBank = MachineDraft.SidewaysBank(slots: [
            MachineDraft.SidewaysSlot(slot: 15, type: "rom", imageUri: "bbc-basic_2.rom"),
        ])
        XCTAssertEqual(draft.withSidewaysSlotEmptied(14).sidewaysBank?.slots.map(\.slot), [15])
    }
}

/// Pinned-sample tests for `CoreCLI.decodeLibraryRoms`, the seam that turns
/// `list-library rom --format jsonl` into the picker's entries, without running
/// a server.
final class LibraryRomListingDecodeTests: XCTestCase {
    func testDecodesSocketPartsAndDescription() {
        let jsonl = """
        {"id":"acorn-mos_1_20","title":"Acorn MOS 1.20","kind":"rom","usable":true,"reason":"","writable":false,"socket":"mos","parts":0,"description":"The Model B operating system.","publisher":"Acorn","version":"1.20"}
        {"id":"acornsoft-logo_1_0e","title":"Acornsoft Logo 1.0e","kind":"rom","usable":true,"reason":"","writable":false,"socket":"sideways","parts":2,"description":"Logo, in two ROMs.","publisher":"Acornsoft","version":"1.0e"}
        {"id":"acorn-adfs_1_30","title":"Acorn ADFS 1.30","kind":"rom","usable":false,"reason":"Needs the WD1770 disc controller; this machine has none.","writable":false,"socket":"sideways","parts":0,"description":"","publisher":"Acorn","version":"1.30"}
        """
        let entries = CoreCLI.decodeLibraryRoms(jsonl)
        XCTAssertEqual(entries.map(\.id),
                       ["acorn-mos_1_20", "acornsoft-logo_1_0e", "acorn-adfs_1_30"])
        XCTAssertEqual(entries[0].socket, "mos")
        XCTAssertEqual(entries[0].parts, 0)
        XCTAssertEqual(entries[0].description, "The Model B operating system.")
        XCTAssertEqual(entries[1].socket, "sideways")
        XCTAssertEqual(entries[1].parts, 2)
        XCTAssertFalse(entries[2].usable)
    }

    func testSkipsBlankAndUndecodableLines() {
        let jsonl = """
        {"id":"a","title":"A","kind":"rom","usable":true,"reason":"","writable":false,"socket":"sideways","parts":0}

        not json
        {"id":"b","title":"B","kind":"rom","usable":true,"reason":"","writable":false,"socket":"mos","parts":0}
        """
        XCTAssertEqual(CoreCLI.decodeLibraryRoms(jsonl).map(\.id), ["a", "b"])
    }

    func testDecodesAnOlderServersRowsWithoutTheNewFields() {
        // socket, parts, description and origin are optional, so a server that
        // predates them still yields a usable entry (the pickers simply split on
        // empty sockets, offering nothing, which is correct against such a
        // server). A missing origin reads as .builtin.
        let jsonl = """
        {"id":"a","title":"A","kind":"rom","usable":true,"reason":"","writable":false}
        """
        let entries = CoreCLI.decodeLibraryRoms(jsonl)
        XCTAssertEqual(entries.count, 1)
        XCTAssertEqual(entries[0].socket, "")
        XCTAssertEqual(entries[0].parts, 0)
        XCTAssertEqual(entries[0].description, "")
        XCTAssertEqual(entries[0].origin, .builtin)
    }

    func testDecodesReasonAndCouldFit() {
        let jsonl = """
        {"id":"hibasic","title":"Hi-BASIC 3","kind":"rom","usable":false,"reason":"Needs a 6502 second processor fitted.","could_fit":true,"writable":false,"socket":"sideways","parts":0}
        {"id":"dfs","title":"Acorn DFS 2.45","kind":"rom","usable":true,"reason":"","could_fit":false,"writable":false,"socket":"sideways","parts":0}
        """
        let entries = CoreCLI.decodeLibraryRoms(jsonl)
        XCTAssertEqual(entries[0].reason, "Needs a 6502 second processor fitted.")
        XCTAssertTrue(entries[0].couldFit)
        XCTAssertFalse(entries[0].usable)
        XCTAssertEqual(entries[1].reason, "")
        XCTAssertFalse(entries[1].couldFit)
    }

    func testCouldFitDefaultsFalseOnAnOlderServerRow() {
        // A server that predates could_fit carries no such field; the entry reads
        // false, so no "N more need hardware" line appears against it.
        let jsonl = """
        {"id":"a","title":"A","kind":"rom","usable":false,"reason":"Nope.","writable":false,"socket":"sideways","parts":0}
        """
        let entries = CoreCLI.decodeLibraryRoms(jsonl)
        XCTAssertEqual(entries.count, 1)
        XCTAssertFalse(entries[0].couldFit)
        XCTAssertEqual(entries[0].reason, "Nope.")
    }

    func testDecodesOrigin() {
        // "preset" rows read as .preset; "builtin" and anything else as .builtin.
        let jsonl = """
        {"id":"p","title":"P","kind":"rom","usable":true,"reason":"","writable":false,"socket":"sideways","parts":0,"origin":"preset"}
        {"id":"b","title":"B","kind":"rom","usable":true,"reason":"","writable":false,"socket":"sideways","parts":0,"origin":"builtin"}
        """
        let entries = CoreCLI.decodeLibraryRoms(jsonl)
        XCTAssertEqual(entries.map(\.origin), [.preset, .builtin])
    }
}
