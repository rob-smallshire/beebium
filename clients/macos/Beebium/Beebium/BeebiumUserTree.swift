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

/// The macOS client's corner of the per-user suite tree (#374).
///
/// Under the suite root R -- `~/Library/Application Support/Beebium`, or the
/// path in `BEEBIUM_USER_DIRPATH` when that is set -- the server keeps its own
/// entries at the root of R and each client owns `R/clients/<name>/`, so the
/// server and the clients never write over each other's files. This client is
/// `R/clients/gui/`.
///
/// This one type owns the directory names and the two directory functions the
/// app writes through (the suite root, used by the migration, and this client's
/// own directory, used for mapping files), so nothing composes these paths from
/// string literals anywhere else. The app writes no cache files today
/// (thumbnails and preset drafts go to the system temporary directory; recent
/// discs and tapes live in UserDefaults), so there is no Caches function here;
/// a cache file, if one is ever added, belongs under `<Caches>/Beebium/clients/gui/`.
///
/// UserDefaults are untouched by this: they are the platform's preferences store
/// and already disjoint between the server and the clients.
///
/// The app does not read the server's own entries at the root of R (`presets/`,
/// `discs/`, `machines/`) through these paths: it reaches them through the
/// server's RPCs and CLI, which report their own paths, as the local-server
/// gating requires.
enum BeebiumUserTree {
    /// The suite directory name under Application Support (and Caches).
    static let suiteName = "Beebium"
    /// The directory grouping the clients' own per-user directories.
    static let clientsComponent = "clients"
    /// This client's name within `clients/`.
    static let guiClientName = "gui"
    /// The directory of user keyboard-mapping files within this client's directory.
    static let keyboardMappingsName = "KeyboardMappings"
    /// The environment variable that replaces the suite root R when set.
    static let userDirpathEnvironmentKey = "BEEBIUM_USER_DIRPATH"

    /// The suite root R: the path in `BEEBIUM_USER_DIRPATH` when it is set and
    /// non-empty, otherwise `<Application Support>/Beebium`.
    static func suiteRoot(environment: [String: String] = ProcessInfo.processInfo.environment,
                          fileManager: FileManager = .default) -> URL {
        if let override = environment[userDirpathEnvironmentKey], !override.isEmpty {
            return URL(fileURLWithPath: override, isDirectory: true)
        }
        let appSupport = fileManager.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!
        return appSupport.appendingPathComponent(suiteName, isDirectory: true)
    }

    /// Whether the suite root is an explicit one chosen through the environment,
    /// in which case the caller owns its layout and the migration does nothing.
    static func isUsingCustomRoot(environment: [String: String] = ProcessInfo.processInfo.environment) -> Bool {
        if let override = environment[userDirpathEnvironmentKey], !override.isEmpty { return true }
        return false
    }

    /// This client's directory: `R/clients/gui`.
    static func guiClientDirectory(environment: [String: String] = ProcessInfo.processInfo.environment,
                                   fileManager: FileManager = .default) -> URL {
        suiteRoot(environment: environment, fileManager: fileManager)
            .appendingPathComponent(clientsComponent, isDirectory: true)
            .appendingPathComponent(guiClientName, isDirectory: true)
    }

    /// This client's keyboard-mappings directory: `R/clients/gui/KeyboardMappings`.
    static func keyboardMappingsDirectory(environment: [String: String] = ProcessInfo.processInfo.environment,
                                          fileManager: FileManager = .default) -> URL {
        guiClientDirectory(environment: environment, fileManager: fileManager)
            .appendingPathComponent(keyboardMappingsName, isDirectory: true)
    }

    /// What the one-time keyboard-mappings migration did, for logging and tests.
    enum KeyboardMappingsMigration: Equatable {
        /// An explicit suite root was chosen through the environment; nothing moved.
        case skippedCustomRoot
        /// The new directory already existed; nothing moved (the old one, if any,
        /// was left in place).
        case destinationExists
        /// There was no old directory to move.
        case nothingToMigrate
        /// The old directory was moved to the new place.
        case moved
        /// The old directory disappeared between the check and the move; benign.
        case sourceVanished
        /// The move failed for some other reason; the old directory was left alone.
        case failed(String)
    }

    /// Move a pre-#374 `R/KeyboardMappings` to `R/clients/gui/KeyboardMappings`
    /// once, before the mappings are read. Call this at launch.
    ///
    /// - When an explicit suite root is in effect (`BEEBIUM_USER_DIRPATH` set),
    ///   this does nothing: that layout is the caller's to arrange.
    /// - It never overwrites: if the new directory already exists, the old one is
    ///   left in place (and logged when both exist), so a hand-made or
    ///   already-migrated directory is never lost.
    /// - It tolerates the old directory disappearing between the existence check
    ///   and the move.
    /// - It removes nothing else: only this one directory is carried over.
    @discardableResult
    static func migrateLegacyKeyboardMappings(
        suiteRoot: URL,
        isCustomRoot: Bool,
        fileManager: FileManager = .default,
        log: (String) -> Void = { NSLog("[BeebiumUserTree] %@", $0) }
    ) -> KeyboardMappingsMigration {
        guard !isCustomRoot else { return .skippedCustomRoot }

        let oldDirectory = suiteRoot.appendingPathComponent(keyboardMappingsName, isDirectory: true)
        let newDirectory = suiteRoot
            .appendingPathComponent(clientsComponent, isDirectory: true)
            .appendingPathComponent(guiClientName, isDirectory: true)
            .appendingPathComponent(keyboardMappingsName, isDirectory: true)

        if fileManager.fileExists(atPath: newDirectory.path) {
            if fileManager.fileExists(atPath: oldDirectory.path) {
                log("both \(oldDirectory.path) and \(newDirectory.path) exist; "
                    + "leaving the old keyboard mappings in place")
            }
            return .destinationExists
        }

        guard fileManager.fileExists(atPath: oldDirectory.path) else { return .nothingToMigrate }

        do {
            try fileManager.createDirectory(at: newDirectory.deletingLastPathComponent(),
                                            withIntermediateDirectories: true)
            try fileManager.moveItem(at: oldDirectory, to: newDirectory)
            return .moved
        } catch {
            // The old directory may have been removed between the check above and
            // the move; that is benign, since there is then nothing to carry over.
            if !fileManager.fileExists(atPath: oldDirectory.path),
               !fileManager.fileExists(atPath: newDirectory.path) {
                return .sourceVanished
            }
            log("could not move \(oldDirectory.path) to \(newDirectory.path): "
                + error.localizedDescription)
            return .failed(error.localizedDescription)
        }
    }
}
