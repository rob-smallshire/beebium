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

import XCTest
import SwiftUI
import AppKit
@testable import Beebium

/// The New Machine configurator's Configuration section: built from recorded
/// describe-preset-schema output, and writing only what the user changes.
@MainActor
final class NvramSectionTests: XCTestCase {

    // MARK: - Fixtures

    private static func section<T: Decodable>(_ type: String, model: String) throws -> T? {
        var root = URL(fileURLWithPath: #filePath)
        for _ in 0..<5 { root.deleteLastPathComponent() }
        let url = root.appendingPathComponent("tests/assets/describe_preset_schema/\(model).json")
        let json = try XCTUnwrap(
            JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
        let sections = try XCTUnwrap(json["sections"] as? [[String: Any]])
        guard let section = sections.first(where: { $0["type"] as? String == type }) else { return nil }
        return try JSONDecoder().decode(
            T.self, from: JSONSerialization.data(withJSONObject: section))
    }

    private func nvram(_ model: String) throws -> NvramSchemaSection {
        try XCTUnwrap(Self.section("nvram", model: model))
    }

    private func option(_ key: String, in schema: NvramSchemaSection) throws
        -> NvramSchemaSection.Option {
        try XCTUnwrap(schema.options.first { $0.key == key })
    }

    private func editor(model: String) throws -> ConfigurationEditor {
        ConfigurationEditor(
            draft: .constant(MachineDraft(model: model)), originalDraft: MachineDraft(),
            storageSchema: nil, memorySchema: nil, hardDiscCapability: nil,
            extensionsSchema: nil, econetSchema: nil,
            startupSchema: try Self.section("startup", model: model),
            nvramSchema: try Self.section("nvram", model: model),
            mosSchema: nil, romResolver: nil)
    }

    // MARK: - Which models have it

    func testSectionStandsWhereKeyboardLinksDo() throws {
        XCTAssertEqual(try editor(model: "model-b").availableSections, [.keyboard])
        XCTAssertEqual(try editor(model: "master-128").availableSections, [.configuration])
        XCTAssertEqual(try editor(model: "model-b-integra-b").availableSections, [.configuration])
    }

    func testStationIsLeftToTheEconetSection() throws {
        let schema = try nvram("master-128")
        XCTAssertTrue(schema.options.contains { $0.key == "station" })
        XCTAssertEqual(schema.editableOptions.map(\.key),
                       schema.options.map(\.key).filter { $0 != "station" })
    }

    // MARK: - Controls

    /// The AppKit controls the section puts up, counted against the schema.
    func testEachKindRendersItsControl() throws {
        for model in ["master-128", "model-b-integra-b"] {
            let schema = try nvram(model)
            let options = schema.editableOptions
            func count(_ kind: NvramSchemaSection.Kind) -> Int {
                options.filter { $0.kind == kind }.count
            }
            func parts(namingSlots: Bool) -> Int {
                options.filter { $0.namesSidewaysSlots == namingSlots }
                    .compactMap(\.numbers?.count).reduce(0, +)
            }
            let views = Self.rendered(NvramSectionView(
                draft: .constant(MachineDraft(model: model)), schema: schema,
                configuration: NvramConfiguration(seed: [:]),
                slotNames: SidewaysSlotNames(schema: nil), titles: RomTitleCache()))

            XCTAssertEqual(views.filter { $0 is NSSwitch }.count, count(.flag), model)
            let namedNumbers = options.filter {
                $0.kind == .number && ($0.values != nil || $0.namesSidewaysSlots)
            }.count
            XCTAssertGreaterThan(namedNumbers, 0, model)
            XCTAssertEqual(views.filter { $0 is NSPopUpButton }.count,
                           count(.choice) + namedNumbers + parts(namingSlots: true), model)
            XCTAssertEqual(views.filter { $0 is NSTextView }.count,
                           count(.number) - namedNumbers + parts(namingSlots: false), model)
            XCTAssertEqual(
                views.filter { $0 is NSButton && !($0 is NSPopUpButton) }.count,
                options.filter { $0.kind == .banks }.map(\.allBanks.count).reduce(0, +)
                    + options.filter { $0.none != nil }.count, model)
        }
    }

    /// The dialog at its least width, 520, leaves the section 329 points: its
    /// padding takes 40, the section list 150 and the divider 1. A control that
    /// will not shrink makes the section wider, and both its edges are cut off.
    func testEveryControlFitsAtTheDialogsLeastWidth() async throws {
        let width: CGFloat = 329
        let titles = await titles()
        for model in ["master-128", "model-b-integra-b"] {
            let hosting = NSHostingView(rootView: NvramSectionView(
                draft: .constant(masterDraft()), schema: try nvram(model),
                configuration: NvramConfiguration(seed: [:]),
                slotNames: try slotNames(model), titles: titles)
                .frame(width: width, height: 1600).background(Color.white))
            let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: width, height: 1600),
                                  styleMask: [.titled], backing: .buffered, defer: false)
            window.isReleasedWhenClosed = false
            window.contentView = hosting
            hosting.layoutSubtreeIfNeeded()
            RunLoop.current.run(until: Date().addingTimeInterval(0.2))
            func controls(in view: NSView) -> [NSView] {
                let isControl = view is NSButton || view is NSSwitch || view is NSTextView
                return (isControl ? [view] : []) + view.subviews.flatMap(controls)
            }
            let found = controls(in: hosting)
            XCTAssertGreaterThan(found.count, 30, model)
            for control in found {
                let frame = control.convert(control.bounds, to: hosting)
                XCTAssertGreaterThanOrEqual(frame.minX, 0, "\(model): \(control)")
                XCTAssertLessThanOrEqual(frame.maxX, width, "\(model): \(control)")
                if let field = control as? NSTextView {
                    // Nor squeezed until it cannot show three digits.
                    let digits = NSAttributedString(
                        string: "000", attributes: [.font: try XCTUnwrap(field.font)])
                    XCTAssertGreaterThanOrEqual(frame.width, digits.size().width,
                                                "\(model): \(field.string)")
                }
            }
        }
    }

