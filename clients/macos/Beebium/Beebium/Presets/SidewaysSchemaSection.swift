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

/// Sideways ROM/RAM bank section from the `describe-preset-schema` CLI command.
///
/// Describes the machine's physical sideways sockets and the ROMs it installs
/// by default. Frontends use this to present a socket grid (the Memory tab)
/// that reflects the real hardware, including the Model B's address aliasing.
struct SidewaysSchemaSection: Codable {
    let type: String  // "sideways_bank"
    let hasAliasing: Bool
    let sockets: [SidewaysSocketSchema]
    let defaultRoms: [SidewaysDefaultRom]

    enum CodingKeys: String, CodingKey {
        case type
        case hasAliasing = "has_aliasing"
        case sockets
        case defaultRoms = "default_roms"
    }
}

/// One physical sideways socket.
///
/// On a stock Model B, partial address decoding makes a single socket answer
/// four slot numbers (e.g. IC52 -> 0, 4, 8, 12); on a ROM/RAM board each socket
/// is wired to one slot. The MOS scans slots high to low at boot, so a socket's
/// effective priority is the highest slot number it answers.
struct SidewaysSocketSchema: Codable, Identifiable {
    let label: String           // e.g. "IC52" or "Slot 7"
    let slots: [Int]            // logical slot numbers wired to this socket
    let capabilities: [String]  // any of "rom", "ram", "empty", "write_protect"
    let runtimeConfigurable: Bool
    /// The attachment point whose cartridge provides this socket (e.g.
    /// "cartridge-rear"), when the socket does not exist until a cartridge is
    /// fitted there; nil for an ordinary motherboard socket. Named apart from an
    /// attachment point's own `provided_by` list: this is a single point id.
    /// When set, the socket's own `capabilities` are only "empty" (there is no
    /// ROM socket without the cartridge); the fitted cartridge's manifest
    /// contributes the editable capabilities. See spec 5.9, issues #300/#301.
    var providedByPoint: String? = nil

    /// A stable identity unique within a machine's sockets. The server
    /// de-duplicates socket labels (a B+ has two "IC35" sockets; a cartridge's
    /// two banks are both "Rear cartridge"), so the identity is the socket's own
    /// slots, which never repeat. Falls back to the label for the degenerate case
    /// of a socket with no slots.
    var id: String {
        slots.isEmpty ? label : "slots:" + slots.map(String.init).joined(separator: "-")
    }

    /// Whether a cartridge, fitted at `providedByPoint`, provides this socket.
    var isCartridgeProvided: Bool { providedByPoint != nil }

    /// Effective boot priority: the highest slot number the socket answers.
    /// A higher number wins the language-ROM selection at reset.
    var priority: Int { slots.max() ?? 0 }

    /// Slot number used to address this socket on the CLI (`--sideways`). Any
    /// wired slot resolves to the same socket; the highest matches the priority.
    var representativeSlot: Int { slots.max() ?? (slots.first ?? 0) }

    var supportsRom: Bool { capabilities.contains("rom") }
    var supportsRam: Bool { capabilities.contains("ram") }
    var supportsEmpty: Bool { capabilities.contains("empty") }
    /// The socket has a RAM write-protect switch: only then may the write-protect
    /// control be offered (and only while the slot is RAM). Absent for sideways
    /// RAM with no such switch, e.g. the B+ 128K SRAM banks.
    var supportsWriteProtect: Bool { capabilities.contains("write_protect") }

    enum CodingKeys: String, CodingKey {
        case label, slots, capabilities
        case runtimeConfigurable = "runtime_configurable"
        case providedByPoint = "provided_by_point"
    }
}

/// A ROM the machine installs by default unless a preset or `--sideways`
/// overrides the slot.
struct SidewaysDefaultRom: Codable {
    let slot: Int
    let image: String
    let role: String  // e.g. "language", "filing"
}
