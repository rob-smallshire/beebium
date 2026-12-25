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
import os

/// Client for querying system/machine information from beebium-server via gRPC
@MainActor
final class SystemClient: ObservableObject, Disconnectable {
    private static let log = Logger(subsystem: "com.beebium", category: "protocol")

    // MARK: - Machine Identity

    /// Machine UUID (RFC 4122 v4), stable for machine lifetime
    @Published private(set) var machineUUID: String = ""

    /// The machine's name: plain text, never a template. This is what titles,
    /// the Window menu and the connection registry show. A saved machine's name
    /// is its document's; a transient machine's is the one it was launched with
    /// (or its preset's, plus an instance number) until it is renamed. The
    /// server pushes each change on the status stream, so it must never be
    /// cached.
    @Published private(set) var machineName: String = ""

    /// The machine's description template as the user edits it: ordinary text in
    /// which `{key}` stands for a placeholder's current value, which the server
    /// renders into `machineDescription`. Empty when the machine has no
    /// description. Seeds a description editor; the rendered result is
    /// `machineDescription`.
    @Published private(set) var machineDescriptionTemplate: String = ""

    /// The machine's rendered description: the templated identity string the
    /// server composes (for example "Station 254 (AUN, Model B)"), shown as the
    /// window subtitle beneath the name. Empty means there is nothing to show,
    /// so the window carries its name alone. The server re-renders it as state
    /// changes and pushes each change on the status stream, like the name.
    /// Populated from the machine identity's description once the server carries
    /// that field; empty until then.
    @Published private(set) var machineDescription: String = ""

    /// Machine model type identifier (e.g., "ModelBPlus")
    @Published private(set) var machineType: String = ""

    /// Machine model display name (e.g., "BBC Model B+ 64K")
    @Published private(set) var machineDisplayName: String = ""

    /// The machine's directory on disk: its saved directory when `machineSaved`,
    /// or its transient working directory otherwise. From SystemInfo, and
    /// re-set by a successful SaveMachine.
    @Published private(set) var machineDirpath: String = ""

    /// Whether the machine has been saved (its directory is a document the user
    /// chose a place for), as opposed to a transient machine the server will
    /// remove on exit. From SystemInfo; true after a successful save.
    @Published private(set) var machineSaved: Bool = false

    /// The server's `template_media_written` signal, stamped on every status
    /// event: the guest has written to a medium copied from the preset, which is
    /// lost unless the machine is saved. Drives the window's unsaved-changes dot
    /// and the close-time "Save this machine?" prompt; cleared by a save.
    @Published private(set) var templateMediaWritten: Bool = false

    // MARK: - Connection Tracking

    /// Number of clients with active WatchServerStatus streams on the server
    @Published private(set) var clientCount: Int = 0

    /// Whether the server is running on this same host.
    ///
    /// Features that exchange filesystem paths -- inserting a disc image by
    /// path, revealing one in Finder -- only mean anything when this is true.
    /// False until the server has said otherwise, so a control that cannot
    /// work is never offered: withholding one briefly is the better failure.
    @Published private(set) var isServerLocal: Bool = false

    /// The connected server's own version, from SystemInfo.server_version (e.g.
    /// "0.29.0"). Empty until SystemInfo has been read, or for a server too old
    /// to report one -- which reads as "an older version" in the notice (#390).
    @Published private(set) var serverVersion: String = ""

    /// Which build of the server this is, from SystemInfo.build_id (e.g.
    /// "d0f1d9bf, 2026-12-05"); "unknown, <date>" for a build outside a checkout
    /// (#334). Empty until SystemInfo has been read, or for a server too old to
    /// report one. Shown beside the machine's information, not in the notice.
    @Published private(set) var buildID: String = ""

    /// A one-sentence notice, for the machine window, when the connected server
    /// is a different version than this app (#390, spec 4.2a). nil before
    /// SystemInfo has been read or when the versions match, so the window says
    /// it only on a real difference, and never as a dialog. An empty server
    /// version (a server too old to report one) reads as "an older version".
    var serverVersionNotice: String? {
        guard isLoaded else { return nil }
        return PresetManager.serverVersionNotice(
            serverVersion: serverVersion, appVersion: PresetManager.appVersion())
    }

