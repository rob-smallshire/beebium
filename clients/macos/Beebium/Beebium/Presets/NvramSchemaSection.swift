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

import Foundation

/// The `nvram` section of describe-preset-schema: the start-up options a model's
/// firmware keeps in battery-backed memory and its `*CONFIGURE` command sets.
/// Present on a model with such memory (the Master 128, the Integra-B), absent
/// on one whose start-up options are keyboard links.
///
/// Everything a client shows comes from here -- which options there are, what
/// each is called and what it accepts -- so no firmware's vocabulary is
/// hard-coded in the client.
struct NvramSchemaSection: Codable {
    let type: String   // "nvram"
    let label: String
    let options: [Option]

    /// The options this section edits. One that another preset key owns (the
    /// Econet station) is edited where that key is, and refused under `nvram`.
    var editableOptions: [Option] { options.filter { $0.presetKey == nil } }

    /// One option of the firmware's vocabulary.
    struct Option: Codable, Identifiable {
        let key: String
        let label: String
        let kind: Kind
        /// What the memory holds before anything has been written. The server's
        /// seed for a particular machine can differ (the Integra-B's `tube`
        /// follows whether a coprocessor is fitted), so a seed resolved for the
        /// machine being built comes before this.
        let defaultValue: JSONValue
        var description: String?
        /// The values a `number` takes, or the banks a `banks` option lists.
        var ranges: [Range]?
        /// The names of a `number` option's values, where each has one a user
        /// reads ("9600 baud" for 7). The draft still holds the number.
        var values: [Choice]?
        /// The parts of a `numbers` option, in order.
        var numbers: [Part]?
        /// The values of a `flag` or a `choice`.
        var choices: [Choice]?
        /// A word a `number` option takes in place of a number.
        var none: Choice?
        /// The preset key that owns this option instead of `nvram.configure`.
        var presetKey: String?
        /// What the option's numbers stand for, when they name something else in
        /// the machine: "sideways_slot".
        var refersTo: String?

        /// Whether its numbers are offered by what is in the sideways slots.
        var namesSidewaysSlots: Bool { refersTo == "sideways_slot" }

        var id: String { key }

        enum CodingKeys: String, CodingKey {
            case key, label, kind, description, ranges, values, numbers, choices, none
            case defaultValue = "default"
            case presetKey = "preset_key"
            case refersTo = "refers_to"
        }
    }

    /// How an option is edited. A kind this client does not know is shown by name
    /// only, so that a newer server's option is not silently missing.
    enum Kind: Codable, Equatable {
        case flag, choice, number, numbers, banks
        case unknown(String)

        init(from decoder: Decoder) throws {
            let name = try decoder.singleValueContainer().decode(String.self)
            switch name {
            case "flag": self = .flag
            case "choice": self = .choice
            case "number": self = .number
            case "numbers": self = .numbers
            case "banks": self = .banks
            default: self = .unknown(name)
            }
        }

        func encode(to encoder: Encoder) throws {
            var container = encoder.singleValueContainer()
            switch self {
            case .flag: try container.encode("flag")
            case .choice: try container.encode("choice")
            case .number: try container.encode("number")
            case .numbers: try container.encode("numbers")
            case .banks: try container.encode("banks")
            case .unknown(let name): try container.encode(name)
            }
        }
    }

    struct Range: Codable, Equatable {
        let min: Int
        let max: Int
    }

    /// One number of a `numbers` option.
    struct Part: Codable {
        let name: String
        let ranges: [Range]

        /// The number's name within a sentence: "with coprocessor".
        var displayName: String { name.replacingOccurrences(of: "_", with: " ") }

        /// The name standing alone beside its control: "With coprocessor".
        var caption: String { displayName.prefix(1).uppercased() + displayName.dropFirst() }
    }

    struct Choice: Codable {
        let value: JSONValue
        var label: String?

        /// What the user reads: the label, or the value where there is none.
        var displayName: String { label ?? value.stringValue ?? value.intValue.map(String.init) ?? "" }
    }
}

// MARK: - Accepted numbers

extension Array where Element == NvramSchemaSection.Choice {
    /// These choices, with `number` offered last as itself when none has it.
    func including(_ number: Int) -> [NvramSchemaSection.Choice] {
        contains { $0.value.intValue == number }
            ? self : self + [NvramSchemaSection.Choice(value: .int(number))]
    }
}

