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

import AppKit
import Combine
import MetalKit

/// Custom MTKView subclass that handles keyboard input.
///
/// MTKView doesn't accept keyboard input by default. This subclass overrides
/// the necessary methods to receive and process keyboard events, forwarding
/// them to the KeyboardClient for transmission to the emulator.
final class KeyboardMTKView: MTKView, NSMenuItemValidation {

    /// Keyboard client for sending key events to the server
    weak var keyboardClient: KeyboardClient?

    /// Indicator client for LED states (used by Touch Bar)
    weak var indicatorClient: IndicatorClient?

    /// Touch Bar manager for creating and managing the Touch Bar
    var touchBarManager: BeebiumTouchBarManager?

    /// Types pasted text on the emulated keyboard
    weak var pasteCoordinator: PasteCoordinator?

    /// Reads the MODE 7 screen for copying
    weak var videoClient: VideoClient?

    /// Owns text selection and copy over the frozen display.
    weak var selectionCoordinator: SelectionCoordinator? {
        didSet { setUpSelectionOverlay() }
    }

    /// Draws the marquee and run highlights above the Metal frame.
    private let selectionOverlayView = SelectionOverlayView()

    /// Redraws the overlay whenever the selection or its highlights change.
    private var selectionObserver: AnyCancellable?

    /// Track previous modifier flags for change detection
    private var lastModifiers: NSEvent.ModifierFlags = []

    /// The host-pointer seam this view feeds in hover mode (the future BBC
    /// mouse, now built). The view reads mouse events off AppKit and hands the
    /// seam a normalised point and the buttons; the seam's controller maps that
    /// to the guest. nil until wired, and only consulted while a pointing
    /// device is active. Held strongly: the view is the seam's owner (the
    /// client keeps only a weak reference), so it lives as long as the view.
    var hostPointer: HostPointer?

    /// The pointer client, consulted for whether a pointing device is attached
    /// (so the view behaves exactly as before when none is) and told the view's
    /// size for the view-to-frame mapping.
    weak var pointerClient: PointerClient?

    /// Tracking area for hover (mouse-moved) and enter/leave over the view.
    private var pointerTrackingArea: NSTrackingArea?

    /// Supplies the cursor to install over the view, or nil for the real
    /// cursor. Set by the production host-pointer seam, which owns the
    /// (invisible) cursor; the view only installs it as a cursor rect so AppKit
    /// confines it and restores the real cursor on leave. nil until wired.
    var hostCursorRectProvider: (() -> NSCursor?)?

    // MARK: - First Responder

    override var acceptsFirstResponder: Bool {
        return true
    }

    override func becomeFirstResponder() -> Bool {
        return true
    }

    // MARK: - Selection (Cmd-drag over the display)

    /// A Cmd-drag selects text; the qualifier held picks the interpretation. A
    /// plain drag is reserved for the machine (the future BBC mouse), and a
    /// plain click gives the machine back by dismissing any live selection.
    override func mouseDown(with event: NSEvent) {
        if event.modifierFlags.contains(.command), let coordinator = selectionCoordinator {
            coordinator.begin(
                atNormalizedPoint: normalizedPoint(for: event),
                interpretation: Self.selectionInterpretation(for: event.modifierFlags))
            // The selection now owns the qualifier modifiers, so from here
            // flagsChanged is swallowed rather than forwarded (see below). A
            // modifier still held on the BBC -- e.g. a SHIFT pressed before the
            // Cmd-drag -- would therefore never receive its release and stick.
            // Release everything now; the user re-presses after the selection
            // ends, exactly as on focus loss.
            keyboardClient?.releaseAllKeys()
            lastModifiers = event.modifierFlags
            return
        }
        if let coordinator = selectionCoordinator, coordinator.isSelecting {
            coordinator.cancel()
            return
        }
        if forwardPointerIfActive(event) { return }
        super.mouseDown(with: event)
    }