    /// The connected server's version and build identity as one label for the
    /// machine's information display (e.g. "Beebium 0.29.0 (d0f1d9bf,
    /// 2026-12-05)"), or just the version when no build id was reported, or nil
    /// before SystemInfo has been read or for a server too old to report either.
    var serverVersionAndBuild: String? {
        guard isLoaded, !serverVersion.isEmpty else { return nil }
        return buildID.isEmpty
            ? "Beebium \(serverVersion)"
            : "Beebium \(serverVersion) (\(buildID))"
    }

    /// Whether the server has signaled it is shutting down
    @Published private(set) var isServerShuttingDown: Bool = false

    /// Liveness of the connection to the server, derived from the
    /// WatchServerStatus stream (the authoritative status facility).
    ///
    /// - active: stream is open and healthy.
    /// - stopped: the server announced a graceful shutdown before the stream
    ///   ended (an orderly stop the user expects).
    /// - died: the stream ended without a shutdown announcement -- the server
    ///   process ended unexpectedly (crashed or was killed). We know it was the
    ///   *process* that went away, not the network.
    ///
    /// - unreachable: heartbeats stopped arriving but the stream has not ended
    ///   -- the server is (or was) alive but is no longer reachable (a network
    ///   partition, or a frozen process). Unlike `.stopped`/`.died` this is
    ///   RECOVERABLE: if heartbeats resume, liveness returns to `.active`.
    ///
    /// Distinguishing these is the whole point: each gets different UI
    /// (terminal Close for stopped/died; a transient, auto-recovering spinner
    /// for unreachable). The value is sticky across `disconnect()` so a
    /// non-active value survives the teardown cascade long enough to be shown;
    /// it resets on the next `connect()`.
    enum Liveness: Equatable {
        case active
        case stopped
        case died
        case unreachable
    }
    @Published private(set) var liveness: Liveness = .active

    /// Bumped each time the server reports a machine reset (Break, Ctrl-Break,
    /// Reset RPC, power-on). `lastResetKind` carries whether it was soft or hard.
    /// It no longer drives the Caps Lock resync: that follows the rising edge of
    /// guest readiness in KeyboardClient (#232), which covers every reset. Kept
    /// as a reset signal for other observers.
    @Published private(set) var machineResetToken: Int = 0
    @Published private(set) var lastResetKind: Beebium_ResetKind = .unspecified

    /// No status event (heartbeat or otherwise) within this window means the
    /// server is unreachable. The server heartbeats every ~0.5s, so this
    /// tolerates a few missed beats (jitter, a busy main thread) before
    /// reacting, while still detecting a real loss within ~2s.
    private let heartbeatTimeout: TimeInterval = 2.0
    private var heartbeatWatchdog: Timer?

    /// Bumped every time the watchdog is armed. A timer that fires carrying a
    /// stale generation has been superseded by an arriving status event, and
    /// its verdict is void.
    private var heartbeatGeneration: UInt64 = 0

    // MARK: - Connection State

    /// Whether system info has been successfully loaded
    @Published private(set) var isLoaded: Bool = false

    /// Error message if loading failed
    @Published private(set) var errorMessage: String?

    /// Set when the connected server's protocol fingerprint does not match the
    /// fingerprint this app was built against -- i.e. the server is a different
    /// (often stale) build. The client and server protocols evolve together, so
    /// a mismatch means RPCs may be missing or behave differently; surface it
    /// loudly rather than letting features silently misbehave. Drives a UI alert.
    @Published var protocolMismatchMessage: String?

    private var client: Beebium_SystemServiceNIOClient?
    private var provenanceUUID: String?
    private var statusStreamCall: ServerStreamingCall<Beebium_WatchServerStatusRequest, Beebium_ServerStatusEvent>?

    /// Connect to the server using an existing gRPC channel and fetch system info
    /// - Parameters:
    ///   - channel: The gRPC channel to use
    ///   - provenanceUUID: Provenance UUID for shutdown authorization (nil for external connections)
    func connect(channel: GRPCChannel, provenanceUUID: String? = nil) {
        client = Beebium_SystemServiceNIOClient(channel: channel)
        self.provenanceUUID = provenanceUUID
        liveness = .active
        fetchSystemInfo()
        startStatusStream()
    }

