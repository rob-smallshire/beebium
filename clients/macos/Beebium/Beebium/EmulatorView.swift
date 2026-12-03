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

import SwiftUI
import MetalKit

/// SwiftUI wrapper for KeyboardMTKView that displays emulator video frames
/// and handles keyboard input
struct EmulatorView: NSViewRepresentable {
    /// Video client to wire up for direct frame updates
    @ObservedObject var videoClient: VideoClient

    /// Keyboard client for sending key events to server
    @ObservedObject var keyboardClient: KeyboardClient

    /// Indicator client for LED states (used by Touch Bar)
    @ObservedObject var indicatorClient: IndicatorClient

    /// Per-window video settings (active display style, etc.).
    /// Changes are propagated to the renderer via updateNSView.
    @ObservedObject var videoSettings: VideoSettings

    /// BBC key cache for Touch Bar key lookups
    var bbcKeyCache: BBCKeyCache?

    /// Types pasted text on the emulated keyboard.
    var pasteCoordinator: PasteCoordinator?

    /// Owns text selection and copy over the frozen display.
    var selectionCoordinator: SelectionCoordinator?

    /// Drives the pointing device in hover mode (the AMX mouse and its kin).
    @ObservedObject var pointerClient: PointerClient

    func makeNSView(context: Context) -> KeyboardMTKView {
        let mtkView = KeyboardMTKView()

        // Get the default Metal device
        guard let device = MTLCreateSystemDefaultDevice() else {
            fatalError("Metal is not supported on this device")
        }

        mtkView.device = device
        mtkView.colorPixelFormat = .bgra8Unorm
        mtkView.clearColor = videoSettings.windowBackground.mtlClearColor

        // Create renderer with the currently selected display style as the
        // initial pipeline. setActiveStyle handles subsequent style changes.
        if let renderer = MetalRenderer(device: device,
                                         initialStyle: videoSettings.activeStyle) {
            renderer.parScale = videoSettings.parScale
            context.coordinator.renderer = renderer
            mtkView.delegate = renderer
            // The renderer marks this view for display when a frame arrives.
            renderer.mtkView = mtkView

            // Wire up renderer to video client for direct frame updates
            videoClient.renderer = renderer

            // The selection maps view points to frame pixels through the
            // renderer's geometry, so it needs the renderer as its source.
            selectionCoordinator?.geometrySource = renderer

            // The pointing device maps the same way, so it takes the renderer's
            // geometry too. The controller does not exist until ListPointers
            // returns a device, so the client holds the geometry and wires it in
            // then.
            pointerClient.setGeometrySource(renderer)
        }

        // Wire up keyboard client for key events
        mtkView.keyboardClient = keyboardClient
        mtkView.pasteCoordinator = pasteCoordinator
        mtkView.selectionCoordinator = selectionCoordinator
        mtkView.videoClient = videoClient

        // Pointing device (hover mode): install the production host-pointer seam
        // -- the one place the client touches the real cursor and real events --
        // and let the view feed it and the client drive it. The seam is kept
        // even when no device is attached; the view forwards nothing until a
        // device's stream is active, so it behaves as before meanwhile.
        let hostPointer = makeSystemHostPointer(for: mtkView)
        mtkView.hostPointer = hostPointer
        mtkView.pointerClient = pointerClient
        pointerClient.setHostPointer(hostPointer)

        // Wire up indicator client and Touch Bar manager
        mtkView.indicatorClient = indicatorClient
        if #available(macOS 10.12.2, *) {
            let touchBarManager = BeebiumTouchBarManager(
                keyboardClient: keyboardClient,
                indicatorClient: indicatorClient,
                bbcKeyCache: bbcKeyCache
            )
            mtkView.touchBarManager = touchBarManager
            context.coordinator.touchBarManager = touchBarManager
        }

        // Present on frame arrival, not from a free-running display link: the
        // link stalls when the display sleeps and does not restart, freezing the
        // window while frames keep arriving and the texture keeps updating. A
        // paused, redraw-on-demand view presents whenever a new frame (via
        // MetalRenderer.updateFrame) or a resize marks it for display.
        mtkView.isPaused = true
        mtkView.enableSetNeedsDisplay = true

        return mtkView
    }

    func updateNSView(_ nsView: KeyboardMTKView, context: Context) {
        // Frame updates happen directly via VideoClient -> MetalRenderer.
        // The keyboard client reference is stable. We do need to react to
        // display-style, pixel-shape, and window-background changes from the
        // sidebar.
        nsView.clearColor = videoSettings.windowBackground.mtlClearColor
        guard let renderer = context.coordinator.renderer else { return }
        renderer.setActiveStyle(videoSettings.activeStyle)
        renderer.parScale = videoSettings.parScale
        // The view is paused: a settings change (style, pixel shape, background)
        // must mark it for display, or it would not repaint until the next frame
        // -- and never, if the emulator is paused.
        nsView.needsDisplay = true
    }

    func makeCoordinator() -> Coordinator {
        Coordinator()
    }

    class Coordinator {
        var renderer: MetalRenderer?
        @available(macOS 10.12.2, *)
        var touchBarManager: BeebiumTouchBarManager?
    }
}

#if DEBUG
struct EmulatorView_Previews: PreviewProvider {
    static var previews: some View {
        EmulatorView(
            videoClient: VideoClient(),
            keyboardClient: KeyboardClient(),
            indicatorClient: IndicatorClient(),
            videoSettings: VideoSettings(),
            bbcKeyCache: nil,
            pointerClient: PointerClient()
        )
            .frame(width: 736, height: 576)
    }
}
#endif
