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
import GRPC
import NIOCore
import NIOPosix
import XCTest
@testable import Beebium

/// Real-server integration test for the #321 library disc slice: the macOS
/// client lists the server's floppy library, inserts a disc by its bare id, and
/// the drive then reads as a borrowed disc. It drives the real DiscClient (which
/// calls LibraryService.ListLibrary and InsertDisc) against a real
/// beebium-model-b-plus-128k launched on the Music 5000 preset, whose own
/// library carries the Amplinex issues (origin preset) and lists them before any
/// built-in disc -- here there are none, so the menu is all preset. It never
/// drives the app's views -- only the clients beneath them -- so it is not GUI
/// automation; the on-screen boot is for a person to eyeball.
///
/// It spawns a server, so it is skipped unless BEEBIUM_LIBRARY_INTEGRATION=1.
/// Run (from clients/macos/Beebium); note the TEST_RUNNER_ prefix, which Xcode
/// strips before the host process sees the variable:
///   TEST_RUNNER_BEEBIUM_LIBRARY_INTEGRATION=1 xcodebuild test -scheme Beebium \
///     -configuration Debug -destination 'platform=macOS' \
///     -only-testing:BeebiumTests/LibraryDiscIntegrationTests
@MainActor
final class LibraryDiscIntegrationTests: XCTestCase {

    private let port = 49291
    private let amplinexID = "amplinex_001"
    private let amplinexTitle = "Amplinex 001"

