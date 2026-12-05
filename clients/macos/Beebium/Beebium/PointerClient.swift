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

/// Client for `PointerService`: it lists the machine's pointing device, opens
/// the one `StreamPointer` the hover controller feeds, and watches the pointer's
/// status.
///
/// The pointing device is configured at machine start and does not change while
/// the machine runs (no hardware hot-swap, as with every other peripheral), so
/// `ListPointers` is a one-shot fetch when the channel comes up, like
/// `PeripheralsClient`. When it names a device this client builds a
/// `PointerController` and gives it the host-pointer seam and the renderer's
/// geometry; when it names none, no stream opens and nothing is ever sent.
///
/// This client is the controller's `PointerStreamSink`: it drives the
/// client-streaming RPC. Ending the stream releases every button on the server,
/// and an open stream keeps the server from exiting, so the stream is ended
/// promptly on disconnect.
@MainActor
final class PointerClient: ObservableObject, Disconnectable, PointerStreamSink {

    /// The devices the server listed. Empty when none is attached. Published for
    /// any future surface; milestone 2 has no pointer UI.
    @Published private(set) var pointers: [PointerDevice] = []

    /// The guest pointer's status, surfaced from `WatchPointerStatus`. No UI yet.
    let statusModel = PointerStatusModel()

    /// The hover controller for the attached device, or nil when none is
    /// attached. Exposed so the view wiring can reach it if needed.
    private(set) var controller: PointerController?

    private var client: Beebium_PointerServiceNIOClient?
    private var streamCall: ClientStreamingCall<Beebium_PointerEvent, Beebium_StreamPointerResponse>?
    private var statusCall: ServerStreamingCall<Beebium_WatchPointerStatusRequest, Beebium_PointerStatus>?
    private var statusGeneration: UInt64 = 0

    // The host side, set by the view wiring. Held here because the controller is
    // not built until ListPointers returns, which may be after the view is made;
    // whichever order they arrive in, the controller is wired once both are in.
    private weak var hostPointer: HostPointer?
    private weak var geometrySource: RenderGeometrySource?
    private var viewSize: CGSize?

    /// The View menu's "Host Pointer" state, persisted in UserDefaults and
    /// pushed down from the SwiftUI layer. Kept so a controller built later (on
    /// ListPointers) starts with the current value.
    private var hostPointerVisibility: HostPointerVisibility = .shownWhenApart

    func connect(channel: GRPCChannel) {
        client = Beebium_PointerServiceNIOClient(channel: channel)
        Task { @MainActor in await self.refreshAndStart() }
    }

    func disconnect() {
        endStream()
        statusCall?.cancel(promise: nil)
        statusCall = nil
        statusGeneration &+= 1
        client = nil
        controller = nil
        pointers = []
        statusModel.reset()
    }

    // MARK: - Host-side wiring (from the view)

    /// Give the controller the production host-pointer seam. Kept even before a
    /// controller exists, and applied when one is built.
    func setHostPointer(_ hostPointer: HostPointer) {
        self.hostPointer = hostPointer
        wireControllerIfPossible()
    }

    /// Give the controller the renderer's geometry source (the view-to-frame
    /// mapping), as the selection coordinator is given it.
    func setGeometrySource(_ geometrySource: RenderGeometrySource) {
        self.geometrySource = geometrySource
        wireControllerIfPossible()
    }

    /// Update the live view size the mapping uses. Forwarded to the controller
    /// when there is one.
    func updateViewSize(_ size: CGSize) {
        viewSize = size
        controller?.viewSize = size
    }

    /// Set the "Host Pointer" state. Stored (so a controller built later picks
    /// it up) and pushed to the live controller.
    func setHostPointerVisibility(_ visibility: HostPointerVisibility) {
        hostPointerVisibility = visibility
        controller?.setHostPointerVisibility(visibility)
    }

    private func wireControllerIfPossible() {
        guard let controller, let hostPointer, let geometrySource else { return }
        controller.viewSize = viewSize
        controller.attach(hostPointer: hostPointer, geometrySource: geometrySource)
    }

    // MARK: - Lifecycle

    private func refreshAndStart() async {
        guard let client else { return }
        do {
            let response = try await client.listPointers(
                Beebium_ListPointersRequest()).response.get()
            let devices = response.pointers.map { description in
                PointerDevice(id: description.pointerID,
                              displayName: description.displayName,
                              buttonIDs: description.buttons.map { $0.id },
                              buttonNames: description.buttons.map { $0.displayName })
            }
            pointers = devices
            // Milestone 2 drives one device. A machine with no pointing device
            // opens no stream, so nothing is sent and the view behaves as today.
            guard let device = devices.first else { return }
            startStreaming(device: device, client: client)
        } catch {
            // UNIMPLEMENTED from a server built before PointerService, or any
            // transport error: no pointer this session, nothing sent.
            NSLog("[PointerClient] ListPointers failed: %@", error.localizedDescription)
        }
    }

    private func startStreaming(device: PointerDevice, client: Beebium_PointerServiceNIOClient) {
        let controller = PointerController(device: device, sink: self)
        self.controller = controller
        controller.setHostPointerVisibility(hostPointerVisibility)
        wireControllerIfPossible()

        let call = client.streamPointer()
        streamCall = call
        controller.beginStream()

        // The stream's response/status complete when it ends; log a loss but do
        // not tear the client down here -- disconnect() owns teardown.
        call.status.whenComplete { result in
            if case .success(let status) = result, status.code != .ok,
               status.code != .cancelled {
                NSLog("[PointerClient] StreamPointer ended: %@", status.description)
            }
        }

        subscribeStatus(device: device, client: client)
    }

    private func subscribeStatus(device: PointerDevice,
                                 client: Beebium_PointerServiceNIOClient) {
        statusGeneration &+= 1
        let generation = statusGeneration

        var request = Beebium_WatchPointerStatusRequest()
        request.pointerID = device.id
        let call = client.watchPointerStatus(request) { [weak self] status in
            Task { @MainActor [weak self] in
                guard let self, generation == self.statusGeneration else { return }
                self.statusModel.apply(status)
                // The same status drives the cursor-ownership decision.
                self.controller?.updateGuestStatus(
                    observer: PointerStatusModel.observerKind(status.observer),
                    converged: status.converged,
                    constrained: status.constrained)
            }
        }
        statusCall = call
    }

    /// End the `StreamPointer` call. Releases every button on the server and
    /// lets the server exit; idempotent.
    private func endStream() {
        // Never leave the host cursor hidden when the stream goes away.
        controller?.showHostCursor()
        if let streamCall {
            _ = streamCall.sendEnd()
        }
        streamCall = nil
        controller = nil
    }

    // MARK: - PointerStreamSink

    func send(_ event: Beebium_PointerEvent) {
        // Fire and forget: a client-streaming call keeps submission order, so
        // the guest sees events in the order the host made them.
        _ = streamCall?.sendMessage(event)
    }
}
