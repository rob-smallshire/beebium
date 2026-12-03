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

import CoreGraphics
import Foundation

// MARK: - Guest pointer status (surfaced, no UI yet)

/// The slice of `WatchPointerStatus` a client acts on, as a small observable
/// model. Milestone 2 only populates it; milestone 3 drives the cursor and the
/// quiet indicator from it. Kept wire-free so a view never imports the
/// generated `PointerStatus`.
@MainActor
final class PointerStatusModel: ObservableObject {
    @Published private(set) var observer: PointerObserverKind = .none
    /// The server's estimate of the guest pointer, in frame pixels. Absent
    /// until the server has seen a position.
    @Published private(set) var guestPosition: CGPoint?
    /// The guest's pointer is where the host's is.
    @Published private(set) var converged = false
    /// The guest is not letting its pointer follow (a dialog pinning it, the
    /// ROM idle). Drives the quiet indicator in milestone 3.
    @Published private(set) var constrained = false

    /// The quiet indicator text shown while the guest is holding the pointer
    /// (a dialog pinning its arrow, *MOUSE OFF, the ROM idle). Shown in the
    /// status bar when `constrained`, gone when it clears.
    static let machineHoldsPointerText = "The machine holds the pointer"

    func apply(_ status: Beebium_PointerStatus) {
        observer = Self.observerKind(status.observer)
        guestPosition = status.hasGuestPosition
            ? CGPoint(x: CGFloat(status.guestPosition.x), y: CGFloat(status.guestPosition.y))
            : nil
        converged = status.converged
        constrained = status.constrained
    }

    func reset() {
        observer = .none
        guestPosition = nil
        converged = false
        constrained = false
    }

    static func observerKind(_ observer: Beebium_PointerObserver) -> PointerObserverKind {
        switch observer {
        case .memory: return .memory
        case .sprite: return .sprite
        case .none, .UNRECOGNIZED: return .none
        }
    }
}

// MARK: - Controller

/// Turns the host pointer's events into `PointerService` events for one machine
/// window's pointing device, in hover mode: a position in frame pixels whenever
/// the host pointer is over the display, `left_display` when it is not, and the
/// full state of every button on every event. It runs open-loop this milestone
/// -- the server closes the loop on the guest's own pointer -- so the controller
/// never reads back where the guest pointer is; it only sends.
///
/// The controller holds no AppKit type and no channel: it takes host samples
/// from the `HostPointer` seam and emits to a `PointerStreamSink`, so the
/// translation (the view-to-frame mapping, the button mapping, the sequence
/// numbers) is exercised in tests without a window or a server.
@MainActor
final class PointerController {

    /// The device whose stream this controller feeds, or nil when the machine
    /// lists no pointing device -- in which case nothing is ever sent.
    private let device: PointerDevice?

    private weak var sink: PointerStreamSink?
    private weak var geometrySource: RenderGeometrySource?
    private weak var hostPointer: HostPointer?

    /// The view's current size, kept so the mapping uses the live window shape
    /// (only its aspect matters, which points and backing pixels share). Set by
    /// the view as it is laid out, as the selection coordinator's is.
    var viewSize: CGSize?

    /// The client's sequence number, rising within the stream. Pre-incremented,
    /// so the first event carries 1.
    private var sequence: UInt64 = 0

    /// The device-button set of the last `left_display` emitted, so a run of
    /// off-display samples does not resend an identical leave for every mouse
    /// move in the letterbox. Cleared whenever a position is sent. Positions
    /// themselves are never coalesced.
    private var lastLeftDisplayButtons: Set<Int>?

    // MARK: - Cursor ownership (milestone 3)
    //
    // While the host pointer is over the display and the guest owns the pointer
    // (the server reports it following, converged, and not constrained), the
    // host cursor is hidden over the display so the guest's pointer is the only
    // one the hand sees. Over the letterbox or outside the view it is always
    // shown. Holding Command or the "Show Host Pointer" toggle reveals it. The
    // decision is pure (`shouldHideHostCursor`); the controller holds the inputs
    // and asks the seam to hide or show only when the answer changes.

    /// Whether the host pointer is over the active display area (not the
    /// letterbox, not off the view). Updated from each sample.
    private var pointerOverDisplay = false

    /// The host Command key, fed separately from the samples: the view drops a
    /// sample made under Command (it is the host's qualifier), so Command's own
    /// transitions reach the controller through `setCommandHeld`.
    private var commandHeld = false

    /// The "Show Host Pointer" View-menu toggle: when on, the host cursor is
    /// always shown over the display, the loop unchanged.
    private var showHostPointerAlways = false

    /// The guest-pointer status the server reports, mirrored for the decision.
    private var guestObserver: PointerObserverKind = .none
    private var guestConverged = false
    private var guestConstrained = false

    /// The hidden state last asked of the seam, so an unchanged decision asks
    /// for nothing.
    private var cursorHidden = false

    init(device: PointerDevice?, sink: PointerStreamSink?) {
        self.device = device
        self.sink = sink
    }

    /// Wire the controller to the host seam and the geometry. The seam then
    /// delivers every host sample here. Milestone 2 never asks the seam to hide
    /// the cursor.
    func attach(hostPointer: HostPointer, geometrySource: RenderGeometrySource) {
        self.hostPointer = hostPointer
        self.geometrySource = geometrySource
        hostPointer.onSample = { [weak self] sample in self?.handle(sample) }
    }

    /// Begin a fresh stream: restart the sequence and forget any off-display
    /// state. Called when a pointer's stream opens.
    func beginStream() {
        sequence = 0
        lastLeftDisplayButtons = nil
    }

    // MARK: - Event translation