    /// Disconnect from the server
    func disconnect() {
        heartbeatWatchdog?.invalidate()
        heartbeatWatchdog = nil
        statusStreamCall?.cancel(promise: nil)
        statusStreamCall = nil
        client = nil
        provenanceUUID = nil
        isLoaded = false
        clientCount = 0
        isServerShuttingDown = false
        isServerLocal = false
        serverVersion = ""
        buildID = ""
        machineUUID = ""
        machineName = ""
        machineDescriptionTemplate = ""
        machineDescription = ""
        machineType = ""
        machineDisplayName = ""
        machineDirpath = ""
        machineSaved = false
        templateMediaWritten = false
        errorMessage = nil
    }

    /// A failure to rename the machine, surfaced to the rename popover so it can
    /// stay open and show the reason, the way the station editor does.
    enum MachineNameError: Error, LocalizedError, Equatable {
        case notConnected
        /// A sibling of the chosen name already exists (saved machine).
        case nameInUse(attempted: String)
        /// The name is not a valid file name; carries the server's own message.
        case invalidName(String)
        case failed(String)

        var errorDescription: String? {
            switch self {
            case .notConnected:
                return "Not connected to the server."
            case .nameInUse(let name):
                return "A machine named \"\(name)\" already exists in this folder."
            case .invalidName(let m):
                return SaveClient.sentence("That name can't be used.", detail: m)
            case .failed(let m):
                return SaveClient.sentence("Couldn't rename the machine.", detail: m)
            }
        }
    }

    /// Map a SetMachineName failure to a rename error. ALREADY_EXISTS names the
    /// attempted name (a sibling document already has it); INVALID_ARGUMENT
    /// carries the server's own message (it validates the name as a file name on
    /// every host: no slashes, no < > : " | ? *, no trailing space or dot, no
    /// reserved device names); anything else is a plain failure. Pure, so the
    /// mapping is testable without a server.
    nonisolated static func renameError(from error: Error, attemptedName: String) -> MachineNameError {
        guard let status = error as? GRPCStatus else { return .failed(error.localizedDescription) }
        switch status.code {
        case .alreadyExists:
            return .nameInUse(attempted: attemptedName)
        case .invalidArgument:
            return .invalidName(status.message ?? "")
        default:
            return .failed(status.message ?? "")
        }
    }

    /// Set the machine's name: plain text, never a template; an empty or
    /// otherwise invalid name is refused (INVALID_ARGUMENT). A machine not yet
    /// saved is simply renamed; a saved machine's document is renamed in place
    /// by the server (its directory and so its machine_dirpath change), refused
    /// with ALREADY_EXISTS if a sibling already has that name. On success the
    /// response's identity (the new name) is applied at once so the window title
    /// updates immediately, then GetSystemInfo is re-fetched because the renamed
    /// document's new directory is not in the response -- the window's
    /// represented URL follows machineDirpath. Returns the outcome so the caller
    /// can stay open on failure.
    func setMachineName(_ name: String) async -> Result<Void, MachineNameError> {
        guard let client = client else { return .failure(.notConnected) }
        do {
            var request = Beebium_SetMachineNameRequest()
            request.name = name
            let response = try await client.setMachineName(request).response.get()
            updateIdentity(response.identity)
            await refreshSystemInfo()
            return .success(())
        } catch {
            return .failure(Self.renameError(from: error, attemptedName: name))
        }
    }

    /// Save the running machine. An empty `destinationDirpath` writes a saved
    /// machine's state in place; a destination saves a not-yet-saved machine
    /// there, or duplicates a saved one (Save As). `replaceExisting` lets the
    /// save replace a non-running saved machine already at the destination
    /// rather than be refused. The machine runs on from the saved directory; on
    /// success its new directory and identity are applied at once and
    /// template_media_written is cleared (the next status event confirms).
    /// Returns the final directory, or a mapped error.
    func saveMachine(destinationDirpath: String, replaceExisting: Bool) async -> Result<String, MachineSaveError> {
        guard let client = client else { return .failure(.notConnected) }
        do {
            var request = Beebium_SaveMachineRequest()
            request.destinationDirpath = destinationDirpath
            request.replaceExisting = replaceExisting
            let response = try await client.saveMachine(request).response.get()
            updateIdentity(response.identity)
            machineDirpath = response.machineDirpath
            machineSaved = true
            templateMediaWritten = false
            return .success(response.machineDirpath)
        } catch {
            return .failure(SaveClient.saveError(from: error))
        }
    }

