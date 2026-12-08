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

/// Tells same-named saved machines apart by where they live (#337).
///
/// A machine's name is its directory's leaf, so two machines saved under one
/// name in different folders look identical on the welcome cards and in window
/// titles. Given the directory paths of the machines that share a name, this
/// returns, for each, the shortest trailing folder path that distinguishes it:
/// the parent folder's name, or more of the path when the parents match too --
/// as the Finder's Open Recent menu disambiguates clashing documents. The home
/// folder shows as `~`.
///
/// Pure, so the rule is pinned by tests and shared in spirit with the Linux
/// client, which follows the same one. The caller groups machines by name and
/// passes one clashing group at a time; a lone path (a unique name) gets no
/// suffix.
enum MachineNameDisambiguation {

    /// A machine reduced to what disambiguation needs: a stable id, its name,
    /// and its directory path.
    struct Item<ID: Hashable> {
        let id: ID
        let name: String
        let dirpath: String
        init(id: ID, name: String, dirpath: String) {
            self.id = id
            self.name = name
            self.dirpath = dirpath
        }
    }

    /// Group `items` by name and give each the folder suffix that tells it from
    /// the others of its name, keyed by id. A name borne by one item gets no
    /// suffix (""), so unique names show no path; a shared name gets each item
    /// the shortest distinguishing trailing folder path (see `folderSuffixes`).
    static func suffixesByID<ID: Hashable>(_ items: [Item<ID>],
                                           home: String = NSHomeDirectory()) -> [ID: String] {
        var result: [ID: String] = [:]
        for (_, group) in Dictionary(grouping: items, by: { $0.name }) {
            if group.count < 2 {
                group.forEach { result[$0.id] = "" }
                continue
            }
            let suffixes = folderSuffixes(forDirpaths: group.map { $0.dirpath }, home: home)
            for item in group {
                result[item.id] = suffixes[item.dirpath] ?? ""
            }
        }
        return result
    }

    /// A window (or card) title from a name and its distinguishing suffix: the
    /// plain name when the suffix is empty, otherwise `name \u{2014} suffix` in
    /// the Finder's manner. Pure.
    static func title(name: String, suffix: String) -> String {
        suffix.isEmpty ? name : "\(name) \u{2014} \(suffix)"
    }

    /// The distinguishing folder suffix for each of `dirpaths`, keyed by the
    /// input path. One path (or none) yields an empty suffix -- there is nothing
    /// to tell apart. Otherwise each path gets the fewest trailing parent-folder
    /// components that make it unique within the group, joined with `/`, with the
    /// home folder rendered as `~`.
    ///
    /// `home` is injected for testability; in the app it is `NSHomeDirectory()`.
    static func folderSuffixes(forDirpaths dirpaths: [String],
                               home: String = NSHomeDirectory()) -> [String: String] {
        guard dirpaths.count > 1 else {
            return Dictionary(dirpaths.map { ($0, "") }, uniquingKeysWith: { a, _ in a })
        }

        // Each path's parent folder as display components (home folded to "~").
        let componentsByPath = Dictionary(
            dirpaths.map { ($0, parentDisplayComponents(forDirpath: $0, home: home)) },
            uniquingKeysWith: { a, _ in a })

        var result: [String: String] = [:]
        for path in dirpaths {
            guard let components = componentsByPath[path] else { continue }
            result[path] = shortestDistinguishingSuffix(
                components: components,
                against: componentsByPath.filter { $0.key != path }.map { $0.value })
        }
        return result
    }

    /// The fewest trailing components of `components` whose join is shared by no
    /// entry in `others`, joined with `/`. Grows from the immediate parent
    /// upward; falls back to the whole path if even that is not unique (two equal
    /// parent paths cannot occur for distinct machines, so this is only a guard).
    private static func shortestDistinguishingSuffix(components: [String],
                                                     against others: [[String]]) -> String {
        guard !components.isEmpty else { return "" }
        for k in 1...components.count {
            let suffix = components.suffix(k)
            let clash = others.contains { $0.suffix(k).elementsEqual(suffix) }
            if !clash {
                return suffix.joined(separator: "/")
            }
        }
        return components.joined(separator: "/")
    }

    /// The parent folder of a machine directory as display components: the path
    /// with the machine leaf (`<name>.beebium-machine`) removed, split into
    /// folder names, with the home folder rendered as the single component `~`
    /// and a folder under home as `~` followed by the rest. An absolute path
    /// outside home keeps its own components. The filesystem root is `/`.
    private static func parentDisplayComponents(forDirpath dirpath: String,
                                                home: String) -> [String] {
        let parent = URL(fileURLWithPath: dirpath).standardizedFileURL
            .deletingLastPathComponent().standardizedFileURL
        let parentPath = parent.path
        let homePath = URL(fileURLWithPath: home).standardizedFileURL.path

        if parentPath == homePath {
            return ["~"]
        }
        if !homePath.isEmpty, parentPath.hasPrefix(homePath + "/") {
            let relative = String(parentPath.dropFirst(homePath.count + 1))
            return ["~"] + splitPath(relative)
        }
        let components = splitPath(parentPath)
        return components.isEmpty ? ["/"] : components
    }

    private static func splitPath(_ path: String) -> [String] {
        path.split(separator: "/").map(String.init)
    }
}
