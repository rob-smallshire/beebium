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
import Combine

/// The open windows that show a *saved* machine, so a window title can tell two
/// of the same name apart by folder (#337).
///
/// Only saved machines are tracked: a transient machine (and a saved one whose
/// name no window else shares) keeps its plain title. Each window registers its
/// machine's name and directory under a stable token; when two or more open
/// saved machines share a name, each title gains the shortest trailing folder
/// path that distinguishes it (the same rule as the welcome cards,
/// `MachineNameDisambiguation`). The clash ends as soon as a window closes or
/// becomes transient, and the titles revert -- the registry publishes, and the
/// windows recompute.
@MainActor
final class OpenMachineRegistry: ObservableObject {
    static let shared = OpenMachineRegistry()

    struct Entry: Equatable {
        let name: String
        let dirpath: String
    }

    /// Open saved machines, keyed by a per-window token. Published so titles
    /// recompute when a window opens, closes, is renamed or moved.
    @Published private(set) var entries: [ObjectIdentifier: Entry] = [:]

    init() {}

    /// Record (or update) that a window shows a saved machine. A no-op when the
    /// entry is unchanged, so an idle status refresh does not churn the title.
    func setSavedMachine(token: ObjectIdentifier, name: String, dirpath: String) {
        let entry = Entry(name: name, dirpath: dirpath)
        guard entries[token] != entry else { return }
        entries[token] = entry
    }

    /// Forget a window's machine: it closed, disconnected, or went transient.
    func remove(token: ObjectIdentifier) {
        guard entries[token] != nil else { return }
        entries.removeValue(forKey: token)
    }

    /// The folder suffix that tells a saved machine from the other open saved
    /// machines of the same name, or "" when its name is unique among them --
    /// in which case the title stays the plain name.
    func disambiguationSuffix(name: String, dirpath: String) -> String {
        let clashingDirpaths = Set(entries.values.filter { $0.name == name }.map { $0.dirpath })
        guard clashingDirpaths.count > 1 else { return "" }
        return MachineNameDisambiguation.folderSuffixes(forDirpaths: Array(clashingDirpaths))[dirpath] ?? ""
    }

    /// The window title for a saved machine: the plain name, plus the
    /// distinguishing folder when its name clashes with another open window's.
    func title(name: String, dirpath: String) -> String {
        MachineNameDisambiguation.title(
            name: name, suffix: disambiguationSuffix(name: name, dirpath: dirpath))
    }
}
