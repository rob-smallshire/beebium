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

import Foundation
import XCTest
@testable import Beebium

/// Real-server integration test for the #321 configurator ROM pickers (spec
/// 5.10): the macOS client lists the server's ROM library for a draft through
/// the same CLI path the New Machine dialog uses (`CoreCLI.listLibraryRoms` over
/// `list-library rom --format jsonl --preset`), and the picker's pure rules
/// split it into the MOS and sideways menus the way the configurator shows them.
/// It runs the real server subcommand, not the GUI, so it is not GUI automation.
///
/// Skipped unless BEEBIUM_LIBRARY_INTEGRATION=1 (note the TEST_RUNNER_ prefix,
/// which Xcode strips before the host process sees it):
///   TEST_RUNNER_BEEBIUM_LIBRARY_INTEGRATION=1 xcodebuild test -scheme Beebium \
///     -configuration Debug -destination 'platform=macOS' \
///     -only-testing:BeebiumTests/LibraryRomPickerIntegrationTests
@MainActor
final class LibraryRomPickerIntegrationTests: XCTestCase {

    /// List the ROM library for a bare draft of `model`, through the client's own
    /// CLI wrapper, against the server `serverName` and the repository's ROMs.
    private func listRoms(model: String, serverName: String) async throws -> [LibraryEntry] {
        try await listRoms(MachineDraft(model: model), serverName: serverName)
    }

    /// List the ROM library for `draft` through the client's own CLI wrapper.
    private func listRoms(_ draft: MachineDraft, serverName: String) async throws -> [LibraryEntry] {
        guard ProcessInfo.processInfo.environment["BEEBIUM_LIBRARY_INTEGRATION"] == "1" else {
            throw XCTSkip("set BEEBIUM_LIBRARY_INTEGRATION=1 to run the #321 ROM picker test")
        }
        guard let serverPath = Self.findServer(serverName) else {
            throw XCTSkip("\(serverName) executable not found")
        }
        let romDirpath = Self.repoRoot(from: serverPath).appendingPathComponent("roms").path
        guard FileManager.default.fileExists(atPath: romDirpath) else {
            throw XCTSkip("the repository roms directory was not found")
        }
        let url = try PresetManager.writeTemporaryPreset(draft)
        defer { try? FileManager.default.removeItem(at: url) }
        let cli = CoreCLI()
        guard let entries = await cli.listLibraryRoms(
            presetPath: url.path, executablePath: serverPath, romDirpath: romDirpath) else {
            XCTFail("list-library rom did not run")
            return []
        }
        return entries
    }

    /// A Model B offers the ROM sets (Logo, ISO Pascal) and the languages in its
    /// sideways menu; choosing a set yields the part files that classify back to
    /// it, so both banks read as the set.
    func testModelBSidewaysMenuOffersSetsAndLanguages() async throws {
        let entries = try await listRoms(model: "model-b", serverName: "beebium-model-b")

        // A usable set is offered; the server's verdict already weighs the room.
        let sideways = RomLibraryMenu.sidewaysItems(from: entries)
        let ids = Set(sideways.map(\.id))
        XCTAssertTrue(ids.contains("acornsoft-logo_1_0e"), "Logo should be offered")
        XCTAssertTrue(ids.contains("acornsoft-iso-pascal_1_10"), "ISO Pascal should be offered")
        XCTAssertTrue(ids.contains("acornsoft-forth_1_03"), "a language should be offered")

        // BASIC is never offered (presets fit it), and the menu only lists usable
        // items, so a DFS (which needs a controller this draft lacks) is absent.
        XCTAssertFalse(ids.contains("acorn-dfs_2_45"), "a DFS needs a controller, so it is hidden")

        // A set chosen at a bank writes its parts as <id>.n.rom, which classify
        // back to the set across the banks it fills.
        guard let logo = sideways.first(where: { $0.id == "acornsoft-logo_1_0e" }) else {
            return XCTFail("Logo missing")
        }
        let images = RomLibraryMenu.partImages(forSet: logo)
        XCTAssertEqual(images, ["acornsoft-logo_1_0e.1.rom", "acornsoft-logo_1_0e.2.rom"])
        XCTAssertEqual(RomLibraryMenu.setPart(ofImage: images[0], in: entries)?.partNumber, 1)
        XCTAssertEqual(RomLibraryMenu.setPart(ofImage: images[1], in: entries)?.partNumber, 2)

        // The set's two parts land part 1 at the chosen bank and part 2 in the
        // nearest free bank below (the server's own preference), on a machine
        // whose banks are all free.
        XCTAssertEqual(
            RomLibraryMenu.banksForSet(partCount: images.count, startBank: 15,
                                       freeBanks: [0, 1, 2, 3, 14]),
            [15, 14])
    }

    /// A Master 128 (default MOS 3.20) offers only the MOS it does not already
    /// have in its MOS picker: 3.50, not the fitted 3.20, and not the B / B+ MOSes.
    func testMasterMosPickerOffersOnlyTheUnfittedMos() async throws {
        let entries = try await listRoms(model: "master-128", serverName: "beebium-master-128")
        let mos = RomLibraryMenu.mosItems(from: entries)
        XCTAssertEqual(mos.map(\.id), ["acorn-mos_3_50"],
                       "the fitted 3.20 is 'Already fitted' and hidden; the B/B+ MOSes are not offered")
        // The fitted MOS is still in the raw listing, just not usable.
        XCTAssertEqual(entries.first { $0.id == "acorn-mos_3_20" }?.usable, false)
    }

