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

import XCTest
@testable import Beebium

/// The per-user tree names and paths, and the one-time keyboard-mappings move,
/// exercised on a temporary root so nothing touches the real user directory (#374).
final class BeebiumUserTreeTests: XCTestCase {

    private var rootDirpath: URL!

    override func setUpWithError() throws {
        rootDirpath = URL(fileURLWithPath: NSTemporaryDirectory(), isDirectory: true)
            .appendingPathComponent("BeebiumUserTreeTests-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: rootDirpath, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        try? FileManager.default.removeItem(at: rootDirpath)
        rootDirpath = nil
    }

    // MARK: - Path type

    func testNamesAreTheAgreedComponents() {
        XCTAssertEqual(BeebiumUserTree.suiteName, "Beebium")
        XCTAssertEqual(BeebiumUserTree.clientsComponent, "clients")
        XCTAssertEqual(BeebiumUserTree.guiClientName, "gui")
        XCTAssertEqual(BeebiumUserTree.keyboardMappingsName, "KeyboardMappings")
        XCTAssertEqual(BeebiumUserTree.userDirpathEnvironmentKey, "BEEBIUM_USER_DIRPATH")
    }

    func testSuiteRootHonoursTheEnvironmentOverride() {
        let root = BeebiumUserTree.suiteRoot(
            environment: ["BEEBIUM_USER_DIRPATH": "/tmp/custom-beebium"])
        XCTAssertEqual(root.standardizedFileURL.path, "/tmp/custom-beebium")
        XCTAssertTrue(BeebiumUserTree.isUsingCustomRoot(
            environment: ["BEEBIUM_USER_DIRPATH": "/tmp/custom-beebium"]))
    }

    func testEmptyOverrideIsNotACustomRoot() {
        // An empty value falls back to the default root, as if unset.
        XCTAssertFalse(BeebiumUserTree.isUsingCustomRoot(environment: ["BEEBIUM_USER_DIRPATH": ""]))
        let defaultRoot = BeebiumUserTree.suiteRoot(environment: [:])
        XCTAssertEqual(defaultRoot.lastPathComponent, "Beebium")
        XCTAssertTrue(defaultRoot.deletingLastPathComponent().path.hasSuffix("Application Support"))
    }

    func testClientDirectoriesHangOffTheSuiteRoot() {
        let environment = ["BEEBIUM_USER_DIRPATH": rootDirpath.path]
        XCTAssertEqual(
            BeebiumUserTree.guiClientDirectory(environment: environment).standardizedFileURL,
            rootDirpath.appendingPathComponent("clients/gui", isDirectory: true).standardizedFileURL)
        XCTAssertEqual(
            BeebiumUserTree.keyboardMappingsDirectory(environment: environment).standardizedFileURL,
            rootDirpath.appendingPathComponent("clients/gui/KeyboardMappings", isDirectory: true)
                .standardizedFileURL)
    }

    // MARK: - Migration

    private var oldDirpath: URL { rootDirpath.appendingPathComponent("KeyboardMappings", isDirectory: true) }
    private var newDirpath: URL {
        rootDirpath.appendingPathComponent("clients/gui/KeyboardMappings", isDirectory: true)
    }

    private func seedOldMapping(named filename: String = "mine.json",
                                contents: String = "{}") throws {
        try FileManager.default.createDirectory(at: oldDirpath, withIntermediateDirectories: true)
        try contents.write(to: oldDirpath.appendingPathComponent(filename),
                           atomically: true, encoding: .utf8)
    }

    func testCustomRootSkipsTheMove() throws {
        try seedOldMapping()
        let outcome = BeebiumUserTree.migrateLegacyKeyboardMappings(
            suiteRoot: rootDirpath, isCustomRoot: true)
        XCTAssertEqual(outcome, .skippedCustomRoot)
        // Nothing was moved: the old directory is untouched, the new one absent.
        XCTAssertTrue(FileManager.default.fileExists(atPath: oldDirpath.path))
        XCTAssertFalse(FileManager.default.fileExists(atPath: newDirpath.path))
    }

    func testNothingToMigrateWhenNoOldDirectory() {
        let outcome = BeebiumUserTree.migrateLegacyKeyboardMappings(
            suiteRoot: rootDirpath, isCustomRoot: false)
        XCTAssertEqual(outcome, .nothingToMigrate)
        XCTAssertFalse(FileManager.default.fileExists(atPath: newDirpath.path))
    }

    func testMovesOldDirectoryToTheNewPlace() throws {
        try seedOldMapping(named: "custom.json", contents: "{\"a\":1}")
        let outcome = BeebiumUserTree.migrateLegacyKeyboardMappings(
            suiteRoot: rootDirpath, isCustomRoot: false)
        XCTAssertEqual(outcome, .moved)
        // The file is now under the new directory, and the old directory is gone.
        let movedFile = newDirpath.appendingPathComponent("custom.json")
        XCTAssertEqual(try String(contentsOf: movedFile, encoding: .utf8), "{\"a\":1}")
        XCTAssertFalse(FileManager.default.fileExists(atPath: oldDirpath.path))
    }

    func testNeverOverwritesAnExistingNewDirectory() throws {
        try seedOldMapping(named: "old.json", contents: "old")
        try FileManager.default.createDirectory(at: newDirpath, withIntermediateDirectories: true)
        try "new".write(to: newDirpath.appendingPathComponent("kept.json"),
                        atomically: true, encoding: .utf8)

        var logged: [String] = []
        let outcome = BeebiumUserTree.migrateLegacyKeyboardMappings(
            suiteRoot: rootDirpath, isCustomRoot: false, log: { logged.append($0) })

        XCTAssertEqual(outcome, .destinationExists)
        // The new directory is untouched and the old directory is left in place.
        XCTAssertTrue(FileManager.default.fileExists(
            atPath: newDirpath.appendingPathComponent("kept.json").path))
        XCTAssertTrue(FileManager.default.fileExists(
            atPath: oldDirpath.appendingPathComponent("old.json").path))
        XCTAssertEqual(logged.count, 1, "a conflict between old and new should be logged once")
    }

    func testIsIdempotentAfterAMove() throws {
        try seedOldMapping()
        XCTAssertEqual(
            BeebiumUserTree.migrateLegacyKeyboardMappings(suiteRoot: rootDirpath, isCustomRoot: false),
            .moved)
        // A second launch finds the new directory present and the old one gone:
        // nothing moves, and no conflict is logged (only the new side exists).
        var logged: [String] = []
        XCTAssertEqual(
            BeebiumUserTree.migrateLegacyKeyboardMappings(
                suiteRoot: rootDirpath, isCustomRoot: false, log: { logged.append($0) }),
            .destinationExists)
        XCTAssertTrue(logged.isEmpty)
    }
}