    /// The Master's servers end the section, each with its network and station on
    /// one line.
    func testServersComeLastWithTheirDefaults() throws {
        let schema = try nvram("master-128")
        let servers = Array(schema.editableOptions.suffix(2))
        XCTAssertEqual(servers.map(\.label), ["File server", "Printer server"])
        XCTAssertEqual(servers.map { $0.numbers?.map(\.caption) },
                       [["Network", "Station"], ["Network", "Station"]])

        var draft = MachineDraft(model: "master-128")
        let views = Self.rendered(NvramSectionView(
            draft: Binding(get: { draft }, set: { draft = $0 }), schema: schema,
            configuration: NvramConfiguration(seed: [:]),
            slotNames: SidewaysSlotNames(schema: nil), titles: RomTitleCache()))
        // Window coordinates run upwards, so the last fields have the least y.
        let fields = views.compactMap { $0 as? NSTextView }
            .map { (text: $0.string, frame: $0.convert($0.bounds, to: nil)) }
            .sorted { ($1.frame.maxY, $0.frame.minX) < ($0.frame.maxY, $1.frame.minX) }
            .suffix(4)
        XCTAssertEqual(fields.map(\.text), ["0", "254", "0", "235"])
        XCTAssertEqual(Set(fields.map(\.frame.maxY)).count, 2, "a line for each server")
        XCTAssertNil(draft.nvram)
    }

    /// Only the caption beside a number has a capital; a sentence names it in lower case.
    func testNumberCaptionsStartWithACapital() throws {
        let lang = try option("lang", in: nvram("model-b-integra-b"))
        XCTAssertEqual(lang.numbers?.map(\.caption), ["Alone", "With coprocessor"])
        XCTAssertEqual(lang.numbers?.map(\.displayName), ["alone", "with coprocessor"])
    }

    /// A pop-up lists the schema's labels, and a choice without one by its value.
    func testChoicesAreShownByLabelElseValue() throws {
        let schema = try nvram("model-b-integra-b")
        let choices = schema.editableOptions.filter { $0.kind == .choice }
        XCTAssertFalse(choices.isEmpty)
        for option in choices {
            let labels = (option.choices ?? []).compactMap(\.label)
            XCTAssertEqual(labels.count, option.choices?.count, option.key)
            let popUp = try self.popUp(option.key, in: schema, draft: .constant(MachineDraft()))
            XCTAssertEqual(popUp.itemTitles, labels, option.key)
            XCTAssertEqual(popUp.titleOfSelectedItem, labels.first, option.key)
        }

        XCTAssertEqual(NvramSchemaSection.Choice(value: .string("hard")).displayName, "hard")
    }

