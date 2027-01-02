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

/// A machine preset representing a configuration that can be used to launch an emulator.
///
/// System presets are auto-discovered from preset files in the presets/ directory.
/// User presets are custom configurations created by users and can be edited.
struct MachinePreset: Identifiable, Hashable {
    /// The origin of a preset.
    enum Source: Hashable {
        /// System-provided preset: a .beebium-preset archive in the presets directory.
        case systemPreset
        /// User-created preset from ~/Library/Application Support/...
        case userPreset
    }

    let id: UUID
    /// The CLI preset ID (slug derived from name, e.g., "bbc-model-b-with-acorn-dfs")
    let presetId: String
    var name: String
    let coreExecutablePath: String
    /// Path to the preset file on disk
    let presetFilepath: String
    /// The server model id this preset runs on (e.g. "model-b-plus-128k"), from
    /// the `list-presets` row. Optional, since a row may name no model.
    var modelId: String? = nil
    /// The server's facet values for this preset, keyed by facet (model,
    /// coprocessor, disc_controller, network, storage, peripherals). Used to
    /// search the catalogue; the client derives none of it.
    var facets: [String: [String]] = [:]
    /// The server's search keywords for this preset (family names and synonyms its
    /// values do not spell), also searched.
    var keywords: [String] = []
    let source: Source
    /// The preset's own `machine_description` template, if it declares one (e.g.
    /// "Station {econet-station} (AUN, Model B)"), rendered by the server into
    /// the machine's description (its window subtitle). nil when the preset has
    /// none, which means no subtitle.
    let machineDescription: String?
    let modelName: String
    let modelDescription: String?
    /// Release date as the preset gives it, format: YYYY, YYYY-MM, or YYYY-MM-DD
    let releaseDate: String?
    /// Whether the server has a thumbnail to write for this preset (the
    /// listing's `thumbnail` flag). When false the thumbnail cache shows the
    /// placeholder without asking the server for an image that is not there.
    let hasThumbnail: Bool
    /// Whether the server marks this preset a base machine: the plainest one of
    /// its model or board, listed before the other built-ins.
    var isBase: Bool = false

    /// Whether this is a system-provided preset (not user-created).
    var isSystemProvided: Bool { source == .systemPreset }

    /// Whether this preset can be edited by the user.
    var isEditable: Bool { source == .userPreset }

    static func == (lhs: MachinePreset, rhs: MachinePreset) -> Bool {
        lhs.id == rhs.id
    }

    func hash(into hasher: inout Hasher) {
        hasher.combine(id)
    }
}