extension Array where Element == NvramSchemaSection.Range {
    var allValues: [Int] { flatMap { Array<Int>($0.min...$0.max) } }

    func accept(_ value: Int) -> Bool {
        contains { $0.min <= value && value <= $0.max }
    }

    /// The whole number `text` gives when it lies in these ranges, else nil.
    func parse(_ text: String) -> Int? {
        guard let value = Int(text.trimmingCharacters(in: .whitespaces)),
              accept(value) else { return nil }
        return value
    }

    /// "from 0 to 7, or from 128 to 135".
    var phrase: String {
        map { $0.min == $0.max ? "\($0.min)" : "from \($0.min) to \($0.max)" }
            .joined(separator: ", or ")
    }

    /// Why `entry` was refused for the number called `name`.
    func refusal(of entry: String, for name: String) -> String {
        "\(name) must be a whole number \(phrase), so \u{201C}\(entry)\u{201D} was not accepted."
    }
}

// MARK: - Values

/// The configuration a draft describes: the options it gives, over the seed of
/// the machine being built. Only options that differ from the seed are kept in
/// the draft, so a preset says what its author chose and nothing else, and an
/// option left alone goes on following the seed when the machine changes.
struct NvramConfiguration {
    /// The seed for the machine being built, by option key.
    var seed: [String: JSONValue]

    func seedValue(_ option: NvramSchemaSection.Option) -> JSONValue {
        seed[option.key] ?? option.defaultValue
    }

    /// The value in force: the draft's, else the seed's.
    func value(_ option: NvramSchemaSection.Option, in nvram: MachineDraft.Nvram?) -> JSONValue {
        nvram?.configure[option.key] ?? seedValue(option)
    }

    /// `nvram` with the option set: recorded when it differs from the seed,
    /// removed when it does not.
    func setting(_ option: NvramSchemaSection.Option, to value: JSONValue,
                 in nvram: MachineDraft.Nvram?) -> MachineDraft.Nvram? {
        var result = nvram ?? MachineDraft.Nvram()
        result.configure[option.key] = value == seedValue(option) ? nil : value
        return result.nilIfEmpty
    }

    /// A resolved document's `nvram` with only what differs from the seed.
    /// resolve-preset writes every option, the seed's values filled in; keeping
    /// them all would fix the seed's values in the preset.
    func reducing(_ nvram: MachineDraft.Nvram?) -> MachineDraft.Nvram? {
        guard var result = nvram else { return nil }
        result.configure = result.configure.filter { $0.value != seed[$0.key] }
        if result.extra["bytes"] == .object([:]) { result.extra["bytes"] = nil }
        return result.nilIfEmpty
    }
}

extension NvramSchemaSection.Option {
    /// `value` as the numbers of a `numbers` option. One number stands for all.
    func integers(_ value: JSONValue) -> [Int] {
        let count = numbers?.count ?? 0
        switch value {
        case .int(let single):
            return Array(repeating: single, count: count)
        case .array(let values):
            let integers = values.compactMap(\.intValue)
            return integers.count == count ? integers : Array(repeating: integers.first ?? 0, count: count)
        default:
            return Array(repeating: 0, count: count)
        }
    }

    /// What a pop-up of a `number` option's named values offers while `current` is
    /// in force, or nil when its values have no names and it is edited as a number.
    /// A current value that has no name is offered last, as its number.
    func namedValues(showing current: Int) -> [NvramSchemaSection.Choice]? {
        guard let values, !values.isEmpty else { return nil }
        return values.including(current)
    }

    /// The banks a `banks` option can list.
    var allBanks: [Int] { (ranges ?? []).allValues }

    /// The list `value` with `bank` in it or not, in bank order.
    static func banks(_ value: JSONValue, setting bank: Int, listed: Bool) -> JSONValue {
        var banks = Set(Self.banks(value))
        if listed { banks.insert(bank) } else { banks.remove(bank) }
        return .array(banks.sorted().map { .int($0) })
    }

    static func banks(_ value: JSONValue) -> [Int] {
        guard case .array(let values) = value else { return [] }
        return values.compactMap(\.intValue)
    }
}

extension JSONValue {
    var intValue: Int? {
        if case .int(let value) = self { return value }
        return nil
    }

    var boolValue: Bool? {
        if case .bool(let value) = self { return value }
        return nil
    }

    var stringValue: String? {
        if case .string(let value) = self { return value }
        return nil
    }
}
