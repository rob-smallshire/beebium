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

import CryptoKit
import Foundation
import GRPC
import NIOCore
import NIOPosix
import XCTest
@testable import Beebium

/// Real-server integration test for the #321 tape library: the macOS client
/// lists the server's tape library, inserts a tape by its bare id, badges it as
/// borrowed, and saves and restores its working copy. Nothing is committed to
/// tapes/library yet, so the test gives the server a library of its own through
/// BEEBIUM_SERVERS_DIRPATH -- one plain UEF made from a blank template -- exactly
/// as the Python test_library_tapes.py does. It drives the real CassetteClient,
/// not the deck view, so it is not GUI automation.
///
/// Skipped unless BEEBIUM_LIBRARY_INTEGRATION=1 (note the TEST_RUNNER_ prefix,
/// which Xcode strips before the host process sees it):
///   TEST_RUNNER_BEEBIUM_LIBRARY_INTEGRATION=1 xcodebuild test -scheme Beebium \
///     -configuration Debug -destination 'platform=macOS' \
///     -only-testing:BeebiumTests/LibraryTapeIntegrationTests
@MainActor
final class LibraryTapeIntegrationTests: XCTestCase {

    private let port = 49293
    private let tapeID = "test-library-tape"
    private let tapeTitle = "Test Library Tape"

    func testListsInsertsBadgesAndSavesALibraryTape() async throws {
        guard ProcessInfo.processInfo.environment["BEEBIUM_LIBRARY_INTEGRATION"] == "1" else {
            throw XCTSkip("set BEEBIUM_LIBRARY_INTEGRATION=1 to run the #321 tape integration test")
        }
        guard let serverPath = Self.findServer("beebium-model-b") else {
            throw XCTSkip("beebium-model-b executable not found")
        }
        let fm = FileManager.default
        let serverDirpath = (serverPath as NSString).deletingLastPathComponent
        let repoRoot = URL(fileURLWithPath: serverDirpath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let romDirpath = repoRoot.appendingPathComponent("roms").path
        let blankTape = repoRoot.appendingPathComponent("tapes/blank/C15.uef")
        guard fm.fileExists(atPath: romDirpath), fm.fileExists(atPath: blankTape.path) else {
            throw XCTSkip("roms or the blank tape template not found")
        }

        // A servers directory holding a tape library of one plain UEF, and a
        // user directory for the working copy. Both temporary.
        let tempRoot = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("beebium-tape-it-\(UUID().uuidString)")
        let libraryDirpath = tempRoot.appendingPathComponent("servers/tapes/library")
        let userDirpath = tempRoot.appendingPathComponent("user")
        let outDirpath = tempRoot.appendingPathComponent("out")
        try fm.createDirectory(at: libraryDirpath, withIntermediateDirectories: true)
        try fm.createDirectory(at: userDirpath, withIntermediateDirectories: true)
        try fm.createDirectory(at: outDirpath, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: tempRoot) }

        let payload = try Data(contentsOf: blankTape)
        try payload.write(to: libraryDirpath.appendingPathComponent("\(tapeID).uef"))
        let sha1 = Insecure.SHA1.hash(data: payload).map { String(format: "%02x", $0) }.joined()
        let manifest: [String: Any] = [
            "schema": 1, "kind": "tape", "filename": "\(tapeID).uef", "sha1": sha1,
            "title": tapeTitle, "publisher": "Acorn", "description": "A tape for testing.",
            "source": "The test.", "licence": "The test's.", "requires": [String: String](),
        ]
        try JSONSerialization.data(withJSONObject: manifest)
            .write(to: libraryDirpath.appendingPathComponent("\(tapeID).json"))

        let process = Process()
        process.executableURL = URL(fileURLWithPath: serverPath)
        process.arguments = ["start", "--port", "\(port)", "--rom-dir", romDirpath]
        var environment = ProcessInfo.processInfo.environment
        environment["BEEBIUM_SERVERS_DIRPATH"] = tempRoot.appendingPathComponent("servers").path
        environment["BEEBIUM_USER_DIRPATH"] = userDirpath.path
        process.environment = environment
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

        let cassette = CassetteClient()
        cassette.connect(channel: channel)
        defer { cassette.disconnect() }

        // --- Listing: the one tape, usable and writable ---

        await assertEventually(10, "the deck status and tape library should arrive") {
            cassette.isLoaded && cassette.hasCassetteInterface && !cassette.libraryTapes.isEmpty
        }
        let visible = LibraryItemMenu.visibleItems(from: cassette.libraryTapes)
        XCTAssertEqual(visible.map(\.id), [tapeID])
        XCTAssertTrue(visible.first?.usable == true && visible.first?.writable == true)

        // --- Insert by bare id, badge it as borrowed ---

        switch await cassette.insertLibraryTape(id: tapeID) {
        case .success(let tape):
            XCTAssertEqual(tape.name, tapeTitle)
        case .failure(let error):
            return XCTFail("insertLibraryTape failed: \(error.localizedDescription)")
        }
        await assertEventually(5, "the deck reads as a borrowed tape") {
            cassette.tapeInserted && cassette.isBorrowedFromLibrary
        }
        XCTAssertEqual(cassette.libraryID, tapeID)
        XCTAssertEqual(cassette.libraryTitle, tapeTitle)
        XCTAssertEqual(cassette.borrowedTapeTitle, tapeTitle)
        XCTAssertTrue(BorrowedItemActions.showsSaveAndRestore(
            libraryID: cassette.libraryID, in: cassette.libraryTapes))

        // --- Save a Copy keeps the working copy in the deck ---

        let destination = outDirpath.appendingPathComponent("mine").path
        switch await cassette.saveTapeCopy(destinationPath: destination, overwrite: true) {
        case .success(let createdPath):
            XCTAssertTrue(fm.fileExists(atPath: createdPath))
            XCTAssertTrue(createdPath.hasPrefix(outDirpath.path))
        case .failure(let error):
            return XCTFail("saveTapeCopy failed: \(error.localizedDescription)")
        }
        XCTAssertTrue(cassette.isBorrowedFromLibrary, "the deck keeps the working copy")

        // --- Restore Original reinserts the master, still borrowed ---

        switch await cassette.restoreOriginalTape() {
        case .success: break
        case .failure(let error):
            return XCTFail("restoreOriginalTape failed: \(error.localizedDescription)")
        }
        await assertEventually(10, "the deck is the same borrowed tape after restore") {
            cassette.tapeInserted
                && cassette.libraryID == tapeID
                && cassette.libraryTitle == tapeTitle
        }
    }

    // MARK: - Helpers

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
