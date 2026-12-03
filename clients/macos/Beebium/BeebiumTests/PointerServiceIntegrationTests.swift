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
import NIOConcurrencyHelpers
import NIOCore
import NIOPosix
import XCTest
@testable import Beebium

/// Real-server integration test for the macOS end of #211 milestone 2: the
/// hover path the client builds (PointerController -> PointerClient ->
/// StreamPointer) talks to a real PointerService. The client's own translation
/// is proven without a server in PointerControllerTests; this proves the wire
/// against a real beebium-model-b with the AMX Mouse, so a proto or server-shape
/// drift the generated stubs would otherwise hide is caught here.
///
/// It drives the raw generated clients, not the app's views, so it is not GUI
/// automation. It spawns a server and runs the emulator at real speed, so it is
/// skipped unless BEEBIUM_POINTER_INTEGRATION=1.
///
/// The server must be a build that serves PointerService and loads the amx-mouse
/// plugin. BEEBIUM_POINTER_SERVER_PATH overrides where the server is found, so it
/// can point at a build directory other than the repository's own build/ (the
/// standing rule for client-side server builds). Run (from clients/macos/Beebium):
///   TEST_RUNNER_BEEBIUM_POINTER_INTEGRATION=1 \
///   TEST_RUNNER_BEEBIUM_POINTER_SERVER_PATH=/path/to/beebium-model-b \
///   xcodebuild test -scheme Beebium -configuration Debug \
///     -destination 'platform=macOS' \
///     -only-testing:BeebiumTests/PointerServiceIntegrationTests
@MainActor
final class PointerServiceIntegrationTests: XCTestCase {

    private let port = 49291

    func testAnOffsetPositionIsOwedToTheGuestThenDrainsToZero() async throws {
        guard ProcessInfo.processInfo.environment["BEEBIUM_POINTER_INTEGRATION"] == "1" else {
            throw XCTSkip("set BEEBIUM_POINTER_INTEGRATION=1 to run the #211 pointer integration test")
        }
        guard let serverPath = Self.findServer() else {
            throw XCTSkip("a beebium-model-b serving PointerService was not found "
                + "(set BEEBIUM_POINTER_SERVER_PATH)")
        }
        let romDirpath = Self.repositoryRoot().appendingPathComponent("roms").path
        guard FileManager.default.fileExists(atPath: romDirpath) else {
            throw XCTSkip("roms not found at \(romDirpath)")
        }

        // Launch a Model B with the AMX Mouse on the user port.
        let process = Process()
        process.executableURL = URL(fileURLWithPath: serverPath)
        process.arguments = ["start", "--port", "\(port)", "--rom-dir", romDirpath, "--amx-mouse"]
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

        // --- ListPointers: the machine lists exactly the AMX Mouse ---

        let pointerClient = Beebium_PointerServiceNIOClient(channel: channel)
        let listed = try await pointerClient.listPointers(
            Beebium_ListPointersRequest()).response.get()
        XCTAssertEqual(listed.pointers.count, 1, "a --amx-mouse Model B lists one pointer")
        guard let device = listed.pointers.first else {
            return XCTFail("no pointer was listed")
        }
        XCTAssertTrue(device.displayName.contains("AMX"), "the listed pointer is the AMX Mouse")
        XCTAssertEqual(device.buttons.count, 3, "the AMX Mouse has three buttons")
        let buttonIDs = device.buttons.map { $0.id }

        // --- WatchPointerStatus: collect every status the server sends ---

        let statuses = StatusCollector()
        let watch = pointerClient.watchPointerStatus(makeWatchRequest(device.pointerID)) { status in
            statuses.append(status)
        }
        defer { watch.cancel(promise: nil) }

        // The first position is taken as the point of first contact: the server
        // assumes the guest's pointer coincides with the host's there, so it owes
        // the guest nothing yet.
        let stream = pointerClient.streamPointer()
        _ = stream.sendMessage(makePosition(
            pointerID: device.pointerID, sequence: 1, x: 100, y: 100, buttonIDs: buttonIDs))

        // A second position, well away from the first, is a real move: the server
        // owes the guest the device counts that carry its pointer there.
        _ = stream.sendMessage(makePosition(
            pointerID: device.pointerID, sequence: 2, x: 600, y: 400, buttonIDs: buttonIDs))

        // Both events are applied (last_sequence reaches 2), the move is owed to
        // the guest (owed goes nonzero on some status)...
        let appliedBoth = await pollUntil(timeout: 10) { statuses.maxLastSequence() >= 2 }
        XCTAssertTrue(appliedBoth, "both events should be applied; last_sequence should reach 2")
        XCTAssertTrue(statuses.everOwedNonzero(),
                      "the offset position should be owed to the guest (owed nonzero)")

        // ...and the AMX quadrature engine clocks those counts out over emulated
        // time, so the debt drains back to zero while the machine runs.
        let drained = await pollUntil(timeout: 10) {
            statuses.maxLastSequence() >= 2 && statuses.lastOwedIsZero()
        }
        XCTAssertTrue(drained, "the owed counts should drain to zero as the engine delivers them")

        // End the stream cleanly; the server releases the buttons and the open
        // StreamPointer no longer keeps it from exiting.
        let summary = try stream.sendEnd().flatMap { stream.response }.wait()
        XCTAssertGreaterThanOrEqual(summary.events, 2, "the server should report both events applied")
    }

