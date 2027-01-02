// Copyright © 2027 Robert Smallshire <robert@smallshire.org.uk>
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

import SwiftUI
import XCTest
@testable import Beebium

/// Decoding the server's `list-presets --format jsonl` rows, and mapping them
/// to the system and user preset lists. Both the decode and the mapping are
/// pure seams, so they are pinned against samples here without running a
/// server. The sample lines are copied verbatim from `beebium-model-b
/// --format jsonl list-presets --all-models`.
final class PresetListingDecodeTests: XCTestCase {

    /// A system preset naming a model, with a thumbnail and no machine_description.
    func testDecodesPlainSystemRow() throws {
        let line = #"{"id":"model-b","name":"Model B","source":"system","model":"model-b","description":"32K Model B, no disc","release_date":"1981-12","filepath":"/presets/model-b.beebium-preset","thumbnail":true}"#
        let rows = CoreCLI.decodeListPresets(line)
        XCTAssertEqual(rows.count, 1)
        let row = try XCTUnwrap(rows.first)
        XCTAssertEqual(row.id, "model-b")
        XCTAssertEqual(row.name, "Model B")
        XCTAssertEqual(row.source, "system")
        XCTAssertEqual(row.model, "model-b")
        XCTAssertNil(row.machineDescription)
        XCTAssertEqual(row.description, "32K Model B, no disc")
        XCTAssertEqual(row.releaseDate, "1981-12")
        XCTAssertEqual(row.filepath, "/presets/model-b.beebium-preset")
        XCTAssertTrue(row.thumbnail)
    }

    /// machine_description is read from the snake_case key when present.
    func testDecodesMachineNameTemplate() throws {
        let line = #"{"id":"model-b-disc-aun-80","name":"Station 80 (AUN, Model B)","source":"system","model":"model-b","machine_description":"Station {econet-station} (AUN, Model B)","description":"Econet over AUN (UDP), ANFS + DFS","release_date":"1985","filepath":"/presets/model-b-disc-aun-80.beebium-preset","thumbnail":true}"#
        let row = try XCTUnwrap(CoreCLI.decodeListPresets(line).first)
        XCTAssertEqual(row.machineDescription, "Station {econet-station} (AUN, Model B)")
        XCTAssertEqual(row.source, "system")
    }

    /// A user preset: source "user", no thumbnail to write.
    func testDecodesUserRowWithoutThumbnail() throws {
        let line = #"{"id":"model-b-with-integra-b-disc-copy","name":"Model B with Integra-B (Disc) Copy","source":"user","model":"model-b-integra-b","description":"Model B, Integra-B board","release_date":"1988","filepath":"/Users/me/Library/Application Support/Beebium/presets/model-b-with-integra-b-disc-copy.beebium-preset","thumbnail":false}"#
        let row = try XCTUnwrap(CoreCLI.decodeListPresets(line).first)
        XCTAssertEqual(row.source, "user")
        XCTAssertEqual(row.model, "model-b-integra-b")
        XCTAssertFalse(row.thumbnail)
    }

    /// The optional keys are genuinely optional: a row that gives only the
    /// always-present keys decodes with the rest nil.
    func testDecodesRowWithNoOptionalKeys() throws {
        let line = #"{"id":"bare","name":"Bare","source":"system","filepath":"/presets/bare.beebium-preset","thumbnail":false}"#
        let row = try XCTUnwrap(CoreCLI.decodeListPresets(line).first)
        XCTAssertNil(row.model)
        XCTAssertNil(row.machineDescription)
        XCTAssertNil(row.description)
        XCTAssertNil(row.releaseDate)
    }

