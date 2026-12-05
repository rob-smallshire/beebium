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

/// The pointing-device hover path, driven entirely through the `HostPointer`
/// seam with a fake: no window, no channel, and -- by construction -- no real
/// cursor. The production seam (`SystemHostPointer`) is file-private and cannot
/// be named here, so a test cannot reach the real cursor or event APIs. A
/// separate guard (TestsAvoidRealCursorTests) enforces that none is named.
@MainActor
final class PointerControllerTests: XCTestCase {

    // MARK: - Fakes

    /// Records every event the controller sends, in order.
    private final class FakeSink: PointerStreamSink {
        var events: [Beebium_PointerEvent] = []
        func send(_ event: Beebium_PointerEvent) { events.append(event) }
    }

    /// A host-pointer seam a test feeds. Uses the protocol's default sample
    /// building, and records the cursor calls so a test can prove none happen.
    private final class FakeHostPointer: HostPointer {
        var onSample: ((HostPointerSample) -> Void)?
        var cursorHiddenCalls: [Bool] = []
        func setCursorHidden(_ hidden: Bool) { cursorHiddenCalls.append(hidden) }
    }

    /// Returns a crafted render geometry, so the view-to-frame mapping can be
    /// checked at more than one window size.
    private final class FakeGeometrySource: RenderGeometrySource {
        var geometry: ScreenRenderGeometry?
        func captureRenderGeometry() -> ScreenRenderGeometry? { geometry }
    }

    // MARK: - Helpers

    /// The AMX mouse's buttons, in the device's left-to-right order.
    private let amx = PointerDevice(
        id: "amx-mouse", displayName: "AMX Mouse",
        buttonIDs: ["execute", "move", "cancel"])

    /// The Marconi RB2 Tracker Ball's buttons, in the device's left-to-right
    /// order. Its centre button is the middle one (index 1), which is the
    /// button Paintball's "Centre button" prompt wants.
    private let rb2 = PointerDevice(
        id: "marconi-rb2-trackerball", displayName: "Marconi RB2 Tracker Ball",
        buttonIDs: ["left", "middle", "right"])

    /// A plain 640x256 display with no borders and no edge margin, laid into a
    /// drawable of the given size. With an aspect-matching drawable the picture
    /// fills the view, so a normalised point maps linearly to frame pixels; a
    /// wider or narrower drawable pillarboxes or letterboxes it.
    private func geometry(drawable: CGSize) -> ScreenRenderGeometry {
        ScreenRenderGeometry(
            drawableSize: drawable,
            textureSize: CGSize(width: 640, height: 256),
            displaySize: CGSize(width: 640, height: 256),
            totalSize: CGSize(width: 640, height: 256),
            borderOffset: .zero,
            parScale: 1.0,
            interlaced: false,
            edgeMargin: 0.0,
            regions: [])
    }

    /// A controller wired to fresh fakes, with the view size and geometry set to
    /// an aspect-correct `size` (so the picture fills the view). Returns the
    /// pieces a test asserts on.
    private func makeController(device: PointerDevice?, size: CGSize = CGSize(width: 640, height: 512))
        -> (controller: PointerController, host: FakeHostPointer, sink: FakeSink, geo: FakeGeometrySource) {
        let sink = FakeSink()
        let host = FakeHostPointer()
        let geo = FakeGeometrySource()
        geo.geometry = geometry(drawable: size)
        let controller = PointerController(device: device, sink: sink)
        controller.viewSize = size
        controller.attach(hostPointer: host, geometrySource: geo)
        controller.beginStream()
        retained.append(controller)
        retained.append(host)
        retained.append(sink)
        retained.append(geo)
        return (controller, host, sink, geo)
    }

    /// Keeps the controller and its fakes alive for the test's lifetime. The
    /// controller holds the sink and the geometry weakly (as it does in the app,
    /// where the client and the renderer own them), and the seam holds the
    /// controller weakly, so without this they would deallocate the moment
    /// `makeController` returned and nothing would be emitted.
    private var retained: [AnyObject] = []