    /// A failure to move (or rename) a saved machine, mapped from the server's
    /// gRPC status so AppKit's document machinery can present it. The move
    /// statuses are fixed (system.proto, MoveMachine): a destination that
    /// already exists, a parent folder that does not, a bad leaf or a
    /// destination inside the machine's own directory, a transient machine, and
    /// an internal failure (the machine stays put).
    enum MachineMoveError: Error, LocalizedError, Equatable {
        case notConnected
        /// A machine already sits at the destination.
        case destinationExists(attemptedName: String)
        /// The destination's parent folder does not exist.
        case parentNotFound
        /// A bad leaf, or a destination inside the machine itself; carries the
        /// server's own message.
        case invalidDestination(String)
        case failed(String)

        var errorDescription: String? {
            switch self {
            case .notConnected:
                return "Not connected to the server."
            case .destinationExists(let name):
                return "A machine named \"\(name)\" already exists in that folder."
            case .parentNotFound:
                return "The destination folder could not be found."
            case .invalidDestination(let m):
                return SaveClient.sentence("That location can't be used.", detail: m)
            case .failed(let m):
                return SaveClient.sentence("Couldn't move the machine.", detail: m)
            }
        }
    }

    /// Map a MoveMachine failure to a move error. ALREADY_EXISTS names the
    /// attempted name; NOT_FOUND is a missing parent folder; INVALID_ARGUMENT
    /// carries the server's message (a bad leaf, or a destination inside the
    /// machine's own directory); anything else is a plain failure. Pure.
    nonisolated static func moveError(from error: Error, attemptedName: String) -> MachineMoveError {
        guard let status = error as? GRPCStatus else { return .failed(error.localizedDescription) }
        switch status.code {
        case .alreadyExists:
            return .destinationExists(attemptedName: attemptedName)
        case .notFound:
            return .parentNotFound
        case .invalidArgument:
            return .invalidDestination(status.message ?? "")
        default:
            return .failed(status.message ?? "")
        }
    }

    /// Move a saved machine's directory, in full, to `destinationDirpath` (its
    /// last component is `<name>.beebium-machine`, and the machine's name becomes
    /// `<name>`): both the title bar's inline rename and its Move To / Where,
    /// which are one operation server-side. The machine runs on from the new
    /// directory; the response carries the new directory and identity, applied at
    /// once so the window follows. Moving to the machine's own path is a
    /// successful no-op. Returns the new directory, or a mapped error.
    func moveMachine(toDirpath destinationDirpath: String) async -> Result<String, MachineMoveError> {
        guard let client = client else { return .failure(.notConnected) }
        let attemptedName = URL(fileURLWithPath: destinationDirpath)
            .deletingPathExtension().lastPathComponent
        do {
            var request = Beebium_MoveMachineRequest()
            request.destinationDirpath = destinationDirpath
            let response = try await client.moveMachine(request).response.get()
            updateIdentity(response.identity)
            machineDirpath = response.machineDirpath
            machineSaved = true
            return .success(response.machineDirpath)
        } catch {
            return .failure(Self.moveError(from: error, attemptedName: attemptedName))
        }
    }

    /// Forget the machine's battery-backed state, taking effect at its next
    /// start (the running machine is unchanged). Returns the units forgotten.
    func resetBattery() async -> Result<[String], MachineSaveError> {
        guard let client = client else { return .failure(.notConnected) }
        do {
            let response = try await client.resetBattery(Beebium_ResetBatteryRequest()).response.get()
            return .success(response.resetUnits)
        } catch {
            return .failure(SaveClient.saveError(from: error))
        }
    }

    // MARK: - Shutdown