    /// Several rows across lines; blank lines and undecodable lines are skipped
    /// rather than aborting the whole listing.
    func testDecodesMultipleRowsSkippingNoise() {
        let text = """
        {"id":"model-b","name":"Model B","source":"system","model":"model-b","description":"d","release_date":"1981-12","filepath":"/p/model-b.beebium-preset","thumbnail":true}

        this is not json
        {"id":"model-b-disc","name":"Model B (Disc)","source":"system","model":"model-b","description":"d","release_date":"1982","filepath":"/p/model-b-disc.beebium-preset","thumbnail":true}
        """
        let rows = CoreCLI.decodeListPresets(text)
        XCTAssertEqual(rows.map(\.id), ["model-b", "model-b-disc"])
    }

    /// `base` marks a model's plainest preset; a row without it is not one.
    func testDecodesBaseFlagAndItsAbsence() {
        let text = """
        {"id":"model-b","name":"Model B","source":"system","model":"model-b","filepath":"/p/model-b.beebium-preset","thumbnail":true,"base":true}
        {"id":"model-b-disc","name":"Model B (Disc)","source":"system","model":"model-b","filepath":"/p/model-b-disc.beebium-preset","thumbnail":true}
        """
        let rows = CoreCLI.decodeListPresets(text)
        XCTAssertEqual(rows.map(\.id), ["model-b", "model-b-disc"])
        XCTAssertEqual(rows.map(\.base), [true, nil])
    }

    func testEmptyOutputGivesNoRows() {
        XCTAssertTrue(CoreCLI.decodeListPresets("").isEmpty)
        XCTAssertTrue(CoreCLI.decodeListPresets("\n\n").isEmpty)
    }
}

final class PresetCatalogBuildTests: XCTestCase {

    private func row(id: String, source: String, model: String?,
                     thumbnail: Bool = true, filepath: String? = nil,
                     facets: PresetFacetValues? = nil, keywords: [String]? = nil) -> PresetListing {
        PresetListing(
            id: id, name: id.capitalized, source: source, model: model,
            machineDescription: nil, description: "desc of \(id)", releaseDate: "1982",
            filepath: filepath ?? "/presets/\(id).beebium-preset", thumbnail: thumbnail,
            facets: facets, keywords: keywords)
    }

    /// A row's model is paired with `beebium-<model>` under the servers
    /// directory, source splits system from user, and the row's fields carry
    /// through to the MachinePreset.
    func testMapsRowsAndSplitsBySource() {
        let rows = [
            row(id: "model-b", source: "system", model: "model-b"),
            row(id: "my-b-plus", source: "user", model: "model-b-plus"),
        ]
        let result = PresetCatalog.build(
            rows: rows,
            serversDirpath: "/srv",
            listingExecutablePath: "/srv/beebium-model-b",
            executableExists: { _ in true },
            modelDisplayName: { _ in "BBC Model B" })

        XCTAssertEqual(result.skipped, [])
        XCTAssertEqual(result.system.count, 1)
        XCTAssertEqual(result.user.count, 1)

        let sys = result.system[0]
        XCTAssertEqual(sys.presetId, "model-b")
        XCTAssertEqual(sys.coreExecutablePath, "/srv/beebium-model-b")
        XCTAssertEqual(sys.presetFilepath, "/presets/model-b.beebium-preset")
        XCTAssertEqual(sys.modelDescription, "desc of model-b")
        XCTAssertEqual(sys.modelName, "BBC Model B")
        XCTAssertEqual(sys.source, .systemPreset)

        let usr = result.user[0]
        XCTAssertEqual(usr.coreExecutablePath, "/srv/beebium-model-b-plus")
        XCTAssertEqual(usr.source, .userPreset)
    }

    /// A row that names no model is owned by the listing executable.
    func testRowWithNoModelUsesListingExecutable() {
        let rows = [row(id: "generic", source: "system", model: nil)]
        let result = PresetCatalog.build(
            rows: rows,
            serversDirpath: "/srv",
            listingExecutablePath: "/srv/beebium-model-b",
            executableExists: { _ in true },
            modelDisplayName: { _ in "" })
        XCTAssertEqual(result.system.first?.coreExecutablePath, "/srv/beebium-model-b")
    }