    /// A number whose values have names shows the name and stores the number.
    func testNamedNumberShowsItsLabelAndWritesTheNumber() throws {
        for model in ["master-128", "model-b-integra-b"] {
            let schema = try nvram(model)
            var draft = MachineDraft(model: model)
            let binding = Binding(get: { draft }, set: { draft = $0 })

            let baud = try popUp("baud", in: schema, draft: binding)
            XCTAssertEqual(baud.titleOfSelectedItem, "1200 baud", model)
            let index = baud.indexOfItem(withTitle: "9600 baud")
            XCTAssertGreaterThanOrEqual(index, 0, model)
            baud.menu?.performActionForItem(at: index)
            XCTAssertEqual(draft.nvram, .init(configure: ["baud": .int(7)]), model)
            XCTAssertEqual(try popUp("baud", in: schema, draft: binding).titleOfSelectedItem,
                           "9600 baud", model)

            draft.nvram = .init(configure: ["tv_position": .int(-1)])
            XCTAssertEqual(try popUp("tv_position", in: schema, draft: binding).titleOfSelectedItem,
                           "1 line down", model)
        }
    }

    /// A number the schema does not name is shown as itself, not as another value.
    func testNumberWithoutANameIsShownAsTheNumber() throws {
        let schema = try nvram("master-128")
        var draft = MachineDraft(nvram: .init(configure: ["baud": .int(12)]))
        let binding = Binding(get: { draft }, set: { draft = $0 })
        let baud = try popUp("baud", in: schema, draft: binding)
        XCTAssertEqual(baud.titleOfSelectedItem, "12")
        XCTAssertEqual(baud.itemTitles.last, "12")
        // Offered only while it is in force: choosing a name drops it.
        baud.menu?.performActionForItem(at: baud.indexOfItem(withTitle: "9600 baud"))
        let chosen = try popUp("baud", in: schema, draft: binding)
        XCTAssertEqual(chosen.titleOfSelectedItem, "9600 baud")
        XCTAssertFalse(chosen.itemTitles.contains("12"))
        XCTAssertNil(try option("mode", in: schema).namedValues(showing: 7))
    }

    /// The pop-up of one option, from a section holding only that option.
    private func popUp(_ key: String, in schema: NvramSchemaSection,
                       draft: Binding<MachineDraft>) throws -> NSPopUpButton {
        let only = NvramSchemaSection(type: schema.type, label: schema.label,
                                      options: [try option(key, in: schema)])
        let popUps = Self.rendered(NvramSectionView(
            draft: draft, schema: only, configuration: NvramConfiguration(seed: [:]),
            slotNames: SidewaysSlotNames(schema: nil), titles: RomTitleCache()))
            .compactMap { $0 as? NSPopUpButton }
        XCTAssertEqual(popUps.count, 1, key)
        return try XCTUnwrap(popUps.first)
    }