    /// Request server shutdown with provenance-based authorization
    /// - Returns: true if the server accepted the shutdown request
    func requestShutdown(mode: Beebium_ShutdownMode = .shutdownGraceful, gracePeriodMs: Int32 = 5000) async -> Bool {
        guard let client = client else { return false }

        var request = Beebium_ShutdownRequest()
        request.mode = mode
        request.gracePeriodMs = gracePeriodMs

        var callOptions = CallOptions()
        if let uuid = provenanceUUID {
            callOptions.customMetadata.add(name: "x-beebium-instance-uuid", value: uuid)
        }

        do {
            let response = try await client.requestShutdown(request, callOptions: callOptions).response.get()
            NSLog("[SystemClient] RequestShutdown: accepted=%d message=%@", response.accepted, response.message)
            return response.accepted
        } catch {
            NSLog("[SystemClient] RequestShutdown failed: %@", error.localizedDescription)
            return false
        }
    }

    // MARK: - Launcher hand-off

    /// Release this server from the client that launched it, so it keeps
    /// running once this client is gone. The server stops watching for its
    /// launcher's exit and points its own stdout and stderr at the null
    /// device, so a closed pipe can no longer kill it with SIGPIPE. Authorized
    /// by the launch-provenance UUID, like shutdown; a server we did not launch
    /// refuses it.
    /// - Returns: true if the server accepted the release.
    @discardableResult
    func releaseFromLauncher() async -> Bool {
        guard let client = client else { return false }

        var callOptions = CallOptions()
        if let uuid = provenanceUUID {
            callOptions.customMetadata.add(name: "x-beebium-instance-uuid", value: uuid)
        }

        do {
            let response = try await client.releaseFromLauncher(
                Beebium_ReleaseFromLauncherRequest(), callOptions: callOptions).response.get()
            NSLog("[SystemClient] ReleaseFromLauncher: watchReleased=%d message=%@",
                  response.watchReleased, response.message)
            return true
        } catch {
            NSLog("[SystemClient] ReleaseFromLauncher failed: %@", error.localizedDescription)
            return false
        }
    }

    // MARK: - Client Count

    /// Fetch the current client count from the server
    func fetchClientCount() async -> Int {
        guard let client = client else { return 0 }
        do {
            let request = Beebium_GetSystemInfoRequest()
            let response = try await client.getSystemInfo(request).response.get()
            let count = Int(response.connections.clientCount)
            self.clientCount = count
            return count
        } catch {
            NSLog("[SystemClient] fetchClientCount failed: %@", error.localizedDescription)
            return 0
        }
    }

    // MARK: - Emulation Speed

    /// Set the runtime emulation speed multiplier (0.0 = unlimited, 1.0 =
    /// real-time). Returns the resulting multiplier echoed by the server, or nil
    /// on failure.
    @discardableResult
    func setSpeedMultiplier(_ multiplier: Double) async -> Double? {
        guard let client = client else { return nil }
        do {
            var request = Beebium_SetSpeedMultiplierRequest()
            request.speedMultiplier = multiplier
            let response = try await client.setSpeedMultiplier(request).response.get()
            return response.speedMultiplier
        } catch {
            NSLog("[SystemClient] setSpeedMultiplier failed: %@", error.localizedDescription)
            return nil
        }
    }

    /// Fetch a pacing snapshot: configured, achieved, and estimated-max speed
    /// multipliers (sampled over the server's ~5s window), or nil on failure.
    func getPacingStats() async -> Beebium_PacingStats? {
        guard let client = client else { return nil }
        do {
            return try await client.getPacingStats(Beebium_GetPacingStatsRequest()).response.get()
        } catch {
            NSLog("[SystemClient] getPacingStats failed: %@", error.localizedDescription)
            return nil
        }
    }

    // MARK: - Private