    /// A preset whose owning executable is not in this build is skipped, not
    /// shown as something the app cannot launch.
    func testSkipsRowWithMissingExecutable() {
        let rows = [
            row(id: "model-b", source: "system", model: "model-b"),
            row(id: "exotic", source: "system", model: "model-z"),
        ]
        let result = PresetCatalog.build(
            rows: rows,
            serversDirpath: "/srv",
            listingExecutablePath: "/srv/beebium-model-b",
            executableExists: { $0 == "/srv/beebium-model-b" },
            modelDisplayName: { _ in "" })
        XCTAssertEqual(result.system.map(\.presetId), ["model-b"])
        XCTAssertEqual(result.skipped, ["exotic"])
    }
}

/// The order of the catalogue (client-specification.md 5.1): built-in base
/// machines, then the other built-ins, then the user's presets, each group by
/// name in natural, case-insensitive order.
final class PresetCatalogOrderTests: XCTestCase {

    private func row(_ name: String, source: String = "system", base: Bool? = nil,
                     releaseDate: String? = nil, id: String? = nil) -> PresetListing {
        PresetListing(
            id: id ?? name, name: name, source: source, model: "model-b",
            machineDescription: nil, description: nil, releaseDate: releaseDate,
            filepath: "/presets/\(name)", thumbnail: false,
            facets: nil, keywords: nil, base: base)
    }

    private func build(_ rows: [PresetListing]) -> PresetCatalog.Result {
        PresetCatalog.build(
            rows: rows, serversDirpath: "/srv",
            listingExecutablePath: "/srv/beebium-model-b",
            executableExists: { _ in true }, modelDisplayName: { _ in "" })
    }

    func testBaseMachinesComeFirstThenTheOtherBuiltIns() {
        let result = build([
            row("Station 81"),
            row("Model B+ 128K", base: true),
            row("AUN client"),
            row("Model B", base: true),
            row("Station 80"),
            row("Model B+ 64K", base: true),
        ])
        XCTAssertEqual(result.system.map(\.name), [
            "Model B", "Model B+ 64K", "Model B+ 128K",
            "AUN client", "Station 80", "Station 81",
        ])
        XCTAssertEqual(result.system.map(\.isBase), [true, true, true, false, false, false])
    }

    /// The name alone orders a group: a release date has no say.
    func testReleaseDateDoesNotAffectTheOrder() {
        let result = build([
            row("Model B", releaseDate: "1981-12"),
            row("Acorn", releaseDate: "1989"),
        ])
        XCTAssertEqual(result.system.map(\.name), ["Acorn", "Model B"])
    }

    func testUserPresetsSortNaturallyIgnoringCase() {
        let result = build([
            row("zebra", source: "user"),
            row("Station 10", source: "user"),
            row("station 9", source: "user"),
            row("Apple", source: "user"),
        ])
        XCTAssertEqual(result.user.map(\.name), ["Apple", "station 9", "Station 10", "zebra"])
    }

    /// The user's presets are one group: a copy that carried the flag over from
    /// a base machine is not lifted above the rest.
    func testBaseFlagDoesNotDivideTheUsersPresets() {
        let result = build([
            row("My Model B", source: "user", base: true),
            row("Arcade", source: "user"),
        ])
        XCTAssertEqual(result.user.map(\.name), ["Arcade", "My Model B"])
        XCTAssertEqual(PresetCatalog.groups(result.system + result.user).count, 1)
    }

    /// Presets of the same name keep one order however the server lists them.
    func testEqualNamesAreOrderedById() {
        let rows = [row("Copy", source: "user", id: "b"), row("Copy", source: "user", id: "a")]
        XCTAssertEqual(build(rows).user.map(\.presetId), ["a", "b"])
        XCTAssertEqual(build(rows.reversed()).user.map(\.presetId), ["a", "b"])
    }

    func testGroupsAreBaseThenOtherBuiltInsThenUser() {
        let result = build([
            row("Mine", source: "user"), row("Station 80"), row("Model B", base: true),
        ])
        XCTAssertEqual(PresetCatalog.groups(result.system + result.user).map { $0.map(\.name) },
                       [["Model B"], ["Station 80"], ["Mine"]])
    }