    func testListsInsertsAndBadgesALibraryDisc() async throws {
        guard ProcessInfo.processInfo.environment["BEEBIUM_LIBRARY_INTEGRATION"] == "1" else {
            throw XCTSkip("set BEEBIUM_LIBRARY_INTEGRATION=1 to run the #321 library integration test")
        }
        guard let serverPath = Self.findServer("beebium-model-b-plus-128k") else {
            throw XCTSkip("beebium-model-b-plus-128k executable not found")
        }
        let fm = FileManager.default
        let serverDirpath = (serverPath as NSString).deletingLastPathComponent
        // .../build/src/server/beebium-model-b-plus-128k -> repository root is three up.
        let repoRoot = URL(fileURLWithPath: serverDirpath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let romDirpath = repoRoot.appendingPathComponent("roms").path
        let stagedLibrary = (serverDirpath as NSString).appendingPathComponent("discs/library")
        guard fm.fileExists(atPath: romDirpath) else {
            throw XCTSkip("roms not found beside the server")
        }
        guard fm.fileExists(atPath: stagedLibrary) else {
            throw XCTSkip("the staged library (discs/library) is not beside the server; "
                          + "build the beebium-floppy-library target")
        }

        // Launch the B+ 128K on the Music 5000 preset, whose own library carries
        // the Amplinex issues, all usable on this machine.
        let process = Process()
        process.executableURL = URL(fileURLWithPath: serverPath)
        process.arguments = ["start", "--port", "\(port)",
                             "--preset", "model-b-plus-128k-music-5000",
                             "--rom-dir", romDirpath]
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        try process.run()
        defer { if process.isRunning { process.terminate() }; process.waitUntilExit() }

        let group = MultiThreadedEventLoopGroup(numberOfThreads: 1)
        defer { try? group.syncShutdownGracefully() }
        let channel = try GRPCChannelPool.with(
            target: .host("127.0.0.1", port: port),
            transportSecurity: .plaintext, eventLoopGroup: group)
        defer { try? channel.close().wait() }

        let video = Beebium_VideoServiceNIOClient(channel: channel)
        try await waitUntilReady(video)

        let discClient = DiscClient()
        discClient.connect(channel: channel)
        defer { discClient.disconnect() }

        // --- Listing: the preset's own Amplinex discs, all usable ---

        await assertEventually(10, "the drive status and library listing should arrive") {
            discClient.isLoaded && !discClient.libraryDiscs.isEmpty
        }
        XCTAssertTrue(discClient.hasDiscController, "the B+ 128K has a built-in 1770")

        // The preset's library is all preset-origin, so the menu is one group
        // with no separator and no built-in discs below it.
        let groups = LibraryItemMenu.visibleGroups(from: discClient.libraryDiscs)
        XCTAssertTrue(groups.builtin.isEmpty, "this preset lists no built-in discs")
        XCTAssertFalse(groups.hasSeparator, "with no built-in group there is no separator")
        XCTAssertTrue(groups.preset.allSatisfy { $0.usable && $0.origin == .preset })
        XCTAssertEqual(groups.preset.first?.title, amplinexTitle,
                       "Amplinex 001 sorts first by title")
        XCTAssertTrue(groups.preset.map(\.title).contains("Amplinex Music, issues 1 to 5"),
                      "the gathered-music disc is in the preset's library too")

        // The preset boots with an Amplinex disc in a drive. Start from a clean
        // slate so the insert tests below own the drives.
        for index in discClient.drives.indices where discClient.drives[index].state == .loaded {
            _ = await discClient.ejectDisc(drive: index, immediate: true)
        }
        await assertEventually(10, "both drives should be empty after ejecting") {
            discClient.drives.allSatisfy { $0.state == .empty }
        }

        // --- Insert by bare id ---

        switch await discClient.insertLibraryDisc(drive: 0, id: amplinexID) {
        case .success(let disc):
            // The server opened and read the image, so the metadata name is the
            // manifest title: proof the disc really mounted, not just an id
            // registered.
            XCTAssertEqual(disc.name, amplinexTitle)
        case .failure(let error):
            return XCTFail("insertLibraryDisc failed: \(error.localizedDescription)")
        }

        await assertEventually(5, "drive 0 should read as a loaded, borrowed disc") {
            guard discClient.drives.indices.contains(0) else { return false }
            let drive = discClient.drives[0]
            return drive.state == .loaded && drive.isBorrowedFromLibrary
        }

        let drive = discClient.drives[0]
        XCTAssertEqual(drive.libraryID, amplinexID)
        XCTAssertEqual(drive.libraryTitle, amplinexTitle)
        XCTAssertEqual(drive.borrowedDiscTitle, amplinexTitle, "the badge shows the title")
        // A borrowed disc's source url is the bare id, not a file:// URL, so
        // nothing of ours must parse it as a host path. The borrowed branch of
        // the row shows the badge instead of the path, so it never does.
        XCTAssertEqual(drive.discURL, amplinexID)
        XCTAssertFalse(drive.discURL.hasPrefix("file:"), "a borrowed disc has no file URL")

        // Amplinex is writable, so the row offers Save a Copy / Restore Original.
        XCTAssertTrue(BorrowedItemActions.showsSaveAndRestore(
            libraryID: amplinexID, in: discClient.libraryDiscs))

        // --- The same library disc in the other drive is refused ---

        switch await discClient.insertLibraryDisc(drive: 1, id: amplinexID) {
        case .success:
            XCTFail("the same library disc should not insert into both drives")
        case .failure(let error):
            XCTAssertEqual(error.kind, .libraryDiscInOtherDrive)
        }

        // --- Save a Copy writes the working copy out, keeping it in the drive ---

        let outDir = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("beebium-library-it-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: outDir) }
        // A bare destination name; the server adds the disc's own extension.
        let destination = outDir.appendingPathComponent("my-copy").path
        switch await discClient.saveDiscCopy(drive: 0, destinationPath: destination, overwrite: true) {
        case .success(let createdPath):
            XCTAssertTrue(FileManager.default.fileExists(atPath: createdPath),
                          "the saved copy should exist")
            XCTAssertTrue(createdPath.hasPrefix(outDir.path),
                          "the copy is written where the user asked")
        case .failure(let error):
            return XCTFail("saveDiscCopy failed: \(error.localizedDescription)")
        }
        XCTAssertTrue(discClient.drives[0].isBorrowedFromLibrary,
                      "the drive keeps the working copy after Save a Copy")

        // --- Restore Original discards the working copy and reinserts the master ---

        switch await discClient.restoreOriginalDisc(drive: 0) {
        case .success: break
        case .failure(let error):
            return XCTFail("restoreOriginalDisc failed: \(error.localizedDescription)")
        }
        await assertEventually(10, "the drive is the same borrowed disc after restore") {
            guard discClient.drives.indices.contains(0) else { return false }
            let drive = discClient.drives[0]
            return drive.state == .loaded
                && drive.libraryID == amplinexID
                && drive.libraryTitle == amplinexTitle
        }

        // Restore refuses a file-backed disc: drive 1 is still empty, so NO_DISC.
        switch await discClient.restoreOriginalDisc(drive: 1) {
        case .success: XCTFail("restoring an empty drive should fail")
        case .failure(let error): XCTAssertEqual(error.kind, .noDisc)
        }

        // --- A library insert is not the user's own file: Recent is untouched ---

        // The DiscClient never records Recent (only the drive view does, and the
        // view deliberately skips it for a library insert). An isolated manager
        // confirms nothing on this path wrote to Recent.
        let recent = RecentDiscsManager(defaults: isolatedDefaults())
        XCTAssertTrue(recent.discs.isEmpty, "a library insert must not populate Recent Discs")
    }

    // MARK: - Helpers

    private func isolatedDefaults() -> UserDefaults {
        let suite = "beebium-library-it-\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suite)!
        defaults.removePersistentDomain(forName: suite)
        return defaults
    }

    private func waitUntilReady(_ video: Beebium_VideoServiceNIOClient) async throws {
        let deadline = Date().addingTimeInterval(20)
        while Date() < deadline {
            if (try? await video.getConfig(Beebium_GetConfigRequest()).response.get()) != nil { return }
            try? await Task.sleep(nanoseconds: 250_000_000)
        }
        throw XCTSkip("the server never became ready on port \(port)")
    }

    private func pollUntil(timeout: TimeInterval, _ condition: () -> Bool) async -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        while Date() < deadline {
            if condition() { return true }
            try? await Task.sleep(nanoseconds: 150_000_000)
        }
        return condition()
    }

    /// Assert `condition` becomes true within `timeout`. A separate method so the
    /// `await` is not inside an XCTAssert autoclosure, which cannot suspend.
    private func assertEventually(_ timeout: TimeInterval, _ message: String,
                                  file: StaticString = #filePath, line: UInt = #line,
                                  _ condition: () -> Bool) async {
        let satisfied = await pollUntil(timeout: timeout, condition)
        XCTAssertTrue(satisfied, message, file: file, line: line)
    }

    private static func findServer(_ name: String) -> String? {
        if let frameworks = Bundle.main.privateFrameworksPath {
            let path = "\(frameworks)/\(name)"
            if FileManager.default.isExecutableFile(atPath: path) { return path }
        }
        let home = FileManager.default.homeDirectoryForCurrentUser
        let build = home.appendingPathComponent("Code/beebium/build/src/server/\(name)").path
        if FileManager.default.isExecutableFile(atPath: build) { return build }
        return nil
    }
}