    override func mouseDragged(with event: NSEvent) {
        if let coordinator = selectionCoordinator, coordinator.isSelecting {
            coordinator.update(toNormalizedPoint: normalizedPoint(for: event))
            return
        }
        if forwardPointerIfActive(event) { return }
        super.mouseDragged(with: event)
    }

    /// The selection stays live after the mouse comes up, so the user can change
    /// the interpretation and copy. Escape or a plain click dismisses it.
    override func mouseUp(with event: NSEvent) {
        if let coordinator = selectionCoordinator, coordinator.isSelecting { return }
        if forwardPointerIfActive(event) { return }
        super.mouseUp(with: event)
    }

    // MARK: - Pointing device (hover mode)

    // The right and middle (other) buttons never drive text selection, so they
    // forward straight to the pointing device. The full button state travels on
    // every event (read from NSEvent.pressedMouseButtons), so whichever button
    // triggered the event, the guest sees the complete picture.
    override func rightMouseDown(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.rightMouseDown(with: event)
    }

    override func rightMouseDragged(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.rightMouseDragged(with: event)
    }

    override func rightMouseUp(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.rightMouseUp(with: event)
    }

    override func otherMouseDown(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.otherMouseDown(with: event)
    }

    override func otherMouseDragged(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.otherMouseDragged(with: event)
    }

    override func otherMouseUp(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.otherMouseUp(with: event)
    }

    /// Hover: with a pointing device attached the guest pointer follows the host
    /// pointer over the view even with no button down.
    override func mouseMoved(with event: NSEvent) {
        if forwardPointerIfActive(event) { return }
        super.mouseMoved(with: event)
    }

    override func mouseEntered(with event: NSEvent) {
        forwardPointerIfActive(event)
        super.mouseEntered(with: event)
    }