    /// A search or an older server can leave a group empty; an empty group is
    /// not returned, so it draws no separator.
    func testEmptyGroupsAreLeftOut() {
        let result = build([row("Station 80"), row("Model B")])
        XCTAssertEqual(PresetCatalog.groups(result.system).map { $0.map(\.name) },
                       [["Model B", "Station 80"]])
        XCTAssertEqual(PresetCatalog.groups([]).count, 0)
    }

    /// The New Machine pop-up's items as AppKit gets them, divided at its
    /// separators (SwiftUI puts more than one between titled sections).
    @MainActor
    func testPopUpSeparatesBaseMachinesFromTheOtherBuiltIns() throws {
        let result = build([
            row("Mine", source: "user"), row("Station 81"), row("Station 80"),
            row("Model B+ 128K", base: true), row("Model B+ 64K", base: true),
        ])
        let picker = Picker("", selection: .constant(result.system.first)) {
            PresetPickerItems(systemPresets: result.system, userPresets: result.user)
        }
        .pickerStyle(.menu)
        let hosting = NSHostingView(rootView: picker)
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 400, height: 100),
                              styleMask: [.titled], backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = hosting
        hosting.layoutSubtreeIfNeeded()
        RunLoop.current.run(until: Date().addingTimeInterval(0.2))
        func popUp(in view: NSView) -> NSPopUpButton? {
            (view as? NSPopUpButton) ?? view.subviews.lazy.compactMap(popUp).first
        }
        let button = try XCTUnwrap(popUp(in: hosting))
        XCTAssertEqual(button.titleOfSelectedItem, "Model B+ 64K")
        let divided = button.itemArray.split(whereSeparator: \.isSeparatorItem).map { $0.map(\.title) }
        XCTAssertEqual(divided, [
            ["Built-in", "Model B+ 64K", "Model B+ 128K"],
            ["Station 80", "Station 81"],
            ["My Presets", "Mine"],
        ])
    }
}

/// The full-sentence messages shown when discovery finds a server it cannot use
/// or finds none (issue #240). Pure, so they are pinned here; the views
/// (NewMachineDialog, WelcomeWindow, Settings > Machines) just display them.
final class ServerDiscoveryMessageTests: XCTestCase {

    func testIncompatibleMessageNamesFoundVersionAndWhatIsNeeded() {
        let message = PresetManager.incompatibleServerMessage(
            serversDirpath: "/srv", foundVersion: "0.1.0", appVersion: "0.15.0")
        XCTAssertTrue(message.contains("/srv"), "names where the server was found")
        XCTAssertTrue(message.contains("0.1.0"), "names the found version")
        XCTAssertTrue(message.contains("0.15.0"), "names what this app needs")
        XCTAssertTrue(message.hasSuffix("."), "a full sentence")
    }

    func testIncompatibleMessageWithoutAFoundVersionStillExplains() {
        let message = PresetManager.incompatibleServerMessage(
            serversDirpath: "/srv", foundVersion: nil, appVersion: "0.15.0")
        XCTAssertTrue(message.contains("/srv"))
        XCTAssertTrue(message.contains("incompatible"))
        XCTAssertTrue(message.contains("0.15.0"))
    }

    func testIncompatibleMessageWithoutAnAppVersionDegradesGracefully() {
        let message = PresetManager.incompatibleServerMessage(
            serversDirpath: "/srv", foundVersion: "0.1.0", appVersion: "")
        XCTAssertFalse(message.contains("Beebom"), "no malformed version text")
        XCTAssertTrue(message.contains("same version of Beebium"))
    }

    func testMissingServerMessageNamesTheDirectory() {
        let message = PresetManager.missingServerMessage(serversDirpath: "/srv")
        XCTAssertTrue(message.contains("/srv"))
        XCTAssertTrue(message.hasSuffix("."), "a full sentence")
    }
}