    /// An occupied slot's Library is listed for the draft with that slot emptied,
    /// so it offers the ROMs that would replace what is there. With a DFS fitted,
    /// the draft's own listing hides the other DFSes ("this machine already has a
    /// DFS"); emptying that slot offers them again.
    func testOccupiedSlotListsWithThatSlotEmptied() async throws {
        // A Model B with a WD1770 and a DFS fitted at bank 14.
        var fitted = MachineDraft(model: "model-b")
        fitted.storage = MachineDraft.Storage(fdcSocket: .init(id: "acorn-1770"))
        fitted.sidewaysBank = MachineDraft.SidewaysBank(slots: [
            MachineDraft.SidewaysSlot(slot: 14, type: "rom", imageUri: "acorn-dfs_2_45"),
        ])

        let asFitted = try await listRoms(fitted, serverName: "beebium-model-b")
        let otherDfsFitted = asFitted.first { $0.id == "acorn-dfs_2_24" }
        XCTAssertEqual(otherDfsFitted?.usable, false,
                       "with a DFS fitted the draft's own listing hides another DFS")

        // The occupied slot's listing is for the draft with that slot emptied.
        let asReplacing = try await listRoms(fitted.withSidewaysSlotEmptied(14),
                                             serverName: "beebium-model-b")
        let otherDfsReplacing = asReplacing.first { $0.id == "acorn-dfs_2_24" }
        XCTAssertEqual(otherDfsReplacing?.usable, true,
                       "emptying the slot offers the DFSes that would replace it")
        XCTAssertTrue(RomLibraryMenu.sidewaysItems(from: asReplacing)
            .contains { $0.id == "acorn-dfs_2_24" })
    }

    /// The #330 coprocessor case: on a bare Model B both Hi-BASICs are withheld
    /// (`could_fit`, for want of a 6502 second processor), counted on the "N more
    /// need hardware not yet fitted..." line but not offered; fitting the 65C02
    /// coprocessor makes them usable and drops them from the withheld list, since
    /// the listing is re-fetched for the changed draft. The expected counts are
    /// the brief's hand-check numbers (14 withheld bare, 12 with the coprocessor).
    func testFittingACoprocessorOffersHiBasic() async throws {
        let bare = try await listRoms(model: "model-b", serverName: "beebium-model-b")
        let bareWithheld = RomLibraryMenu.sidewaysWithheld(from: bare)
        let bareWithheldIDs = Set(bareWithheld.map(\.id))
        XCTAssertTrue(bareWithheldIDs.contains("acorn-hibasic_3"),
                      "Hi-BASIC 3 is withheld on a bare Model B, for want of a coprocessor")
        XCTAssertTrue(bareWithheldIDs.contains("acorn-hibasic_4_01"))
        // Each withheld item carries the server's reason for the sheet.
        XCTAssertFalse(bareWithheld.first { $0.id == "acorn-hibasic_3" }?.reason.isEmpty ?? true)
        // Withheld items are not in the offered (usable) list.
        XCTAssertFalse(RomLibraryMenu.sidewaysItems(from: bare).contains { $0.id == "acorn-hibasic_3" })
        XCTAssertEqual(bareWithheld.count, 14, "the brief's bare-Model-B withheld count")

        // Fit the 65C02 second processor at the Model B's external tube point.
        var withCoprocessor = MachineDraft(model: "model-b")
        withCoprocessor.extensions = [
            MachineDraft.Extension(name: "acorn-65c02-coprocessor",
                                   config: ["at": .string("tube")]),
        ]
        let fitted = try await listRoms(withCoprocessor, serverName: "beebium-model-b")
        let fittedWithheld = RomLibraryMenu.sidewaysWithheld(from: fitted)
        let fittedOfferedIDs = Set(RomLibraryMenu.sidewaysItems(from: fitted).map(\.id))
        XCTAssertTrue(fittedOfferedIDs.contains("acorn-hibasic_3"),
                      "with the coprocessor fitted Hi-BASIC 3 is offered")
        XCTAssertTrue(fittedOfferedIDs.contains("acorn-hibasic_4_01"))
        XCTAssertFalse(fittedWithheld.contains { $0.id.hasPrefix("acorn-hibasic") },
                       "neither Hi-BASIC is still withheld once the coprocessor is fitted")
        XCTAssertEqual(fittedWithheld.count, 12, "the brief's with-coprocessor withheld count")
    }

    // MARK: - Helpers

    private static func findServer(_ name: String) -> String? {
        if let frameworks = Bundle.main.privateFrameworksPath {
            let path = "\(frameworks)/\(name)"
            if FileManager.default.isExecutableFile(atPath: path) { return path }
        }
        let home = FileManager.default.homeDirectoryForCurrentUser
        let build = home.appendingPathComponent("Code/beebium/build/src/server/\(name)").path
        if FileManager.default.isExecutableFile(atPath: build) { return build }
        return nil
    }

    /// The repository root from a server path .../build/src/server/<name>.
    private static func repoRoot(from serverPath: String) -> URL {
        URL(fileURLWithPath: (serverPath as NSString).deletingLastPathComponent)
            .deletingLastPathComponent()
            .deletingLastPathComponent()
            .deletingLastPathComponent()
    }
}
