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

/// Error type for disc operations
enum DiscError: LocalizedError {
    case notConnected
    case operationFailed(String, kind: Beebium_DiscErrorKind)

    var errorDescription: String? {
        switch self {
        case .notConnected:
            return "Not connected to server"
        case .operationFailed(let message, _):
            return message
        }
    }

    /// The server's failure classification, used to choose the short inline
    /// marker label. Unclassified (including a client-side not-connected) leaves
    /// the caller's own generic label in place.
    var kind: Beebium_DiscErrorKind {
        switch self {
        case .notConnected:
            return .unspecified
        case .operationFailed(_, let kind):
            return kind
        }
    }
}

/// Error type for creating a blank disc from a shipped template.
enum CreateDiscError: LocalizedError {
    case notConnected
    case operationFailed(String, kind: Beebium_CreateDiscErrorKind)

    var errorDescription: String? {
        switch self {
        case .notConnected:
            return "Not connected to server"
        case .operationFailed(let message, _):
            return message
        }
    }

    /// The server's failure classification, used to choose the short inline
    /// marker and the user-facing sentence. Unclassified (including a
    /// client-side not-connected) leaves the caller's own generic in place.
    var kind: Beebium_CreateDiscErrorKind {
        switch self {
        case .notConnected:
            return .unspecified
        case .operationFailed(_, let kind):
            return kind
        }
    }
}

/// Client for managing disc drives via gRPC
@MainActor
final class DiscClient: ObservableObject, Disconnectable {
    /// Status of all drives
    @Published private(set) var drives: [Beebium_DriveStatus] = []

    /// Whether the machine has a disc controller
    @Published private(set) var hasDiscController: Bool = false

    /// Disc controller type (e.g., "WD1770", "8271")
    @Published private(set) var controllerType: String = ""

    /// Whether drive status has been successfully loaded
    @Published private(set) var isLoaded: Bool = false

    /// Error message if loading or operations failed
    @Published private(set) var errorMessage: String?

    /// The blank disc templates the server ships, in file-name order, behind
    /// the Browse icon's New Blank Disc submenu. Fetched once on connect;
    /// nothing is hard-coded, so the submenu is simply empty (and disabled) if
    /// the server has none or the call fails.
    @Published private(set) var blankDiscs: [Beebium_BlankDisc] = []

    /// The floppy discs the server's library offers, mapped from LibraryService
    /// for the Browse icon's Library submenu. Every floppy item the server lists
    /// is carried here, usable or not; the menu hides the unusable ones (see
    /// LibraryItemMenu). Fetched once on connect, like blankDiscs: a running
    /// machine's hardware does not change, so its usability verdicts do not
    /// either. Empty when the server offers none or the call fails.
    @Published private(set) var libraryDiscs: [LibraryEntry] = []

    private var client: Beebium_DiscServiceNIOClient?
    private var libraryClient: Beebium_LibraryServiceNIOClient?
    private var subscriptionTask: Task<Void, Never>?

    /// Connect to the server using an existing gRPC channel
    func connect(channel: GRPCChannel) {
        client = Beebium_DiscServiceNIOClient(channel: channel)
        libraryClient = Beebium_LibraryServiceNIOClient(channel: channel)

        subscriptionTask = Task { [weak self] in
            await self?.fetchStatusAndSubscribe()
        }
    }

    /// Disconnect from the server
    func disconnect() {
        subscriptionTask?.cancel()
        subscriptionTask = nil
        client = nil
        libraryClient = nil
        isLoaded = false
        drives = []
        hasDiscController = false
        controllerType = ""
        errorMessage = nil
        blankDiscs = []
        libraryDiscs = []
    }

    /// Insert a disc image into the specified drive
    /// - Parameters:
    ///   - drive: Drive number (0 or 1)
    ///   - url: File URL of the disc image
    /// - Returns: Result with disc metadata on success or error on failure
    func insertDisc(drive: Int, url: URL) async -> Result<Beebium_DiscMetadata, DiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_InsertDiscRequest()
        request.drive = UInt32(drive)
        // Resolve a Finder alias to its target here: a dropped alias bypasses
        // NSOpenPanel's own resolution, and the server can't read one.
        request.url = url.resolvingDiscImageReference().absoluteString

