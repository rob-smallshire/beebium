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

/// The Configuration section: the start-up options of a model whose firmware
/// keeps them in battery-backed memory, edited on the draft's `nvram`.
///
/// It stands where the Keyboard links section does on a model with links. Every
/// row comes from the schema, in the schema's order: a flag is a switch, a choice
/// a pop-up, a number a field or, where its values have names, a pop-up of
/// those, several numbers a field each, and a list of banks
/// a grid of check boxes. Only options that differ from the seed are written to
/// the draft (see NvramConfiguration).
struct NvramSectionView: View {
    @Binding var draft: MachineDraft
    let schema: NvramSchemaSection
    let configuration: NvramConfiguration
    /// Names the sideways slots for the options that take a slot's number.
    let slotNames: SidewaysSlotNames
    /// Resolves a ROM image to its header (describe-rom), supplied by the host.
    var romResolver: (@MainActor (String) async -> RomHeaderInfo?)?
    var diagnostics: [PresetManager.PresetDiagnostic] = []
    /// The ROM titles, shared with the Memory section.
    @ObservedObject var titles: RomTitleCache

    /// Why each field's last entry was refused, by field id.
    @State private var refusals: [String: String] = [:]

    /// The Configurator's shared focus owner: a control commits and releases the
    /// focused field before it acts.
    @Environment(\.fieldEditCoordinator) private var fieldEditCoordinator

