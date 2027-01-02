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

/// Turns the server's `list-presets` rows into the system and user preset
/// lists the UI shows. Each row is paired with the executable that owns its
/// model -- `beebium-<model>` under the servers directory, or the listing
/// executable for a row that names no model -- which later schema, resolve and
/// launch calls go through. A row whose owning executable is not present in
/// this build is skipped, being a preset the app cannot run.
///
/// The lists come out in the order every view shows them
/// (client-specification.md 5.1): the built-in base machines, then the other
/// built-ins, then the user's presets, each group sorted by name.
enum PresetCatalog {
    struct Result: Equatable {
        var system: [MachinePreset] = []
        var user: [MachinePreset] = []
        /// Ids of rows dropped because their owning executable is absent.
        var skipped: [String] = []
    }

    /// Map `rows` to presets. Pure given its two lookups, so it is testable
    /// without running a server:
    /// - `executableExists`: whether a server executable path is runnable.
    /// - `modelDisplayName`: the model's human display name (e.g. "BBC Model
    ///   B") for a row, "" when it cannot be determined. Shown only as the
    ///   "Based on" label; the preset's own `name` comes from the row.
    static func build(
        rows: [PresetListing],
        serversDirpath: String,
        listingExecutablePath: String,
        executableExists: (String) -> Bool,
        modelDisplayName: (PresetListing) -> String
    ) -> Result {
        var result = Result()
        for row in rows {
            let executablePath = row.model.map { "\(serversDirpath)/beebium-\($0)" } ?? listingExecutablePath
            guard executableExists(executablePath) else {
                result.skipped.append(row.id)
                continue
            }
            let preset = MachinePreset(
                id: UUID(),
                presetId: row.id,
                name: row.name,
                coreExecutablePath: executablePath,
                presetFilepath: row.filepath,
                modelId: row.model,
                facets: row.facets?.byKey ?? [:],
                keywords: row.keywords ?? [],
                source: row.source == "user" ? .userPreset : .systemPreset,
                machineDescription: row.machineDescription,
                modelName: modelDisplayName(row),
                modelDescription: row.description,
                releaseDate: row.releaseDate,
                hasThumbnail: row.thumbnail,
                isBase: row.base ?? false
            )
            if preset.source == .userPreset {
                result.user.append(preset)
            } else {
                result.system.append(preset)
            }
        }
        result.system = groups(result.system).flatMap { $0 }
        result.user = groups(result.user).flatMap { $0 }
        return result
    }

    /// `presets` divided into the groups the views separate: the built-in base
    /// machines, the other built-ins and the user's presets, each in natural,
    /// case-insensitive order by name ("64K" before "128K"). An empty group is
    /// left out.
    static func groups(_ presets: [MachinePreset]) -> [[MachinePreset]] {
        let builtIn = presets.filter(\.isSystemProvided)
        return [
            builtIn.filter(\.isBase),
            builtIn.filter { !$0.isBase },
            presets.filter { !$0.isSystemProvided },
        ]
        .filter { !$0.isEmpty }
        .map { $0.sorted(by: precedes) }
    }

    /// Name order, with the preset id deciding between presets of the same name.
    ///
    /// The options are spelled out rather than left to localizedStandardCompare,
    /// which on macOS 14 answers differently from one call to the next for names
    /// that differ in both case and number, putting "Station 10" before "station 9".
    private static func precedes(_ lhs: MachinePreset, _ rhs: MachinePreset) -> Bool {
        switch lhs.name.compare(
            rhs.name, options: [.caseInsensitive, .numeric, .widthInsensitive],
            range: nil, locale: .current) {
        case .orderedAscending: return true
        case .orderedDescending: return false
        case .orderedSame: return lhs.presetId < rhs.presetId
        }
    }
}