    // MARK: - Builders

    private func makeWatchRequest(_ pointerID: String) -> Beebium_WatchPointerStatusRequest {
        var request = Beebium_WatchPointerStatusRequest()
        request.pointerID = pointerID
        return request
    }

    private func makePosition(pointerID: String, sequence: UInt64,
                              x: Float, y: Float, buttonIDs: [String]) -> Beebium_PointerEvent {
        var event = Beebium_PointerEvent()
        event.pointerID = pointerID
        event.sequence = sequence
        var position = Beebium_FramePosition()
        position.x = x
        position.y = y
        event.input = .position(position)
        // The full state of every button on every event: all released here.
        event.buttons = buttonIDs.map { id in
            var state = Beebium_ButtonState()
            state.id = id
            state.pressed = false
            return state
        }
        return event
    }

    // MARK: - Status collection (off the event-loop thread, so lock-guarded)

    private final class StatusCollector {
        private let lock = NIOLock()
        private var statuses: [Beebium_PointerStatus] = []

        func append(_ status: Beebium_PointerStatus) {
            lock.withLock { statuses.append(status) }
        }

        func maxLastSequence() -> UInt64 {
            lock.withLock { statuses.map { $0.lastSequence }.max() ?? 0 }
        }

        /// Any status so far owed the guest counts on either axis.
        func everOwedNonzero() -> Bool {
            lock.withLock { statuses.contains { $0.owedX != 0 || $0.owedY != 0 } }
        }

        /// The most recent status owes nothing on either axis.
        func lastOwedIsZero() -> Bool {
            lock.withLock {
                guard let last = statuses.last else { return false }
                return last.owedX == 0 && last.owedY == 0
            }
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
            try? await Task.sleep(nanoseconds: 100_000_000)
        }
        return condition()
    }

    private static func findServer() -> String? {
        let environment = ProcessInfo.processInfo.environment
        if let override = environment["BEEBIUM_POINTER_SERVER_PATH"],
           FileManager.default.isExecutableFile(atPath: override) {
            return override
        }
        if let frameworks = Bundle.main.privateFrameworksPath {
            let path = "\(frameworks)/beebium-model-b"
            if FileManager.default.isExecutableFile(atPath: path) { return path }
        }
        let home = FileManager.default.homeDirectoryForCurrentUser
        let build = home.appendingPathComponent("Code/beebium/build/src/server/beebium-model-b").path
        if FileManager.default.isExecutableFile(atPath: build) { return build }
        return nil
    }

    /// The source repository root, from this file at
    /// <root>/clients/macos/Beebium/BeebiumTests/<file>.swift, so the ROMs are
    /// found wherever the server binary itself lives.
    private static func repositoryRoot() -> URL {
        var root = URL(fileURLWithPath: #filePath)
        for _ in 0..<5 { root.deleteLastPathComponent() }
        return root
    }
}