    private static let labelWidth: CGFloat = 160
    private static let bankColumns = 2
    private static let pickerWidth: CGFloat = 260
    /// Three digits, the most a number beside another has.
    private static let partFieldWidth: CGFloat = 44

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text(schema.label).font(.headline)
                Text("The start-up options the machine\u{2019}s firmware keeps in battery-backed "
                     + "memory and reads at a reset, as *CONFIGURE sets them.")
                    .font(.caption).foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)

                ForEach(schema.editableOptions) { option in
                    row(option)
                }

                DiagnosticLabels(diagnostics: diagnostics.withPrefix("/nvram"))
            }
            .padding(12)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .resolvingRomTitles(of: draft.sidewaysImages, in: titles, with: romResolver)
    }

    private func row(_ option: NvramSchemaSection.Option) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            if option.kind == .banks {
                // Under its label: the boxes' names need the section's full width.
                Text(option.label)
                control(option)
            } else {
                // Not on the text baseline: the fields are NSTextViews and have none.
                HStack(alignment: isTall(option) ? .top : .center, spacing: 8) {
                    if hasFieldsInLine(option) {
                        // Gives up its spare width where the dialog is too narrow
                        // for the fields to start in line with the other controls.
                        Text(option.label)
                            .frame(maxWidth: Self.labelWidth, alignment: .leading)
                    } else {
                        Text(option.label)
                            .frame(width: Self.labelWidth, alignment: .leading)
                    }
                    control(option)
                }
            }
            if let description = option.description, !description.isEmpty {
                Text(description)
                    .font(.caption2).foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            ForEach(fieldIDs(option), id: \.self) { fieldID in
                if let refusal = refusals[fieldID] {
                    Label(refusal, systemImage: "exclamationmark.octagon.fill")
                        .font(.caption2).foregroundColor(.red)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .help(option.description ?? "")
    }

    /// Whether an option's control has more than one line.
    private func isTall(_ option: NvramSchemaSection.Option) -> Bool {
        option.kind == .numbers && option.namesSidewaysSlots
    }

    /// Whether an option's control is several fields side by side.
    private func hasFieldsInLine(_ option: NvramSchemaSection.Option) -> Bool {
        option.kind == .numbers && !option.namesSidewaysSlots
    }

    // Type-erased for the same reason as ConfigurationEditor.contentView: a
    // builder switch over several view types crashes the Release optimiser.
    private func control(_ option: NvramSchemaSection.Option) -> AnyView {
        switch option.kind {
        case .flag: return AnyView(flagControl(option))
        case .choice: return AnyView(choiceControl(option))
        case .number: return AnyView(numberControl(option))
        case .numbers: return AnyView(numbersControl(option))
        case .banks: return AnyView(banksControl(option))
        case .unknown:
            return AnyView(Text("This version of Beebium cannot edit this option.")
                .font(.caption).foregroundColor(.secondary))
        }
    }

    // MARK: - Controls by kind

    private func flagControl(_ option: NvramSchemaSection.Option) -> some View {
        Toggle(option.label, isOn: Binding(
            get: { value(option).boolValue ?? false },
            set: { on in act { set(option, .bool(on)) } }))
            .toggleStyle(.switch)
            .controlSize(.small)
            .labelsHidden()
    }

    private func choiceControl(_ option: NvramSchemaSection.Option) -> some View {
        Picker(option.label, selection: Binding(
            get: { value(option).stringValue ?? "" },
            set: { name in act { set(option, .string(name)) } })) {
                ForEach(option.choices ?? [], id: \.value.stringValue) { choice in
                    Text(choice.displayName).tag(choice.value.stringValue ?? "")
                }
            }
            .labelsHidden()
            .frame(maxWidth: Self.pickerWidth, alignment: .leading)
    }

    private func numberControl(_ option: NvramSchemaSection.Option) -> some View {
        let isNone = option.none.map { value(option) == $0.value } ?? false
        let current = value(option).intValue ?? fallbackNumber(option)
        return HStack(spacing: 12) {
            if !isNone {
                if let choices = option.namesSidewaysSlots
                    ? slotChoices(option.ranges ?? [], showing: current)
                    : option.namedValues(showing: current) {
                    numberPicker(option.label, current: current, choices: choices) {
                        set(option, .int($0))
                    }
                } else {
                    field(id: option.key, name: option.label, ranges: option.ranges ?? [],
                          value: current) {
                        set(option, .int($0))
                    }
                }
            }
            if let none = option.none {
                Toggle(none.displayName, isOn: Binding(
                    get: { isNone },
                    set: { on in
                        act {
                            refusals[option.key] = nil
                            set(option, on ? none.value : .int(fallbackNumber(option)))
                        }
                    }))
                    .toggleStyle(.checkbox)
            }
        }
    }

    /// The slots in `ranges`, each named by what the draft puts in it.
    private func slotChoices(_ ranges: [NvramSchemaSection.Range],
                             showing current: Int) -> [NvramSchemaSection.Choice] {
        ranges.allValues
            .map { NvramSchemaSection.Choice(value: .int($0), label: slotLabel($0)) }
            .including(current)
    }

    private func slotLabel(_ slot: Int) -> String {
        slotNames.label(ofSlot: slot, in: draft, titles: titles)
    }

    private func numberPicker(_ label: String, current: Int,
                              choices: [NvramSchemaSection.Choice],
                              onSelect: @escaping (Int) -> Void) -> some View {
        Picker(label, selection: Binding(
            get: { current },
            set: { number in act { onSelect(number) } })) {
                ForEach(choices, id: \.value.intValue) { choice in
                    Text(choice.displayName).tag(choice.value.intValue ?? current)
                }
            }
            .labelsHidden()
            // Not its natural width: a long ROM name would push it out of the section.
            .frame(maxWidth: Self.pickerWidth, alignment: .leading)
    }

    /// The number shown when the option holds none: the seed's, else the lowest.
    private func fallbackNumber(_ option: NvramSchemaSection.Option) -> Int {
        configuration.seedValue(option).intValue ?? option.defaultValue.intValue
            ?? option.ranges?.first?.min ?? 0
    }

    private func numbersControl(_ option: NvramSchemaSection.Option) -> some View {
        let values = option.integers(value(option))
        let parts = Array((option.numbers ?? []).enumerated())
        func setPart(_ index: Int, to number: Int) {
            // Read again: the other field may have committed since.
            var current = option.integers(value(option))
            current[index] = number
            set(option, .array(current.map { .int($0) }))
        }
        func name(_ part: NvramSchemaSection.Part) -> String {
            "\(option.label) (\(part.displayName))"
        }
        if option.namesSidewaysSlots {
            return AnyView(VStack(alignment: .leading, spacing: 4) {
                ForEach(parts, id: \.offset) { index, part in
                    Text(part.caption).foregroundColor(.secondary)
                    numberPicker(name(part), current: values[index],
                                 choices: slotChoices(part.ranges, showing: values[index])) {
                        setPart(index, to: $0)
                    }
                }
            })
        }
        return AnyView(HStack(spacing: 10) {
            ForEach(parts, id: \.offset) { index, part in
                HStack(spacing: 4) {
                    Text(part.caption).foregroundColor(.secondary)
                    field(id: Self.partFieldID(option, index), name: name(part),
                          ranges: part.ranges, value: values[index]) { setPart(index, to: $0) }
                        .frame(width: Self.partFieldWidth)
                }
            }
        }
        // Never wrapped or cut short: the section's fit counts the captions whole.
        .fixedSize())
    }

    private func banksControl(_ option: NvramSchemaSection.Option) -> some View {
        let listed = Set(NvramSchemaSection.Option.banks(value(option)))
        let banks = option.allBanks
        // Numbered down each column.
        let rowCount = (banks.count + Self.bankColumns - 1) / Self.bankColumns
        let rows = (0..<rowCount).map { row in
            stride(from: row, to: banks.count, by: rowCount).map { banks[$0] }
        }
        return Grid(alignment: .leading, horizontalSpacing: 10, verticalSpacing: 4) {
            ForEach(rows, id: \.self) { row in
                GridRow {
                    ForEach(row, id: \.self) { bank in
                        Toggle(isOn: Binding(
                            get: { listed.contains(bank) },
                            set: { on in
                                act {
                                    set(option, NvramSchemaSection.Option.banks(
                                        value(option), setting: bank, listed: on))
                                }
                            })) {
                                Text(slotLabel(bank)).lineLimit(1).truncationMode(.middle)
                            }
                            .help(slotLabel(bank))
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .toggleStyle(.checkbox)
                            .accessibilityLabel("\(option.label), \(slotLabel(bank))")
                    }
                }
            }
        }
    }

    private func field(id: String, name: String, ranges: [NvramSchemaSection.Range], value: Int,
                       onCommit: @escaping (Int) -> Void) -> some View {
        CommittingField(value: value, format: { String($0) }, parse: { ranges.parse($0) },
                        width: 60, fieldID: "nvram.\(id)",
                        onRefusal: { entry in
                            refusals[id] = entry.map { ranges.refusal(of: $0, for: name) }
                        },
                        onCommit: onCommit)
    }

    private static func partFieldID(_ option: NvramSchemaSection.Option, _ index: Int) -> String {
        "\(option.key).\(index)"
    }

    private func fieldIDs(_ option: NvramSchemaSection.Option) -> [String] {
        option.kind == .numbers
            ? (option.numbers ?? []).indices.map { Self.partFieldID(option, $0) }
            : [option.key]
    }

    // MARK: - Draft

    private func value(_ option: NvramSchemaSection.Option) -> JSONValue {
        configuration.value(option, in: draft.nvram)
    }

    private func set(_ option: NvramSchemaSection.Option, _ value: JSONValue) {
        draft.nvram = configuration.setting(option, to: value, in: draft.nvram)
    }

    /// Commit and release the focused field, then change the draft.
    private func act(_ change: () -> Void) {
        fieldEditCoordinator?.commitActiveEdit()
        change()
    }
}