    /// Start the WatchServerStatus stream.
    /// This serves two purposes:
    /// 1. The server's ConnectionTracker counts active streams, so this makes us a counted client
    /// 2. We receive shutdown notifications and identity changes
    private func startStatusStream() {
        guard let client = client else { return }

        let request = Beebium_WatchServerStatusRequest()
        let call = client.watchServerStatus(request) { [weak self] event in
            Task { @MainActor [weak self] in
                self?.handleStatusEvent(event)
            }
        }

        statusStreamCall = call
        armHeartbeatWatchdog()

        call.status.whenComplete { [weak self] result in
            Task { @MainActor [weak self] in
                guard let self else { return }
                self.statusStreamCall = nil
                self.heartbeatWatchdog?.invalidate()
                self.heartbeatWatchdog = nil

                // The status code at completion tells us why the stream ended.
                // We capture it at resolution time, so a later cancel() from the
                // teardown cascade cannot retroactively mask a real failure.
                let code: GRPCStatus.Code?
                switch result {
                case .success(let status): code = status.code
                case .failure: code = nil
                }

                // We cancelled it ourselves (window close / reconnect) -> not a
                // loss; leave liveness untouched.
                if code == .cancelled { return }

                // The stream ended for any other reason: the server process is
                // gone. A prior SHUTTING_DOWN announcement means an orderly
                // stop; otherwise it died unexpectedly.
                self.liveness = self.isServerShuttingDown ? .stopped : .died
                NSLog("[SystemClient] Server connection ended: %@",
                      self.liveness == .stopped ? "graceful shutdown" : "process died unexpectedly")
            }
        }
    }

    /// Handle a server status event from the WatchServerStatus stream
    func handleStatusEvent(_ event: Beebium_ServerStatusEvent) {
        menuDiagnosticsLog.debug(
            "status event: status=\(event.status.rawValue, privacy: .public) templateMediaWritten=\(event.templateMediaWritten, privacy: .public)")
        // Any event -- heartbeat or otherwise -- proves the server is reachable.
        // Reset the liveness watchdog, and recover from a transient unreachable
        // state (e.g. heartbeats resuming after a network blip or unfreeze).
        armHeartbeatWatchdog()
        if liveness == .unreachable {
            liveness = .active
            NSLog("[SystemClient] Heartbeats resumed -- server reachable again")
        }

        // Carried on every event, heartbeats included, so the unsaved-changes
        // dot and the close prompt stay current without a dedicated event.
        // Assign only on a real change: a heartbeat arrives every 500 ms with
        // the same value, and an unconditional @Published write fires
        // objectWillChange each time, re-evaluating every window's body and (on
        // macOS 26/27) rebuilding the open menus -- the #290 flicker.
        if templateMediaWritten != event.templateMediaWritten {
            templateMediaWritten = event.templateMediaWritten
        }

        switch event.status {
        case .serverStatusReady:
            // READY carries the machine's identity as it stands at subscription.
            // Applying it the same way IDENTITY_CHANGED does closes a race: a
            // client that read GetSystemInfo and then subscribed could otherwise
            // hold a stale name if a rename landed in between, and a rename made
            // before anyone watched is no longer replayed to the first
            // subscriber. Applying READY's identity makes the order of
            // GetSystemInfo and the subscription no longer matter.
            if event.hasIdentity {
                updateIdentity(event.identity)
            }
            // READY can repeat; publish only when it actually clears the flag,
            // for the same reason as above.
            if isServerShuttingDown { isServerShuttingDown = false }
        case .serverStatusShuttingDown:
            if !isServerShuttingDown { isServerShuttingDown = true }
        case .serverStatusIdentityChanged:
            if event.hasIdentity {
                updateIdentity(event.identity)
            }
        case .serverStatusHeartbeat:
            break  // liveness handled above; nothing else to do
        case .serverStatusShutdownProgress:
            break
        case .serverStatusMachineReset:
            // The MOS re-inits the locks on a reset; signal so the app resyncs
            // caps (host->guest) and re-reads the guest shift latch (issue #73).
            lastResetKind = event.resetKind
            machineResetToken &+= 1
        case .serverStatusGuestReady:
            // The guest finished a reset and is ready to accept input (the
            // scripting clients wait on this to pace typing); the app resyncs on
            // MACHINE_RESET above and has no further action here.
            break
        case .UNRECOGNIZED:
            break
        }
    }