    private static func rendered<V: View>(_ view: V) -> [NSView] {
        let hosting = NSHostingView(rootView: view)
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 2000),
                              styleMask: [.titled], backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = hosting
        hosting.layoutSubtreeIfNeeded()
        RunLoop.current.run(until: Date().addingTimeInterval(0.2))
        func all(_ view: NSView) -> [NSView] { [view] + view.subviews.flatMap(all) }
        return all(hosting)
    }

    // MARK: - Options that name a sideways slot

    /// ROM titles as describe-rom gives them, already looked up.
    private func titles() async -> RomTitleCache {
        let names = ["acorn-adfs_1_50.rom": ("Acorn ADFS", "150"), "bbc-basic_4.rom": ("BASIC", ""),
                     "acorn-dfs_2_24.rom": ("DFS", "2.24"), "computech-ibos_1_26.rom": ("IBOS", "1.26")]
        let cache = RomTitleCache()
        cache.resolver = { image in
            names[image].map {
                RomHeaderInfo(recognised: true, title: $0.0, version: $0.1, copyright: "",
                              isLanguage: false, isServiceOnly: false, containsRomfs: false, kinds: [])
            }
        }
        for image in names.keys { await cache.resolve(image) }
        return cache
    }

    private func masterDraft() -> MachineDraft {
        MachineDraft(model: "master-128", sidewaysBank: .init(slots: [
            .init(slot: 9, type: "rom", imageUri: "acorn-dfs_2_24.rom", source: "mos"),
            .init(slot: 12, type: "rom", imageUri: "bbc-basic_4.rom", source: "mos"),
            .init(slot: 13, type: "rom", imageUri: "acorn-adfs_1_50.rom", source: "mos"),
            .init(slot: 15, type: "rom", imageUri: "/tmp/mine.rom"),
        ]))
    }

    private func slotNames(_ model: String) throws -> SidewaysSlotNames {
        SidewaysSlotNames(schema: try Self.section("sideways_bank", model: model),
                          extensionsSchema: try Self.section("extensions", model: model))
    }

    private func slotViews(_ key: String, model: String, draft: Binding<MachineDraft>,
                           titles: RomTitleCache) throws -> [NSView] {
        let schema = try nvram(model)
        return Self.rendered(NvramSectionView(
            draft: draft,
            schema: NvramSchemaSection(type: schema.type, label: schema.label,
                                       options: [try option(key, in: schema)]),
            configuration: NvramConfiguration(seed: [:]),
            slotNames: try slotNames(model), titles: titles))
    }

    private static let masterLabels = [
        "0: Cartridge", "1: Cartridge", "2: Cartridge", "3: Cartridge",
        "4: Sideways RAM", "5: Sideways RAM", "6: Sideways RAM", "7: Sideways RAM",
        "8: Empty", "9: DFS 2.24", "10: Empty", "11: Empty",
        "12: BASIC", "13: Acorn ADFS 150", "14: Empty", "15: mine.rom",
    ]

    func testSlotMarkIsReadFromTheSchema() throws {
        for model in ["master-128", "model-b-integra-b"] {
            XCTAssertEqual(try nvram(model).options.filter(\.namesSidewaysSlots).map(\.key),
                           ["file", "lang"], model)
        }
    }

    /// The pop-up lists all sixteen slots by contents and writes the number, an
    /// empty slot's as well as a fitted one's.
    func testSlotOptionIsAPopUpOfSlotContents() async throws {
        let titles = await titles()
        var draft = masterDraft()
        let binding = Binding(get: { draft }, set: { draft = $0 })
        func file() throws -> NSPopUpButton {
            try XCTUnwrap(slotViews("file", model: "master-128", draft: binding, titles: titles)
                .compactMap { $0 as? NSPopUpButton }.first)
        }
        let popUp = try file()
        XCTAssertEqual(popUp.itemTitles, Self.masterLabels)
        XCTAssertEqual(popUp.titleOfSelectedItem, "13: Acorn ADFS 150")

        popUp.menu?.performActionForItem(at: 8)
        XCTAssertEqual(draft.nvram, .init(configure: ["file": .int(8)]))
        XCTAssertEqual(try file().titleOfSelectedItem, "8: Empty")
    }

    /// The Integra-B's language option is two numbers, each a slot.
    func testEachNumberOfASlotOptionIsAPopUp() async throws {
        let titles = await titles()
        var draft = MachineDraft(model: "model-b-integra-b", sidewaysBank: .init(slots: [
            .init(slot: 3, type: "rom", imageUri: "bbc-basic_4.rom"),
            .init(slot: 15, type: "rom", imageUri: "computech-ibos_1_26.rom"),
        ]))
        let binding = Binding(get: { draft }, set: { draft = $0 })
        let popUps = try slotViews("lang", model: "model-b-integra-b", draft: binding, titles: titles)
            .compactMap { $0 as? NSPopUpButton }
        XCTAssertEqual(popUps.map(\.titleOfSelectedItem), ["3: BASIC", "3: BASIC"])
        try XCTUnwrap(popUps.last).menu?.performActionForItem(at: 15)
        XCTAssertEqual(draft.nvram, .init(configure: ["lang": .array([.int(3), .int(15)])]))
    }

    /// The names beside the boxes. SwiftUI draws a check box's text itself, so the
    /// AppKit button has none to read back.
    func testEveryUnpluggableBankHasItsSlotName() async throws {
        let titles = await titles(), names = try slotNames("master-128")
        let banks = try option("unplug", in: nvram("master-128")).allBanks
        XCTAssertEqual(banks.map { names.label(ofSlot: $0, in: masterDraft(), titles: titles) },
                       Self.masterLabels)
    }

    /// What the Memory section writes into the draft re-labels the slots.
    func testFittingAndRemovingARomRelabelsItsSlot() async throws {
        let titles = await titles(), names = try slotNames("master-128")
        let schema = try XCTUnwrap(names.schema)
        let memory = SidewaysSocketEditor(schema: schema)
        let socket = try XCTUnwrap(schema.sockets.first { $0.slots == [8] })
        var draft = masterDraft()
        func fit(_ content: SidewaysSocketEditor.Content) -> String {
            let slots = draft.sidewaysBank?.slots ?? []
            draft.sidewaysBank?.slots = memory.slots(settingSocket: socket, to: content, in: slots)
            return names.label(ofSlot: 8, in: draft, titles: titles)
        }
        XCTAssertEqual(fit(.init(kind: .rom, image: "acorn-dfs_2_24.rom")), "8: DFS 2.24")
        XCTAssertEqual(fit(.empty), "8: Empty")
    }

    /// Titles arrive after the section is up; the pop-up then shows them.
    func testTitlesLookedUpLaterReplaceFileNames() async throws {
        let known = await titles(), cache = RomTitleCache()
        let schema = try nvram("master-128")
        let hosting = NSHostingView(rootView: NvramSectionView(
            draft: .constant(masterDraft()),
            schema: NvramSchemaSection(type: schema.type, label: schema.label,
                                       options: [try option("file", in: schema)]),
            configuration: NvramConfiguration(seed: [:]), slotNames: try slotNames("master-128"),
            romResolver: { known.byImage[$0] }, titles: cache))
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 400),
                              styleMask: [.titled], backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = hosting
        hosting.layoutSubtreeIfNeeded()
        func selected() -> String? {
            func popUp(in view: NSView) -> NSPopUpButton? {
                (view as? NSPopUpButton) ?? view.subviews.lazy.compactMap(popUp).first
            }
            return popUp(in: hosting)?.titleOfSelectedItem
        }
        XCTAssertEqual(selected(), "13: acorn-adfs_1_50.rom")
        for _ in 0..<50 where selected() != "13: Acorn ADFS 150" {
            try await Task.sleep(nanoseconds: 20_000_000)
        }
        XCTAssertEqual(selected(), "13: Acorn ADFS 150")
    }

    /// A ROM in a fitted cartridge is named; without the cartridge there is only
    /// the socket, whatever the draft still holds for it.
    func testCartridgeSlotNamesItsRomOnlyWhileTheCartridgeIsFitted() async throws {
        let titles = await titles()
        var names = try slotNames("master-128")
        names.extensionsSchema = try CartridgeSocketsTests.masterCartridgeSchema()
        var draft = masterDraft()
        draft.sidewaysBank?.slots.append(.init(slot: 0, type: "rom", imageUri: "acorn-dfs_2_24.rom"))
        XCTAssertEqual(names.label(ofSlot: 0, in: draft, titles: titles), "0: Cartridge")
        draft.extensions = [.init(name: "acorn-rom-cartridge")]
        XCTAssertEqual(names.label(ofSlot: 0, in: draft, titles: titles), "0: DFS 2.24")
        XCTAssertEqual(names.label(ofSlot: 1, in: draft, titles: titles), "1: Cartridge")
    }

    /// The library's title is used where it has one, as in the Memory section.
    func testLibraryTitleComesBeforeTheHeader() async throws {
        var names = try slotNames("master-128")
        names.library = [LibraryEntry(id: "acorn-adfs_1_50", title: "Acorn ADFS 1.50", usable: true)]
        let titles = await titles()
        XCTAssertEqual(names.label(ofSlot: 13, in: masterDraft(), titles: titles),
                       "13: Acorn ADFS 1.50")
    }

    // MARK: - What is written

    private func written(_ nvram: MachineDraft.Nvram?) throws -> JSONValue? {
        let data = try MachineDraft(model: "master-128", nvram: nvram).encoded()
        guard case .object(let root) = try JSONDecoder().decode(JSONValue.self, from: data) else {
            return nil
        }
        return root["nvram"]
    }

    func testOnlyChangedOptionsAreWritten() throws {
        let schema = try nvram("master-128")
        let configuration = NvramConfiguration(seed: [:])
        let boot = try option("boot", in: schema), drive = try option("drive", in: schema)

        var nvram = configuration.setting(boot, to: .bool(true), in: nil)
        nvram = configuration.setting(drive, to: .string("hard"), in: nvram)
        XCTAssertEqual(try written(nvram),
                       .object(["configure": .object(["boot": .bool(true), "drive": .string("hard")])]))

        nvram = configuration.setting(boot, to: .bool(false), in: nvram)
        nvram = configuration.setting(drive, to: .string("floppy"), in: nvram)
        XCTAssertNil(try written(nvram))
    }

    /// resolve-preset fills in every option; only the preset's own survive, and
    /// whole bytes are carried through.
    func testLoadedPresetKeepsOnlyWhatDiffersFromTheSeed() throws {
        let seed: [String: JSONValue] = ["boot": .bool(false), "mode": .int(7), "unplug": .array([])]
        var resolved = seed
        resolved["boot"] = .bool(true)
        let configuration = NvramConfiguration(seed: seed)
        XCTAssertEqual(configuration.reducing(.init(configure: resolved)),
                       .init(configure: ["boot": .bool(true)]))
        XCTAssertNil(configuration.reducing(.init(configure: seed, extra: ["bytes": .object([:])])))

        let bytes: [String: JSONValue] = ["bytes": .object(["46": .int(255)])]
        XCTAssertEqual(try written(configuration.reducing(.init(configure: seed, extra: bytes))),
                       .object(bytes))
    }

    /// The Integra-B's seed has the Tube on when a coprocessor is fitted, so off
    /// is then the choice to record, though the schema's default is off.
    func testSeedOfTheMachineBeingBuiltComesBeforeTheSchemaDefault() throws {
        let tube = try option("tube", in: nvram("model-b-integra-b"))
        XCTAssertEqual(tube.defaultValue, .bool(false))
        let configuration = NvramConfiguration(seed: ["tube": .bool(true)])
        XCTAssertEqual(configuration.value(tube, in: nil), .bool(true))
        XCTAssertEqual(configuration.setting(tube, to: .bool(false), in: nil)?.configure,
                       ["tube": .bool(false)])
    }

    func testBanksAndOneNumberForAll() throws {
        typealias Option = NvramSchemaSection.Option
        let listed = Option.banks(.array([.int(9)]), setting: 4, listed: true)
        XCTAssertEqual(listed, .array([.int(4), .int(9)]))
        XCTAssertEqual(Option.banks(listed, setting: 9, listed: false), .array([.int(4)]))

        let lang = try option("lang", in: nvram("model-b-integra-b"))
        XCTAssertEqual(lang.integers(.int(5)), [5, 5])
        XCTAssertEqual(lang.integers(.array([.int(3), .int(8)])), [3, 8])
    }

    // MARK: - Refusals

    func testNumberOutsideItsRangesIsRefusedWithTheRange() throws {
        let mode = try option("mode", in: nvram("master-128"))
        let ranges = try XCTUnwrap(mode.ranges)
        XCTAssertEqual(ranges.parse("7"), 7)
        XCTAssertEqual(ranges.parse(" 128 "), 128)
        for entry in ["8", "127", "136", "-1", "x", ""] { XCTAssertNil(ranges.parse(entry), entry) }
        XCTAssertEqual(
            ranges.refusal(of: "9", for: mode.label),
            "Screen mode must be a whole number from 0 to 7, or from 128 to 135, "
                + "so \u{201C}9\u{201D} was not accepted.")
    }

    /// Typing a refused number into the real field shows the sentence and leaves
    /// the draft alone.
    func testFieldReportsTheEntryItRefused() throws {
        var refusals: [String?] = []
        var committed: [Int] = []
        let ranges = [NvramSchemaSection.Range(min: 0, max: 7)]
        let coordinator = FieldEditCoordinator()
        let views = Self.rendered(
            CommittingField(value: 3, format: { String($0) }, parse: { ranges.parse($0) },
                            fieldID: "f", onRefusal: { refusals.append($0) },
                            onCommit: { committed.append($0) })
                .environment(\.fieldEditCoordinator, coordinator))
        let textView = try XCTUnwrap(views.compactMap { $0 as? NSTextView }.first)
        XCTAssertTrue(try XCTUnwrap(textView.window).makeFirstResponder(textView))
        RunLoop.current.run(until: Date().addingTimeInterval(0.1))

        func enter(_ text: String) {
            textView.selectAll(nil)
            textView.insertText(text, replacementRange: textView.selectedRange())
            coordinator.commitActiveEdit()
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        }
        enter("9")
        XCTAssertEqual(refusals.last, .some("9"))
        XCTAssertEqual(committed, [])
    }
}
