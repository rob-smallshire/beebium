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
    var diagnostics: [PresetManager.PresetDiagnostic] = []

    /// Why each field's last entry was refused, by field id.
    @State private var refusals: [String: String] = [:]

    /// The Configurator's shared focus owner: a control commits and releases the
    /// focused field before it acts.
    @Environment(\.fieldEditCoordinator) private var fieldEditCoordinator

    private static let labelWidth: CGFloat = 190
    private static let banksPerRow = 8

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
    }

    private func row(_ option: NvramSchemaSection.Option) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            // Not on the text baseline: the fields are NSTextViews and have none.
            HStack(alignment: option.kind == .banks ? .top : .center, spacing: 8) {
                Text(option.label)
                    .frame(width: Self.labelWidth, alignment: .leading)
                control(option)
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
            .fixedSize()
    }

    private func numberControl(_ option: NvramSchemaSection.Option) -> some View {
        let isNone = option.none.map { value(option) == $0.value } ?? false
        let current = value(option).intValue ?? fallbackNumber(option)
        return HStack(spacing: 12) {
            if !isNone {
                if let namedValues = option.namedValues(showing: current) {
                    namedNumberPicker(option, current: current, namedValues: namedValues)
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

    private func namedNumberPicker(_ option: NvramSchemaSection.Option, current: Int,
                                   namedValues: [NvramSchemaSection.Choice]) -> some View {
        Picker(option.label, selection: Binding(
            get: { current },
            set: { number in act { set(option, .int(number)) } })) {
                ForEach(namedValues, id: \.value.intValue) { choice in
                    Text(choice.displayName).tag(choice.value.intValue ?? current)
                }
            }
            .labelsHidden()
            .fixedSize()
    }

    /// The number shown when the option holds none: the seed's, else the lowest.
    private func fallbackNumber(_ option: NvramSchemaSection.Option) -> Int {
        configuration.seedValue(option).intValue ?? option.defaultValue.intValue
            ?? option.ranges?.first?.min ?? 0
    }

    private func numbersControl(_ option: NvramSchemaSection.Option) -> some View {
        let values = option.integers(value(option))
        return HStack(spacing: 12) {
            ForEach(Array((option.numbers ?? []).enumerated()), id: \.offset) { index, part in
                HStack(spacing: 4) {
                    Text(part.displayName).foregroundColor(.secondary)
                    field(id: Self.partFieldID(option, index),
                          name: "\(option.label) (\(part.displayName))",
                          ranges: part.ranges, value: values[index]) { number in
                        // Read again: the other field may have committed since.
                        var current = option.integers(value(option))
                        current[index] = number
                        set(option, .array(current.map { .int($0) }))
                    }
                }
            }
        }
    }

    private func banksControl(_ option: NvramSchemaSection.Option) -> some View {
        let listed = Set(NvramSchemaSection.Option.banks(value(option)))
        let banks = option.allBanks
        let rows = stride(from: 0, to: banks.count, by: Self.banksPerRow).map {
            Array(banks[$0..<min($0 + Self.banksPerRow, banks.count)])
        }
        return Grid(alignment: .leading, horizontalSpacing: 10, verticalSpacing: 4) {
            ForEach(rows, id: \.self) { row in
                GridRow {
                    ForEach(row, id: \.self) { bank in
                        Toggle("\(bank)", isOn: Binding(
                            get: { listed.contains(bank) },
                            set: { on in
                                act {
                                    set(option, NvramSchemaSection.Option.banks(
                                        value(option), setting: bank, listed: on))
                                }
                            }))
                            .toggleStyle(.checkbox)
                            .accessibilityLabel("\(option.label), bank \(bank)")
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