    /// (Re)start the liveness watchdog. If no status event arrives within
    /// `heartbeatTimeout`, the server is treated as unreachable. This only
    /// escalates from a healthy connection -- `.stopped`/`.died` are terminal.
    private func armHeartbeatWatchdog() {
        heartbeatWatchdog?.invalidate()
        heartbeatGeneration &+= 1
        let generation = heartbeatGeneration
        heartbeatWatchdog = Timer.scheduledTimer(
            withTimeInterval: heartbeatTimeout, repeats: false
        ) { [weak self] _ in
            // Synchronously, on the main run loop that fired us. A Task would
            // defer the verdict past a heartbeat that has already arrived and
            // re-armed the watchdog, declaring a reachable server unreachable;
            // running here lets the generation check below be conclusive.
            MainActor.assumeIsolated {
                guard let self, self.heartbeatGeneration == generation else { return }
                if self.liveness == .active {
                    self.liveness = .unreachable
                    NSLog("[SystemClient] No heartbeat within %.0fs -- server unreachable",
                          self.heartbeatTimeout)
                }
            }
        }
    }

    /// Fetch system information from the server (fire-and-forget, at connect).
    private func fetchSystemInfo() {
        Task { [weak self] in await self?.refreshSystemInfo() }
    }

    /// Fetch system info and apply it: identity, host locality, the machine's
    /// directory and saved state, and the client count. Awaitable so a caller
    /// that needs the refreshed state can wait for it -- a rename re-points a
    /// saved machine's directory, which the SetMachineName response does not
    /// carry, so machineDirpath (and the represented URL that follows it) only
    /// becomes current after this.
    func refreshSystemInfo() async {
        guard let client = client else { return }
        do {
            let response = try await client.getSystemInfo(
                Beebium_GetSystemInfoRequest()).response.get()
            checkProtocolFingerprint(response.protocolFingerprint,
                                     executablePath: response.executablePath)
            updateIdentity(response.identity)
            isServerLocal = HostFingerprint.isThisHost(response.hostFingerprint)
            serverVersion = response.serverVersion
            buildID = response.buildID
            machineDirpath = response.machineDirpath
            machineSaved = response.machineSaved
            clientCount = Int(response.connections.clientCount)
            isLoaded = true
            errorMessage = nil
        } catch {
            errorMessage = error.localizedDescription
            isLoaded = false
        }
    }

    /// Update local identity state from a server response or an IDENTITY_CHANGED
    /// status event -- the single sink both paths use, so a renamed machine's new
    /// rendered name reaches the window title whichever arrives first. Not private
    /// so the identity-to-published-state mapping can be unit-tested.
    func updateIdentity(_ identity: Beebium_MachineIdentity) {
        machineUUID = identity.uuid
        machineName = identity.name
        machineDescription = identity.description_p
        machineDescriptionTemplate = identity.descriptionTemplate
        machineType = identity.modelType
        machineDisplayName = identity.modelName
    }

    /// Compare the server's protocol fingerprint against this app's and surface
    /// any mismatch loudly. An empty server fingerprint means a server too old
    /// to report one, which is also a mismatch.
    private func checkProtocolFingerprint(_ serverFingerprint: String,
                                          executablePath: String) {
        guard serverFingerprint != ProtocolFingerprint.value else {
            protocolMismatchMessage = nil
            return
        }
        let reported = serverFingerprint.isEmpty ? "(none reported)" : serverFingerprint
        // Name the binary, not just the hashes. The question a mismatch raises
        // is which server is actually being talked to -- a stale one left
        // running, an installed one shadowing a development build, or one
        // variant of the bundle rebuilt while its siblings were not (the app
        // embeds four). Two hex strings cannot answer that; a path can.
        let which = executablePath.isEmpty
            ? "The connected server"
            : "The server at \(executablePath)"
        Self.log.fault("""
            protocol fingerprint mismatch: server=\(reported, privacy: .public) \
            app=\(ProtocolFingerprint.value, privacy: .public) \
            path=\(executablePath.isEmpty ? "(unknown)" : executablePath, privacy: .public)
            """)
        protocolMismatchMessage = """
            \(which) is a different build from this app \
            (protocol fingerprint \(reported) vs \(ProtocolFingerprint.value)). \
            Rebuild the bundled servers so the two match -- e.g. run \
            scripts/build-macos-app.sh. Until then some features may not work.
            """
    }
}