    /// Leaving the view tells the guest the host pointer went off the display,
    /// so the guest pointer stays where it was rather than following off-screen.
    override func mouseExited(with event: NSEvent) {
        if pointerIsActive { hostPointer?.viewPointerLeft() }
        super.mouseExited(with: event)
    }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let existing = pointerTrackingArea {
            removeTrackingArea(existing)
            pointerTrackingArea = nil
        }
        let area = NSTrackingArea(
            rect: bounds,
            options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect],
            owner: self, userInfo: nil)
        addTrackingArea(area)
        pointerTrackingArea = area
    }

    /// Install the host-pointer seam's cursor over the view when it asks for
    /// one (the invisible cursor, while the guest owns the pointer). AppKit
    /// confines the rect to the view and restores the real cursor on leave, so
    /// the host cursor can never be left hidden.
    override func resetCursorRects() {
        super.resetCursorRects()
        if let cursor = hostCursorRectProvider?() {
            addCursorRect(bounds, cursor: cursor)
        }
    }

    /// Re-evaluate the host cursor rect. The seam calls this when its desired
    /// state changes with no mouse movement (a status, Command, or toggle
    /// change); invalidating the rects makes AppKit re-apply the cursor under
    /// the pointer at once.
    func refreshHostCursorRects() {
        window?.invalidateCursorRects(for: self)
    }

    /// Whether a pointing device is attached and streaming. When false, the
    /// view forwards nothing and behaves exactly as it did before.
    private var pointerIsActive: Bool { pointerClient?.controller != nil }

    /// Forward one host mouse event to the pointing device, if one is active and
    /// the event is the guest's (not a Command qualifier and not a live
    /// selection). Returns whether it was forwarded, so the caller can fall
    /// through to the default handling when it was not.
    @discardableResult
    private func forwardPointerIfActive(_ event: NSEvent) -> Bool {
        guard pointerIsActive, let hostPointer else { return false }
        let selecting = selectionCoordinator?.isSelecting ?? false
        let command = event.modifierFlags.contains(.command)
        guard PointerInputRouting.reachesGuest(
            commandHeld: command, selectionActive: selecting) else { return false }
        hostPointer.viewPointer(
            movedToNormalizedPoint: normalizedPoint(for: event),
            buttons: Self.hostButtons(fromPressedMask: NSEvent.pressedMouseButtons),
            optionHeld: event.modifierFlags.contains(.option),
            commandHeld: command)
        return true
    }

    /// The host buttons down, from `NSEvent.pressedMouseButtons`: bit 0 left,
    /// bit 1 right, bit 2 middle.
    static func hostButtons(fromPressedMask mask: Int) -> HostButtons {
        var buttons: HostButtons = []
        if mask & (1 << 0) != 0 { buttons.insert(.left) }
        if mask & (1 << 1) != 0 { buttons.insert(.right) }
        if mask & (1 << 2) != 0 { buttons.insert(.middle) }
        return buttons
    }

    /// The interpretation a held modifier selects: none is rows, Option is a
    /// rectangle, Shift is anywhere. Shift wins if both are held.
    static func selectionInterpretation(for flags: NSEvent.ModifierFlags)
        -> ScreenSelectionInterpretation {
        if flags.contains(.shift) { return .anywhere }
        if flags.contains(.option) { return .rectangle }
        return .rows
    }

    /// A mouse event's location as a normalised, top-left-origin point over the
    /// view, which is what the coordinate mapper works in. The Metal view is not
    /// flipped (y up), so the vertical axis is inverted here.
    private func normalizedPoint(for event: NSEvent) -> CGPoint {
        let local = convert(event.locationInWindow, from: nil)
        let width = max(bounds.width, 1)
        let height = max(bounds.height, 1)
        return CGPoint(x: local.x / width, y: 1 - local.y / height)
    }

    // MARK: - Selection overlay

    private func setUpSelectionOverlay() {
        if selectionOverlayView.superview == nil {
            selectionOverlayView.frame = bounds
            selectionOverlayView.autoresizingMask = [.width, .height]
            // Layer-backed so it composites cleanly above the Metal layer.
            selectionOverlayView.wantsLayer = true
            addSubview(selectionOverlayView)
        }
        selectionCoordinator?.viewSize = bounds.size
        selectionObserver = selectionCoordinator?.objectWillChange
            .receive(on: RunLoop.main)
            .sink { [weak self] in self?.refreshSelectionOverlay() }
        refreshSelectionOverlay()
    }

    private func refreshSelectionOverlay() {
        guard let coordinator = selectionCoordinator, coordinator.isSelecting,
              let geometry = coordinator.mappingGeometry else {
            selectionOverlayView.isHidden = true
            selectionOverlayView.rangeRects = []
            selectionOverlayView.highlightRects = []
            selectionOverlayView.marqueeRect = nil
            selectionOverlayView.interpretationLabel = nil
            selectionOverlayView.selectionAnchor = nil
            selectionOverlayView.selectionBounds = nil
            return
        }
        selectionOverlayView.isHidden = false
        let size = bounds.size
        selectionOverlayView.rangeRects = coordinator.rangeRects.map {
            ScreenCoordinateMapper.viewRect(frameRect: $0, geometry: geometry, viewSize: size)
        }
        selectionOverlayView.highlightRects = coordinator.highlightRects.map {
            ScreenCoordinateMapper.viewRect(frameRect: $0, geometry: geometry, viewSize: size)
        }
        selectionOverlayView.marqueeRect = coordinator.marqueeRect.map {
            ScreenCoordinateMapper.viewRect(frameRect: $0, geometry: geometry, viewSize: size)
        }

        // The interpretation label, pinned to the anchor corner (mapped through
        // the same live geometry so it stays registered across a resize) and
        // kept clear of the selection's bounding box.
        selectionOverlayView.interpretationLabel = coordinator.interpretation.overlayLabel
        if let anchorPixel = coordinator.anchorFramePixel {
            let n = ScreenCoordinateMapper.normalizedPoint(
                framePixel: anchorPixel, geometry: geometry)
            selectionOverlayView.selectionAnchor =
                CGPoint(x: n.x * size.width, y: n.y * size.height)
        } else {
            selectionOverlayView.selectionAnchor = nil
        }
        let drawn = selectionOverlayView.rangeRects + selectionOverlayView.highlightRects
            + (selectionOverlayView.marqueeRect.map { [$0] } ?? [])
        selectionOverlayView.selectionBounds =
            drawn.isEmpty ? nil : drawn.dropFirst().reduce(drawn[0]) { $0.union($1) }
    }

    override func setFrameSize(_ newSize: NSSize) {
        super.setFrameSize(newSize)
        // The overlay and the picture must be laid out by one geometry, so the
        // coordinator is told the window's shape before anything is mapped
        // with it -- otherwise a resize mid-selection leaves the highlights
        // fitted to the window as it was.
        selectionCoordinator?.viewSize = newSize
        pointerClient?.updateViewSize(newSize)
        refreshSelectionOverlay()
    }

    // MARK: - Keyboard Events

    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        // Let command-key combinations propagate to the menu system
        if event.modifierFlags.contains(.command) {
            return super.performKeyEquivalent(with: event)
        }
        return false
    }

    override func keyDown(with event: NSEvent) {
        // A silent input takeover (the Cmd-Shift-4 screenshot overlay) can have
        // eaten a modifier's release without the window resigning key, so no
        // focus-loss release fired. This keyDown carries the host's current
        // modifier flags: reconcile any stranded modifier the client still holds
        // before anything else (rule R6), including before the Command early
        // return so it runs even when the key is part of a host chord.
        keyboardClient?.resyncHeldModifiers {
            Self.modifierKeyIsDown(keyCode: $0, rawFlags: event.modifierFlags.rawValue)
        }

        // Command-key combinations are handled by performKeyEquivalent for menu shortcuts
        if event.modifierFlags.contains(.command) {
            return
        }

        // Ignore macOS key repeat - BBC MOS handles its own auto-repeat
        if event.isARepeat {
            return
        }

        // Escape dismisses a live selection and is swallowed, the same rule the
        // paste feature follows below: while a host interaction owns the screen,
        // Escape ends that, and only reaches the Beeb when there is nothing
        // host-side to cancel.
        if event.keyCode == MacKeyCode.escape, let coordinator = selectionCoordinator,
           coordinator.isSelecting {
            coordinator.cancel()
            return
        }

        // Escape stops a paste that is still being typed, and is swallowed
        // rather than passed on: while text is arriving, Escape means "stop
        // this", not "interrupt whatever the machine is running". With no
        // paste in flight it reaches the BBC as usual.
        //
        // Characters already typed stay where they are -- the queue is what is
        // discarded, not the keystrokes the machine has already seen.
        if event.keyCode == MacKeyCode.escape, let coordinator = pasteCoordinator,
           coordinator.isPasting {
            Task { @MainActor in await coordinator.cancel() }
            return
        }

        let input = KeyInput(event: event, source: .physicalKeyboard)
        print("[KBD][in.keyDown] keyCode=\(event.keyCode)"
              + " chars=\(quotedDebug(input.characters))"
              + " charsIgnoringMods=\(quotedDebug(input.charactersIgnoringModifiers))"
              + " mods=[\(formatModifiers(event.modifierFlags))]")

        keyboardClient?.keyDown(input: input)
    }

    override func keyUp(with event: NSEvent) {
        let input = KeyInput(event: event, source: .physicalKeyboard)
        print("[KBD][in.keyUp] keyCode=\(event.keyCode)"
              + " chars=\(quotedDebug(input.characters))"
              + " mods=[\(formatModifiers(event.modifierFlags))]")

        keyboardClient?.keyUp(input: input)
    }

    override func flagsChanged(with event: NSEvent) {
        let current = event.modifierFlags
        let diff = current.symmetricDifference(lastModifiers)
        let keyCode = event.keyCode

        print("[KBD][in.flags] keyCode=\(keyCode)"
              + " current=[\(formatModifiers(current))]"
              + " prev=[\(formatModifiers(lastModifiers))]"
              + " diff=[\(formatModifiers(diff))]")

        // Reconcile against the truth this event carries before acting on it: a
        // silent input takeover (the Cmd-Shift-4 screenshot overlay) can have
        // eaten a modifier's release without the window resigning key, leaving a
        // modifier the client holds that the host no longer does (rule R6).
        keyboardClient?.resyncHeldModifiers {
            Self.modifierKeyIsDown(keyCode: $0, rawFlags: current.rawValue)
        }

        // Hold-to-reveal: Command held shows the host cursor over the display
        // (Command already means "the host's pointer" for Cmd-drag). The view
        // drops a mouse sample made under Command, so Command's own transitions
        // reach the pointer controller only here. Fed on every flags change,
        // including while a selection owns the qualifiers below.
        if pointerIsActive {
            pointerClient?.controller?.setCommandHeld(current.contains(.command))
        }

        // While a host drag owns the screen, further modifiers qualify the
        // selection rather than reaching the machine. Update the interpretation
        // and swallow the change so no spurious modifier press or release is
        // forwarded to the emulated keyboard.
        if let coordinator = selectionCoordinator, coordinator.ownsQualifierModifiers {
            coordinator.setInterpretation(Self.selectionInterpretation(for: current))
            lastModifiers = current
            return
        }

        // Caps Lock uses special handling (toggle sync)
        if diff.contains(.capsLock) {
            keyboardClient?.handleCapsLockToggle()
        }

        // Other modifiers: route through normal mapping system
        // This allows modifier keys to be mapped to BBC keys via keyMappings
        if isModifierKeyCode(keyCode) && keyCode != MacKeyCode.capsLock {
            let isDown = isModifierPressed(keyCode: keyCode, flags: current)
            let input = KeyInput(keyCode: keyCode, source: .physicalKeyboard)
            print("[KBD][in.flags] -> keyCode=\(keyCode) isDown=\(isDown)")

            if isDown {
                // A modifier going down while Command is held is part of a host
                // chord (Cmd-Shift-4 and the like), not machine input, so it is
                // not sent. Its up is still forwarded below and harmlessly
                // dropped by the held-set guard, and a modifier already down
                // when Command arrived keeps its state.
                if Self.shouldForwardModifierDown(
                    keyCode: keyCode, commandHeld: current.contains(.command)) {
                    keyboardClient?.keyDown(input: input)
                } else {
                    print("[KBD][in.flags] -> suppressed (Command chord)")
                }
            } else {
                keyboardClient?.keyUp(input: input)
            }
        }

        lastModifiers = current
    }

    /// Render NSEvent.ModifierFlags as a readable comma-separated list.
    private func formatModifiers(_ flags: NSEvent.ModifierFlags) -> String {
        var parts: [String] = []
        if flags.contains(.shift)    { parts.append("shift") }
        if flags.contains(.control)  { parts.append("control") }
        if flags.contains(.option)   { parts.append("option") }
        if flags.contains(.command)  { parts.append("command") }
        if flags.contains(.function) { parts.append("function") }
        if flags.contains(.capsLock) { parts.append("capsLock") }
        if flags.contains(.numericPad) { parts.append("numericPad") }
        if flags.contains(.help)     { parts.append("help") }
        return parts.joined(separator: ",")
    }

    /// Quote a string with visible escapes so log lines remain on one line.
    private func quotedDebug(_ s: String) -> String {
        var out = "\""
        for scalar in s.unicodeScalars {
            switch scalar {
            case "\"": out += "\\\""
            case "\\": out += "\\\\"
            case "\n": out += "\\n"
            case "\r": out += "\\r"
            case "\t": out += "\\t"
            default:
                if scalar.value < 0x20 || scalar.value == 0x7F {
                    out += String(format: "\\u{%04X}", scalar.value)
                } else {
                    out += String(scalar)
                }
            }
        }
        out += "\""
        return out
    }

    /// Check if a keyCode is a modifier key
    private func isModifierKeyCode(_ keyCode: UInt16) -> Bool {
        switch keyCode {
        case MacKeyCode.shift, MacKeyCode.rightShift,
             MacKeyCode.control, MacKeyCode.rightControl,
             MacKeyCode.option, MacKeyCode.rightOption,
             MacKeyCode.command, MacKeyCode.rightCommand,
             MacKeyCode.function, MacKeyCode.capsLock:
            return true
        default:
            return false
        }
    }

    /// Determine if a specific modifier key is pressed based on its keyCode and current flags
    private func isModifierPressed(keyCode: UInt16, flags: NSEvent.ModifierFlags) -> Bool {
        return Self.modifierKeyIsDown(keyCode: keyCode, rawFlags: flags.rawValue)
    }

    /// Whether a modifier going DOWN should reach the machine, given whether the
    /// host Command key is currently held.
    ///
    /// A Command chord -- Cmd-Shift-4, Cmd-Option-anything -- is the app's, not
    /// the machine's. A SHIFT or CTRL that goes down while Command is already
    /// held belongs to a host shortcut, so it is not sent to the BBC: otherwise
    /// the system overlay the chord invokes (the Cmd-Shift-4 screenshot tool)
    /// swallows the matching up and the BBC modifier sticks (issue #75). Only a
    /// fresh down under Command is suppressed -- a modifier already down when
    /// Command arrived keeps its state and gets its own up as usual. Command's
    /// own keys are never machine input (Command has no BBC key), so they are
    /// not treated as chord members to suppress.
    static func shouldForwardModifierDown(keyCode: UInt16, commandHeld: Bool) -> Bool {
        guard commandHeld else { return true }
        return keyCode == MacKeyCode.command || keyCode == MacKeyCode.rightCommand
    }

    /// Whether a specific physical modifier keyCode is currently down, from a
    /// flagsChanged event's raw modifier bits.
    ///
    /// The coalesced NSEvent.ModifierFlags (.shift, .control, ...) cannot tell
    /// left from right, so releasing one Shift while the other is held leaves
    /// .shift set and the released side is misread as still-down -- its key-up
    /// never fires and SHIFT sticks (the same for CTRL/Option/Command). The
    /// device-dependent left/right bits, carried in the raw flags, disambiguate.
    /// When those bits are absent (some synthetic events) we fall back to the
    /// coalesced flag, preserving the single-modifier behaviour.
    static func modifierKeyIsDown(keyCode: UInt16, rawFlags: UInt) -> Bool {
        // Device-dependent (left/right) masks, as delivered in the raw flags.
        let leftShift: UInt = 0x0002, rightShift: UInt = 0x0004
        let leftControl: UInt = 0x0001, rightControl: UInt = 0x2000
        let leftOption: UInt = 0x0020, rightOption: UInt = 0x0040
        let leftCommand: UInt = 0x0008, rightCommand: UInt = 0x0010
        // Coalesced (device-independent) masks, used as the fallback.
        let shiftFlag: UInt = 0x20000, controlFlag: UInt = 0x40000
        let optionFlag: UInt = 0x80000, commandFlag: UInt = 0x100000
        let functionFlag: UInt = 0x800000

        func down(side: UInt, sibling: UInt, coalesced: UInt) -> Bool {
            if rawFlags & (side | sibling) != 0 {
                return rawFlags & side != 0        // device bits present: use this side
            }
            return rawFlags & coalesced != 0       // no device bits: fall back
        }

        switch keyCode {
        case MacKeyCode.shift:
            return down(side: leftShift, sibling: rightShift, coalesced: shiftFlag)
        case MacKeyCode.rightShift:
            return down(side: rightShift, sibling: leftShift, coalesced: shiftFlag)
        case MacKeyCode.control:
            return down(side: leftControl, sibling: rightControl, coalesced: controlFlag)
        case MacKeyCode.rightControl:
            return down(side: rightControl, sibling: leftControl, coalesced: controlFlag)
        case MacKeyCode.option:
            return down(side: leftOption, sibling: rightOption, coalesced: optionFlag)
        case MacKeyCode.rightOption:
            return down(side: rightOption, sibling: leftOption, coalesced: optionFlag)
        case MacKeyCode.command:
            return down(side: leftCommand, sibling: rightCommand, coalesced: commandFlag)
        case MacKeyCode.rightCommand:
            return down(side: rightCommand, sibling: leftCommand, coalesced: commandFlag)
        case MacKeyCode.function:
            return rawFlags & functionFlag != 0
        default:
            return false
        }
    }

    /// Reset modifier tracking to current state (call on window focus gain)
    func resetModifierTracking() {
        lastModifiers = NSEvent.modifierFlags
    }

    /// Release everything held on the emulated keyboard because focus is
    /// leaving this view -- rule R4 of `docs/frontend-modifier-keys.md`.
    ///
    /// macOS delivers the matching key-up / flagsChanged to whoever gains
    /// focus, so a key or modifier held at this moment would stay stuck down
    /// on the BBC (the "sticky SHIFT" seen mid-game after Cmd-Tab, an alert,
    /// etc.). Local modifier tracking is resynced too, so a later flagsChanged
    /// is diffed against reality rather than stale state.
    ///
    /// This must run synchronously with the focus-loss notification, ahead of
    /// whatever events follow it. Callers must not defer it.
    @MainActor
    func releaseHeldKeysOnFocusLoss() {
        keyboardClient?.releaseAllKeys()
        lastModifiers = []
        // Focus is leaving: the host cursor must be the host's again, and a
        // Command held at this moment will not get its release here (it goes to
        // whoever gains focus), so clear the reveal state too.
        pointerClient?.controller?.showHostCursor()
    }

    // MARK: - Edit Menu

    /// Type the clipboard's text on the emulated keyboard.
    ///
    /// The emulator has no text cursor to insert at, so pasting means typing:
    /// the characters go through the keyboard matrix exactly as if they had
    /// been typed by hand. That works wherever typing works -- in BASIC, in a
    /// text editor, at a game's name prompt -- rather than only where the
    /// operating system happens to be reading a line.
    ///
    /// Long pastes take a while, because the machine can only accept keys as
    /// fast as the MOS scans them. That is the machine's speed, not ours.
    @objc func paste(_ sender: Any?) {
        guard let text = NSPasteboard.general.string(forType: .string) else {
            // Non-text contents (an image, a file promise). Nothing to type.
            NSSound.beep()
            return
        }

        guard !text.isEmpty else { return }

        guard let pasteCoordinator = pasteCoordinator else {
            print("[KeyboardMTKView] paste: no paste coordinator, ignoring")
            NSSound.beep()
            return
        }

        Task { @MainActor in
            if let reason = await pasteCoordinator.paste(text) {
                presentPasteFailure(reason)
            }
        }
    }

    /// Copy the screen's text to the clipboard: the selection in aligned-rows
    /// reading when one is live, or the whole screen aligned when there is not.
    ///
    /// Whatever mode the machine is in, the server reads the text and returns
    /// it; the client never learns the mode. The aligned-rectangle and anywhere
    /// variants are their own Edit-menu commands (Option-Cmd-C, Shift-Cmd-C).
    @objc func copy(_ sender: Any?) {
        guard let coordinator = selectionCoordinator else {
            NSSound.beep()
            return
        }
        Task { @MainActor in
            if await coordinator.copy(.rows) == nil {
                // Read, but nothing on screen was text -- a graphics-only
                // display. Say so rather than silently putting nothing on the
                // clipboard, which would look like the command had worked.
                presentNothingToCopy()
            }
        }
    }

    @MainActor
    private func presentNothingToCopy() {
        guard let window = window else { return }
        let alert = NSAlert()
        alert.messageText = "Nothing to copy"
        alert.informativeText =
            "No text was found on the screen to copy."
        alert.alertStyle = .informational
        alert.addButton(withTitle: "OK")
        alert.beginSheetModal(for: window, completionHandler: nil)
    }

    /// Enable Paste only when there is text to paste and somewhere to put it.
    ///
    /// Without this the Edit menu's Paste item is enabled whenever this view is
    /// first responder, which is always, and choosing it when disconnected
    /// would do nothing with no explanation.
    func validateMenuItem(_ menuItem: NSMenuItem) -> Bool {
        if menuItem.action == #selector(copy(_:)) {
            return selectionCoordinator != nil
        }
        if menuItem.action == #selector(paste(_:)) {
            let hasText = NSPasteboard.general.canReadObject(
                forClasses: [NSString.self], options: nil)
            return hasText && pasteCoordinator != nil
        }
        // Anything else reaching this view is not ours to judge. Menu items
        // with no validator default to enabled, which is AppKit's behaviour
        // for a responder that does not implement validation at all.
        return true
    }

    @MainActor
    private func presentPasteFailure(_ reason: String) {
        guard let window = window else {
            print("[KeyboardMTKView] paste failed with no window: \(reason)")
            return
        }

        let alert = NSAlert()
        alert.messageText = "Could not paste"
        alert.informativeText = reason
        alert.alertStyle = .warning
        alert.addButton(withTitle: "OK")
        alert.beginSheetModal(for: window, completionHandler: nil)
    }

    // MARK: - Focus Handling

    /// Observers for window focus changes (gained / lost)
    private var windowDidBecomeKeyObserver: NSObjectProtocol?
    private var windowDidResignKeyObserver: NSObjectProtocol?

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()

        // Remove old observers if any
        for observer in [windowDidBecomeKeyObserver, windowDidResignKeyObserver] {
            if let observer = observer {
                NotificationCenter.default.removeObserver(observer)
            }
        }
        windowDidBecomeKeyObserver = nil
        windowDidResignKeyObserver = nil

        if let window = window {
            // Become first responder when added to window
            DispatchQueue.main.async { [weak self] in
                window.makeFirstResponder(self)
            }

            // Observe window becoming key to reset modifier tracking
            windowDidBecomeKeyObserver = NotificationCenter.default.addObserver(
                forName: NSWindow.didBecomeKeyNotification,
                object: window,
                queue: .main
            ) { [weak self] _ in
                self?.resetModifierTracking()
            }

            // Observe window losing key focus to release any held keys.
            //
            // The body runs synchronously, via assumeIsolated rather than a
            // `Task { @MainActor in ... }`. The observer already asks for
            // queue: .main, so it is on the main actor in fact; assumeIsolated
            // supplies the compiler's proof of that without moving the work.
            // A Task would defer the release to a later turn of the run loop,
            // behind the events that accompany focus loss -- which is exactly
            // the race rule R4 exists to win. See releaseHeldKeysOnFocusLoss.
            windowDidResignKeyObserver = NotificationCenter.default.addObserver(
                forName: NSWindow.didResignKeyNotification,
                object: window,
                queue: .main
            ) { [weak self] _ in
                MainActor.assumeIsolated {
                    self?.releaseHeldKeysOnFocusLoss()
                }
            }
        }
    }

    deinit {
        for observer in [windowDidBecomeKeyObserver, windowDidResignKeyObserver] {
            if let observer = observer {
                NotificationCenter.default.removeObserver(observer)
            }
        }
    }

    // MARK: - Touch Bar Support

    @available(macOS 10.12.2, *)
    override func makeTouchBar() -> NSTouchBar? {
        return touchBarManager?.getTouchBar()
    }
}