        do {
            let response = try await client.insertDisc(request).response.get()
            if response.success {
                return .success(response.disc)
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Insert a disc from the server's library by its bare id.
    ///
    /// A library id is a bare name (no scheme, no directory); InsertDisc takes
    /// it in the same `url` field a path would go in, and the server inserts
    /// this user's working copy. Nothing on this host is touched, so unlike
    /// Browse this works against a remote server too. A library insert is not
    /// recorded in Recent, which is for the user's own files.
    /// - Parameters:
    ///   - drive: Drive number (0 or 1)
    ///   - id: The library item's id, from the listing
    /// - Returns: Result with disc metadata on success or error on failure
    func insertLibraryDisc(drive: Int, id: String)
        async -> Result<Beebium_DiscMetadata, DiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_InsertDiscRequest()
        request.drive = UInt32(drive)
        request.url = id

        do {
            let response = try await client.insertDisc(request).response.get()
            if response.success {
                // The streaming insert event does not carry the borrowed-disc
                // fields (library_id, library_title) the badge needs, so pull
                // authoritative drive status once now. A one-shot after a user
                // action, not a poll.
                await refreshDriveStatus()
                return .success(response.disc)
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Re-fetch authoritative drive status in one shot. The subscription events
    /// keep the drive rows current for ordinary inserts and ejects, but they do
    /// not carry a borrowed disc's library_id / library_title; a library insert
    /// calls this so the occupied row can show its Library badge.
    func refreshDriveStatus() async {
        guard let client = client else { return }
        do {
            let response = try await client.getDriveStatus(
                Beebium_GetDriveStatusRequest()).response.get()
            self.drives = response.drives
        } catch {
            NSLog("[DiscClient] refreshDriveStatus failed: \(error.localizedDescription)")
        }
    }

    /// Eject a disc from the specified drive
    ///
    /// A safe eject waits for the drive to fall quiet, for as long as that
    /// takes. The server never gives up on its own, so ending the wait is
    /// this client's decision: eject again with `immediate` to force it, or
    /// `cancelEject` to leave the disc where it is.
    ///
    /// - Parameters:
    ///   - drive: Drive number (0 or 1)
    ///   - immediate: If true, eject now, whatever the drive is doing
    /// - Returns: Result whose success value is the server's `write_failure`
    ///   sentence: non-empty only when a forced eject took the disc out with
    ///   unsaved changes it could not write (the data is lost and the caller
    ///   must say so); empty for an ordinary accepted eject. A safe eject
    ///   refused because the changes cannot be written fails with
    ///   `.writeFailed`, the disc staying in.
    func ejectDisc(drive: Int, immediate: Bool = false) async -> Result<String, DiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_EjectDiscRequest()
        request.drive = UInt32(drive)
        request.immediate = immediate

        do {
            let response = try await client.ejectDisc(request).response.get()
            if response.accepted {
                return .success(response.writeFailure)
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Abandon a pending safe eject, leaving the disc in the drive
    /// - Parameter drive: Drive number (0 or 1)
    /// - Returns: Result indicating success or error
    func cancelEject(drive: Int) async -> Result<Void, DiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_CancelEjectRequest()
        request.drive = UInt32(drive)

        do {
            let response = try await client.cancelEject(request).response.get()
            if response.cancelled {
                return .success(())
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Save a copy of a borrowed disc's working copy to a path on the server's
    /// host, leaving the working copy in the drive. The server flushes the
    /// working copy first and adds the disc's extension to a bare destination.
    /// Gated by the caller on a local server, since a path crosses.
    /// - Returns: the absolute path of the created copy on success.
    func saveDiscCopy(drive: Int, destinationPath: String, overwrite: Bool)
        async -> Result<String, DiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_SaveDiscCopyRequest()
        request.drive = UInt32(drive)
        request.destinationPath = destinationPath
        request.overwrite = overwrite

        do {
            let response = try await client.saveDiscCopy(request).response.get()
            if response.success {
                return .success(response.createdPath)
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Discard a borrowed disc's working copy and reinsert a fresh copy of the
    /// master into the same drive. The server ejects then reinserts, so the
    /// drive row updates through the event stream; this also refetches drive
    /// status so the borrowed fields (which the eject event clears) come back.
    func restoreOriginalDisc(drive: Int) async -> Result<Void, DiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_RestoreOriginalDiscRequest()
        request.drive = UInt32(drive)

        do {
            let response = try await client.restoreOriginalDisc(request).response.get()
            if response.success {
                await refreshDriveStatus()
                return .success(())
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Create a blank disc from a shipped template, copying it to a path on the
    /// server's host. `overwrite` is for when the chosen path already exists;
    /// the caller passes it true once a save panel has confirmed replacement.
    /// - Returns: the absolute path of the created image, ready for insertDisc.
    func createDisc(label: String, destinationPath: String, overwrite: Bool)
        async -> Result<String, CreateDiscError> {
        guard let client = client else {
            return .failure(.notConnected)
        }

        var request = Beebium_CreateDiscRequest()
        request.label = label
        request.destinationPath = destinationPath
        request.overwrite = overwrite

        do {
            let response = try await client.createDisc(request).response.get()
            if response.success {
                return .success(response.createdPath)
            } else {
                return .failure(.operationFailed(response.error, kind: response.kind))
            }
        } catch {
            return .failure(.operationFailed(error.localizedDescription, kind: .unspecified))
        }
    }

    /// Fetch drive status and subscribe to events
    private func fetchStatusAndSubscribe() async {
        guard let client = client else { return }

        // First, fetch current drive status
        do {
            let request = Beebium_GetDriveStatusRequest()
            let response = try await client.getDriveStatus(request).response.get()

            await MainActor.run {
                self.hasDiscController = response.hasDiscController_p
                self.controllerType = response.controllerType
                self.drives = response.drives
                self.isLoaded = true
                self.errorMessage = nil
            }
        } catch {
            await MainActor.run {
                self.errorMessage = "Failed to get drive status: \(error.localizedDescription)"
                self.isLoaded = false
            }
            return
        }

        // Fetch the shipped blank disc templates. A failure here is not fatal to
        // the drive view -- the New Blank Disc submenu is simply left empty.
        do {
            let response = try await client.listBlankDiscs(Beebium_ListBlankDiscsRequest())
                .response.get()
            await MainActor.run { self.blankDiscs = response.discs }
        } catch {
            NSLog("[DiscClient] ListBlankDiscs failed: \(error.localizedDescription)")
            await MainActor.run { self.blankDiscs = [] }
        }

        // Fetch the server's floppy-disc library for the Library submenu. Like
        // the blank templates, a failure here is not fatal: the submenu is
        // simply empty, which it renders as "No library discs for this machine".
        if let libraryClient = libraryClient {
            do {
                var request = Beebium_ListLibraryRequest()
                request.kind = .floppyDisc
                let response = try await libraryClient.listLibrary(request).response.get()
                let discs = response.items.map {
                    LibraryEntry(id: $0.id, title: $0.title,
                                usable: $0.usable, description: $0.description_p,
                                writable: $0.writable,
                                origin: $0.origin == .preset ? .preset : .builtin)
                }
                await MainActor.run { self.libraryDiscs = discs }
            } catch {
                NSLog("[DiscClient] ListLibrary failed: \(error.localizedDescription)")
                await MainActor.run { self.libraryDiscs = [] }
            }
        }

        // Then subscribe to streaming events
        let request = Beebium_SubscribeDiscEventsRequest()

        let call = client.subscribeDiscEvents(request) { [weak self] event in
            Task { @MainActor [weak self] in
                self?.handleEvent(event)
            }
        }

        // Wait for stream to complete or be cancelled
        do {
            _ = try await call.status.get()
        } catch {
            await MainActor.run {
                if self.isLoaded {
                    self.errorMessage = "Disc event stream ended: \(error.localizedDescription)"
                }
            }
        }
    }

    /// The drives array after a write-failure change for `driveIndex`: the
    /// server's sentence is stored on that drive (an empty sentence clears it),
    /// so the row shows the warning while the image cannot be written and drops
    /// it once it can. Pure, and an out-of-range index is a no-op, so the show
    /// and the clear are unit-tested without a server.
    nonisolated static func applyingWriteFailure(_ sentence: String, toDrive driveIndex: Int,
                                                 in drives: [Beebium_DriveStatus]) -> [Beebium_DriveStatus] {
        guard drives.indices.contains(driveIndex) else { return drives }
        var updated = drives
        updated[driveIndex].writeFailure = sentence
        return updated
    }

    /// Handle incoming disc events
    func handleEvent(_ event: Beebium_DiscEvent) {
        let driveIndex = Int(event.drive)

        switch event.type {
        case .discEventInserted:
            // Update drive state to loaded
            if driveIndex < drives.count {
                drives[driveIndex].state = .loaded
                drives[driveIndex].discURL = event.discURL
                // A freshly inserted disc carries no pending write failure.
                drives[driveIndex].writeFailure = ""
                if event.hasDisc {
                    drives[driveIndex].disc = event.disc
                    drives[driveIndex].discName = event.disc.name
                    drives[driveIndex].writeProtected = event.disc.writeProtected
                }
            }

        case .discEventEjected, .discEventForceEjected:
            // Update drive state to empty
            if driveIndex < drives.count {
                drives[driveIndex].state = .empty
                drives[driveIndex].discName = ""
                drives[driveIndex].discURL = ""
                drives[driveIndex].writeProtected = false
                drives[driveIndex].libraryID = ""
                drives[driveIndex].libraryTitle = ""
                // The disc has left the drive: whatever failure it carried is no
                // longer the drive's condition. The lost-data sentence a forced
                // eject returns is shown from the eject response, not the row.
                drives[driveIndex].writeFailure = ""
                drives[driveIndex].clearDisc()
            }

        case .discEventEjectRequested:
            // Update drive state to ejecting
            if driveIndex < drives.count {
                drives[driveIndex].state = .ejecting
            }

        case .discEventEjectCancelled:
            // Revert to loaded state (eject was cancelled). A safe eject already
            // accepted whose final write then failed arrives this way, carrying
            // the sentence, so apply it to the row.
            if driveIndex < drives.count {
                drives[driveIndex].state = .loaded
            }
            drives = Self.applyingWriteFailure(
                event.writeFailure, toDrive: driveIndex, in: drives)

        case .discEventWriteFailureChanged:
            // The image file can no longer be written, or now can again: show or
            // clear the sentence on the drive's row.
            drives = Self.applyingWriteFailure(
                event.writeFailure, toDrive: driveIndex, in: drives)

        case .discEventMotorOn:
            if driveIndex < drives.count {
                drives[driveIndex].motorOn = true
            }

        case .discEventMotorOff:
            if driveIndex < drives.count {
                drives[driveIndex].motorOn = false
            }

        case .discEventUnknown, .UNRECOGNIZED:
            break
        }
    }
}