    func handle(_ sample: HostPointerSample) {
        guard let device, let sink else { return }  // nothing listed: nothing sent

        // Command is the host's qualifier: nothing made under it reaches the
        // guest. The view already routes a Command drag to text selection and
        // does not forward under Command; this is the matching guard, so a
        // Command input can never reach the guest at either layer.
        if sample.commandHeld { return }

        let pressed = Self.pressedDeviceButtonIndices(
            buttons: sample.buttons, option: sample.optionHeld)

        switch sample.kind {
        case .moved(let point):
            if let pixel = framePixel(forNormalizedPoint: point),
               pixel.x.isFinite, pixel.y.isFinite {
                lastLeftDisplayButtons = nil
                pointerOverDisplay = true
                var position = Beebium_FramePosition()
                position.x = Float(pixel.x)
                position.y = Float(pixel.y)
                emit(.position(position), pressed: pressed, device: device, sink: sink)
            } else {
                // Outside the active display area -- the letterbox or pillarbox,
                // which count as off the display -- or an ill-formed geometry
                // that could only yield a non-finite pixel (which the server
                // rejects). Either way the pointer is not over anything to hit.
                pointerOverDisplay = false
                emitLeftDisplay(pressed: pressed, device: device, sink: sink)
            }
        case .left:
            pointerOverDisplay = false
            emitLeftDisplay(pressed: pressed, device: device, sink: sink)
        }

        updateCursorOwnership()
    }

    // MARK: - Cursor ownership

    /// The View toggle: when on, the host cursor is always shown over the
    /// display.
    func setShowHostPointerAlways(_ always: Bool) {
        guard showHostPointerAlways != always else { return }
        showHostPointerAlways = always
        updateCursorOwnership()
    }

    /// The host Command key's state, fed from the view's modifier events.
    func setCommandHeld(_ held: Bool) {
        guard commandHeld != held else { return }
        commandHeld = held
        updateCursorOwnership()
    }

    /// The guest-pointer status the server reports, which decides ownership.
    func updateGuestStatus(observer: PointerObserverKind, converged: Bool, constrained: Bool) {
        guestObserver = observer
        guestConverged = converged
        guestConstrained = constrained
        updateCursorOwnership()
    }

    /// Force the host cursor shown and forget the over-display and Command
    /// state. Called on teardown (disconnect, focus loss) so the cursor is
    /// never left hidden.
    func showHostCursor() {
        pointerOverDisplay = false
        commandHeld = false
        updateCursorOwnership()
    }

    /// Whether the host cursor should be hidden over the display. Pure, so each
    /// combination is unit-tested. Hidden only while the pointer is over the
    /// display, the guest owns it (an observer, converged, not constrained),
    /// and neither reveal control is in force.
    static func shouldHideHostCursor(overDisplay: Bool, observer: PointerObserverKind,
                                     converged: Bool, constrained: Bool,
                                     commandHeld: Bool, showAlways: Bool) -> Bool {
        guard overDisplay else { return false }      // letterbox or off the view
        if commandHeld || showAlways { return false }  // reveal controls
        return observer != .none && converged && !constrained
    }

    private func updateCursorOwnership() {
        guard let hostPointer else { return }
        let hide = Self.shouldHideHostCursor(
            overDisplay: pointerOverDisplay, observer: guestObserver,
            converged: guestConverged, constrained: guestConstrained,
            commandHeld: commandHeld, showAlways: showHostPointerAlways)
        guard hide != cursorHidden else { return }   // unchanged: ask for nothing
        cursorHidden = hide
        hostPointer.setCursorHidden(hide)
    }

    private func emit(_ input: Beebium_PointerEvent.OneOf_Input,
                      pressed: Set<Int>, device: PointerDevice, sink: PointerStreamSink) {
        sequence &+= 1
        var event = Beebium_PointerEvent()
        event.pointerID = device.id
        event.sequence = sequence
        event.input = input
        event.buttons = device.buttonIDs.enumerated().map { index, id in
            var state = Beebium_ButtonState()
            state.id = id
            state.pressed = pressed.contains(index)
            return state
        }
        sink.send(event)
    }

    private func emitLeftDisplay(pressed: Set<Int>, device: PointerDevice, sink: PointerStreamSink) {
        // One leave is enough until something changes: resending an identical
        // left_display for every move in the letterbox would be noise, not the
        // view's event rate that positions are sent at.
        if lastLeftDisplayButtons == pressed { return }
        lastLeftDisplayButtons = pressed
        emit(.leftDisplay(true), pressed: pressed, device: device, sink: sink)
    }

    /// A normalised view point mapped to a frame pixel, or nil when it falls
    /// outside the active display area. Uses the live window shape, exactly as
    /// the text selection does.
    private func framePixel(forNormalizedPoint point: CGPoint) -> CGPoint? {
        guard var geometry = geometrySource?.captureRenderGeometry() else { return nil }
        if let viewSize, viewSize.width > 0, viewSize.height > 0 {
            geometry.drawableSize = viewSize
        }
        guard let hit = ScreenCoordinateMapper.framePixel(
            normalizedPoint: point, geometry: geometry) else { return nil }
        return hit.pixel
    }

    // MARK: - Button mapping (pure, testable)

    /// The device buttons a set of host buttons presses, by the device's
    /// left-to-right index: left is the first button, right the third, middle
    /// the second. Option remaps a left press to the middle button, for the
    /// one- and two-button mice and trackpads that have no middle button;
    /// Command is handled by the caller (it presses nothing).
    static func pressedDeviceButtonIndices(buttons: HostButtons, option: Bool) -> Set<Int> {
        var pressed: Set<Int> = []
        if buttons.contains(.left) {
            pressed.insert(option ? 1 : 0)
        }
        if buttons.contains(.middle) {
            pressed.insert(1)
        }
        if buttons.contains(.right) {
            pressed.insert(2)
        }
        return pressed
    }
}