    override func tearDown() {
        retained.removeAll()
        super.tearDown()
    }

    private func pressed(_ event: Beebium_PointerEvent, _ id: String) -> Bool {
        event.buttons.first { $0.id == id }?.pressed ?? false
    }

    // MARK: - Nothing attached

    func testNoDeviceSendsNothing() {
        let (_, host, sink, _) = makeController(device: nil)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.left], optionHeld: false, commandHeld: false)
        host.viewPointerLeft()
        XCTAssertTrue(sink.events.isEmpty,
                      "with no device listed, nothing is ever sent")
    }

    // MARK: - View point -> frame pixels

    func testViewPointMapsToFramePixelsAtTwoWindowSizes() {
        for size in [CGSize(width: 640, height: 512), CGSize(width: 1280, height: 1024)] {
            let (_, host, sink, _) = makeController(device: amx, size: size)
            host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                             buttons: [], optionHeld: false, commandHeld: false)
            XCTAssertEqual(sink.events.count, 1)
            guard case .position(let p)? = sink.events.first?.input else {
                return XCTFail("expected a position event at \(size)")
            }
            // The centre of an aspect-correct view maps to the centre of the
            // 640x256 frame, whatever the window size.
            XCTAssertEqual(p.x, 320, accuracy: 0.5, "x at \(size)")
            XCTAssertEqual(p.y, 128, accuracy: 0.5, "y at \(size)")
        }
    }

    func testOffCentrePointMaps() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.25, y: 0.75),
                         buttons: [], optionHeld: false, commandHeld: false)
        guard case .position(let p)? = sink.events.first?.input else {
            return XCTFail("expected a position event")
        }
        XCTAssertEqual(p.x, 160, accuracy: 0.5)
        XCTAssertEqual(p.y, 192, accuracy: 0.5)
    }

    // MARK: - Sequence

    func testSequenceRisesWithinTheStream() {
        let (_, host, sink, _) = makeController(device: amx)
        for _ in 0..<3 {
            host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                             buttons: [], optionHeld: false, commandHeld: false)
        }
        XCTAssertEqual(sink.events.map { $0.sequence }, [1, 2, 3])
    }

    func testBeginStreamRestartsTheSequence() {
        let (controller, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        controller.beginStream()
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        XCTAssertEqual(sink.events.map { $0.sequence }, [1, 1])
    }

    // MARK: - Buttons

    func testEveryEventCarriesEveryButton() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        XCTAssertEqual(sink.events.first?.buttons.map { $0.id }, ["execute", "move", "cancel"])
    }

    func testLeftMapsToFirstButton() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.left], optionHeld: false, commandHeld: false)
        let event = sink.events[0]
        XCTAssertTrue(pressed(event, "execute"))
        XCTAssertFalse(pressed(event, "move"))
        XCTAssertFalse(pressed(event, "cancel"))
    }

    func testRightMapsToThirdButton() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.right], optionHeld: false, commandHeld: false)
        let event = sink.events[0]
        XCTAssertTrue(pressed(event, "cancel"))
        XCTAssertFalse(pressed(event, "execute"))
        XCTAssertFalse(pressed(event, "move"))
    }

    func testMiddleMapsToSecondButton() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.middle], optionHeld: false, commandHeld: false)
        let event = sink.events[0]
        XCTAssertTrue(pressed(event, "move"))
        XCTAssertFalse(pressed(event, "execute"))
        XCTAssertFalse(pressed(event, "cancel"))
    }

    func testOptionClickIsTheMiddleButton() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.left], optionHeld: true, commandHeld: false)
        let event = sink.events[0]
        XCTAssertTrue(pressed(event, "move"), "Option-left is the middle button")
        XCTAssertFalse(pressed(event, "execute"))
    }

    /// The centre-button case Rob hit by hand on the RB2: on a device listing
    /// left/middle/right, the host middle button and Option+left both press the
    /// centre (index 1) button, the right button presses index 2, and the full
    /// three-button ButtonState array travels on every event. This locks the
    /// client's positional mapping for a left/middle/right device; the real
    /// NSEvent-to-sample path in KeyboardMTKView cannot be unit-tested, but it
    /// reads the same host buttons and the same Option flag into these samples.
    func testRb2CentreButtonMapsByPosition() {
        let (_, host, sink, _) = makeController(device: rb2)

        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.middle], optionHeld: false, commandHeld: false)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.left], optionHeld: true, commandHeld: false)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.right], optionHeld: false, commandHeld: false)

        XCTAssertEqual(sink.events.count, 3)
        for event in sink.events {
            XCTAssertEqual(event.buttons.map { $0.id }, ["left", "middle", "right"],
                           "every event carries the full button state")
        }

        let realMiddle = sink.events[0]
        XCTAssertTrue(pressed(realMiddle, "middle"), "the middle host button is the centre button")
        XCTAssertFalse(pressed(realMiddle, "left"))
        XCTAssertFalse(pressed(realMiddle, "right"))

        let optionMiddle = sink.events[1]
        XCTAssertTrue(pressed(optionMiddle, "middle"), "Option-left is the centre button too")
        XCTAssertFalse(pressed(optionMiddle, "left"))
        XCTAssertFalse(pressed(optionMiddle, "right"))

        let right = sink.events[2]
        XCTAssertTrue(pressed(right, "right"), "the right host button is index 2")
        XCTAssertFalse(pressed(right, "left"))
        XCTAssertFalse(pressed(right, "middle"))
    }

    // MARK: - Command and selection never reach the guest

    func testCommandHeldSendsNothing() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.left], optionHeld: false, commandHeld: true)
        XCTAssertTrue(sink.events.isEmpty, "a Command input never reaches the guest")
    }

    func testRoutingReservesCommandAndSelectionForTheHost() {
        XCTAssertTrue(PointerInputRouting.reachesGuest(commandHeld: false, selectionActive: false))
        XCTAssertFalse(PointerInputRouting.reachesGuest(commandHeld: true, selectionActive: false),
                       "Command is the host's qualifier")
        XCTAssertFalse(PointerInputRouting.reachesGuest(commandHeld: false, selectionActive: true),
                       "a live selection owns the drag")
    }

    // MARK: - Leaving the display

    func testLeavingTheViewSendsLeftDisplayOnce() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointerLeft()
        host.viewPointerLeft()
        XCTAssertEqual(sink.events.count, 1, "a run of leaves is not resent")
        guard case .leftDisplay(let gone)? = sink.events.first?.input else {
            return XCTFail("expected a left_display event")
        }
        XCTAssertTrue(gone)
    }

    func testPointInTheLetterboxIsOffTheDisplay() {
        // A drawable far wider than the content pillarboxes it: a point near the
        // left edge lands in the background, off the display.
        let (controller, host, sink, geo) = makeController(device: amx)
        let wide = CGSize(width: 2560, height: 256)
        geo.geometry = geometry(drawable: wide)
        controller.viewSize = wide  // the mapping uses the live window shape
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.02, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        guard case .leftDisplay? = sink.events.first?.input else {
            return XCTFail("a point in the pillarbox is off the display")
        }
    }

    func testReturningOverTheViewSendsAPositionAfterALeave() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointerLeft()
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        XCTAssertEqual(sink.events.count, 2)
        guard case .leftDisplay? = sink.events[0].input,
              case .position? = sink.events[1].input else {
            return XCTFail("expected left_display then a position")
        }
    }

    // MARK: - Pointer id on every event

    func testEveryEventNamesThePointer() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        host.viewPointerLeft()
        XCTAssertEqual(Set(sink.events.map { $0.pointerID }), ["amx-mouse"])
    }

    // MARK: - No cursor touched this milestone

    func testCursorIsNeverHiddenInMilestone2() {
        let (_, host, sink, _) = makeController(device: amx)
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [.left], optionHeld: false, commandHeld: false)
        host.viewPointerLeft()
        XCTAssertFalse(sink.events.isEmpty)
        XCTAssertTrue(host.cursorHiddenCalls.isEmpty,
                      "hover mode keeps the host cursor visible; nothing hides it")
    }

    // MARK: - Status model

    func testStatusModelReflectsTheGuestPosition() {
        let model = PointerStatusModel()
        var status = Beebium_PointerStatus()
        status.observer = .memory
        var position = Beebium_FramePosition()
        position.x = 100
        position.y = 50
        status.guestPosition = position
        status.converged = true
        status.constrained = false
        model.apply(status)
        XCTAssertEqual(model.observer, .memory)
        XCTAssertEqual(model.guestPosition, CGPoint(x: 100, y: 50))
        XCTAssertTrue(model.converged)
        XCTAssertFalse(model.constrained)
    }

    func testStatusModelHasNoGuestPositionUntilThereIsOne() {
        let model = PointerStatusModel()
        var status = Beebium_PointerStatus()
        status.observer = .none
        status.constrained = true
        model.apply(status)
        XCTAssertNil(model.guestPosition, "absent until the server has a position")
        XCTAssertEqual(model.observer, .none)
        XCTAssertTrue(model.constrained)
    }

    // MARK: - Button mapping (pure)

    func testButtonMappingByIndex() {
        XCTAssertEqual(PointerController.pressedDeviceButtonIndices(buttons: [.left], option: false), [0])
        XCTAssertEqual(PointerController.pressedDeviceButtonIndices(buttons: [.middle], option: false), [1])
        XCTAssertEqual(PointerController.pressedDeviceButtonIndices(buttons: [.right], option: false), [2])
        XCTAssertEqual(PointerController.pressedDeviceButtonIndices(buttons: [.left], option: true), [1])
        XCTAssertEqual(
            PointerController.pressedDeviceButtonIndices(buttons: [.left, .right], option: false), [0, 2])
    }

    // MARK: - Cursor ownership (milestone 3)

    /// Feed a move to the view's centre, which the aspect-correct helper
    /// geometry maps inside the display, so the pointer is over the display.
    private func moveOverDisplay(_ host: FakeHostPointer) {
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.5, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
    }

    /// The pure decision across the three "Host Pointer" states. "Shown When
    /// Apart" hides only over the display with an observer, converged, not
    /// constrained; "Shown" never hides; "Hidden" always hides over the
    /// display. Off the display is always shown, whatever the state or status.
    func testShouldHideHostCursorByCombination() {
        for observer in [PointerObserverKind.none, .memory, .sprite] {
            for converged in [false, true] {
                for constrained in [false, true] {
                    let guestOwns = observer != .none && converged && !constrained

                    // Shown When Apart (the default): the ownership rule.
                    XCTAssertEqual(
                        PointerController.shouldHideHostCursor(
                            overDisplay: true, observer: observer, converged: converged,
                            constrained: constrained, visibility: .shownWhenApart),
                        guestOwns,
                        "shownWhenApart observer=\(observer) converged=\(converged) constrained=\(constrained)")

                    // Shown: never hides over the display.
                    XCTAssertFalse(PointerController.shouldHideHostCursor(
                        overDisplay: true, observer: observer, converged: converged,
                        constrained: constrained, visibility: .shown),
                        "shown never hides")

                    // Hidden: always hides over the display, apart or not.
                    XCTAssertTrue(PointerController.shouldHideHostCursor(
                        overDisplay: true, observer: observer, converged: converged,
                        constrained: constrained, visibility: .hidden),
                        "hidden always hides over the display")

                    // Off the display is always shown, in every state.
                    for visibility in HostPointerVisibility.allCases {
                        XCTAssertFalse(PointerController.shouldHideHostCursor(
                            overDisplay: false, observer: observer, converged: converged,
                            constrained: constrained, visibility: visibility),
                            "\(visibility) off the display is shown")
                    }
                }
            }
        }
    }

    func testGuestOwnershipHidesTheCursorOnlyOnceOverTheDisplay() {
        let (controller, host, _, _) = makeController(device: amx)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [], "nothing until the pointer is over the display")
        moveOverDisplay(host)
        XCTAssertEqual(host.cursorHiddenCalls, [true], "hidden once the guest owns the pointer over it")
    }

    func testConstrainedShowsTheCursorAgain() {
        let (controller, host, _, _) = makeController(device: amx)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true])
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: true)
        XCTAssertEqual(host.cursorHiddenCalls, [true, false], "the machine holding the pointer shows it")
    }

    func testLeavingTheViewShowsTheCursor() {
        let (controller, host, _, _) = makeController(device: amx)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true])
        host.viewPointerLeft()
        XCTAssertEqual(host.cursorHiddenCalls, [true, false])
    }

    func testLetterboxShowsTheCursor() {
        let (controller, host, _, geo) = makeController(device: amx)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true])
        // A drawable far wider than the content pillarboxes it: a point near the
        // left edge now lands in the background, off the display.
        let wide = CGSize(width: 2560, height: 256)
        geo.geometry = geometry(drawable: wide)
        controller.viewSize = wide
        host.viewPointer(movedToNormalizedPoint: CGPoint(x: 0.02, y: 0.5),
                         buttons: [], optionHeld: false, commandHeld: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true, false], "the letterbox is off the display")
    }

    func testShownStateShowsRegardlessAndRestores() {
        let (controller, host, _, _) = makeController(device: amx)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true])
        controller.setHostPointerVisibility(.shown)
        XCTAssertEqual(host.cursorHiddenCalls, [true, false], "Shown shows the host cursor")
        // A status that would otherwise hide must not while Shown is chosen.
        controller.updateGuestStatus(observer: .sprite, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true, false], "Shown wins over the status")
        controller.setHostPointerVisibility(.shownWhenApart)
        XCTAssertEqual(host.cursorHiddenCalls, [true, false, true], "Shown When Apart restores the rule")
    }

    func testHiddenStateHidesRegardlessAndRestores() {
        let (controller, host, _, _) = makeController(device: amx)
        // No observer, so Shown When Apart would show; Hidden hides anyway.
        moveOverDisplay(host)
        XCTAssertEqual(host.cursorHiddenCalls, [], "no observer: Shown When Apart shows")
        controller.setHostPointerVisibility(.hidden)
        XCTAssertEqual(host.cursorHiddenCalls, [true], "Hidden hides over the display, apart or not")
        // Constrained would otherwise show; Hidden still hides.
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: true)
        XCTAssertEqual(host.cursorHiddenCalls, [true], "Hidden wins over the status")
        // Leaving the view still restores the real cursor.
        host.viewPointerLeft()
        XCTAssertEqual(host.cursorHiddenCalls, [true, false], "leaving the view shows it even when Hidden")
    }

    func testNoHideOrShowWhenNothingChanged() {
        let (controller, host, _, _) = makeController(device: amx)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true])
        // Another move at the same place with the same status: a position is
        // still sent, but the cursor state did not change, so nothing is asked.
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        controller.setHostPointerVisibility(.shownWhenApart)
        XCTAssertEqual(host.cursorHiddenCalls, [true], "an unchanged decision asks for nothing")
    }

    func testShowHostCursorOnTeardown() {
        let (controller, host, _, _) = makeController(device: amx)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [true])
        controller.showHostCursor()
        XCTAssertEqual(host.cursorHiddenCalls, [true, false], "teardown never leaves the cursor hidden")
    }

    func testNoDeviceNeverHidesTheCursor() {
        let (controller, host, _, _) = makeController(device: nil)
        moveOverDisplay(host)
        controller.updateGuestStatus(observer: .memory, converged: true, constrained: false)
        XCTAssertEqual(host.cursorHiddenCalls, [], "with no device listed the cursor is never touched")
    }

    // MARK: - Peripherals-sidebar button legend

    func testButtonLegendComposesNamesWithMacGestures() {
        XCTAssertEqual(
            PointerButtonLegend.line(forButtonNames: ["Execute", "Move", "Cancel"]),
            "Execute: click. Move: middle button or Option-click. Cancel: right-click or Control-click",
            "the AMX legend pairs each button name with its macOS gesture, left to right")
    }

    func testButtonLegendUsesTheServersOwnNames() {
        // The RB2 has its own names; the gestures are the platform's.
        XCTAssertEqual(
            PointerButtonLegend.line(forButtonNames: ["Left", "Middle", "Right"]),
            "Left: click. Middle: middle button or Option-click. Right: right-click or Control-click")
    }

    func testButtonLegendIsAbsentWithNoButtons() {
        XCTAssertNil(PointerButtonLegend.line(forButtonNames: []),
                     "no names, no legend")
    }

    func testPointerDeviceExposesItsLegend() {
        let withNames = PointerDevice(id: "amx-mouse", displayName: "AMX Mouse",
                                      buttonIDs: ["execute", "move", "cancel"],
                                      buttonNames: ["Execute", "Move", "Cancel"])
        XCTAssertEqual(withNames.buttonLegend,
                       "Execute: click. Move: middle button or Option-click. Cancel: right-click or Control-click")
        // A device the server listed without button names has no legend.
        XCTAssertNil(amx.buttonLegend, "no names on the device, no legend")
    }

    // MARK: - The persisted state

    private func isolatedDefaults() -> (UserDefaults, () -> Void) {
        let suiteName = "beebium.pointer.tests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suiteName)!
        return (defaults, { defaults.removePersistentDomain(forName: suiteName) })
    }

    func testHostPointerVisibilityDefaultsToShownWhenApartAndPersists() {
        let (defaults, cleanup) = isolatedDefaults()
        defer { cleanup() }
        let prefs = PointerPreferences(defaults: defaults)
        XCTAssertEqual(prefs.hostPointerVisibility, .shownWhenApart, "the default is Shown When Apart")
        prefs.hostPointerVisibility = .hidden
        XCTAssertEqual(PointerPreferences(defaults: defaults).hostPointerVisibility, .hidden,
                       "and persists under the shared key")
    }

    func testMigratesLegacyTrueToShown() {
        let (defaults, cleanup) = isolatedDefaults()
        defer { cleanup() }
        defaults.set(true, forKey: PointerPreferences.legacyShowHostPointerKey)
        PointerPreferences.migrateLegacy(defaults: defaults)
        XCTAssertEqual(PointerPreferences(defaults: defaults).hostPointerVisibility, .shown,
                       "the old 'always show' becomes Shown")
        XCTAssertNil(defaults.object(forKey: PointerPreferences.legacyShowHostPointerKey),
                     "the old key is cleared")
    }

    func testMigratesLegacyAbsentOrFalseToShownWhenApart() {
        for legacy in [nil, false] as [Bool?] {
            let (defaults, cleanup) = isolatedDefaults()
            defer { cleanup() }
            if let legacy { defaults.set(legacy, forKey: PointerPreferences.legacyShowHostPointerKey) }
            PointerPreferences.migrateLegacy(defaults: defaults)
            XCTAssertEqual(PointerPreferences(defaults: defaults).hostPointerVisibility, .shownWhenApart,
                           "legacy \(String(describing: legacy)) becomes Shown When Apart")
        }
    }

    func testMigrationIsIdempotentAndDoesNotOverrideAChosenState() {
        let (defaults, cleanup) = isolatedDefaults()
        defer { cleanup() }
        // The user has already chosen Hidden under the new key; a stray old key
        // must not override it.
        PointerPreferences(defaults: defaults).hostPointerVisibility = .hidden
        defaults.set(true, forKey: PointerPreferences.legacyShowHostPointerKey)
        PointerPreferences.migrateLegacy(defaults: defaults)
        XCTAssertEqual(PointerPreferences(defaults: defaults).hostPointerVisibility, .hidden,
                       "a chosen state wins; migration runs only while the new key is unset")
    }
}
