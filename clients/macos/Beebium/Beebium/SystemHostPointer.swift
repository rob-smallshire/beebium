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

/// The production `HostPointer`: the one place the client touches the real host
/// cursor. Events arrive from the machine view, which reads them off `NSEvent`
/// and calls `viewPointer(...)` (the protocol's default turns them into
/// samples); the cursor is hidden and shown through `NSCursor`.
///
/// Hiding is a per-view invisible cursor, not `NSCursor.hide()`: a transparent
/// `NSCursor` installed as the machine view's cursor rect (see the view's
/// `resetCursorRects`). AppKit confines it to the view and restores the real
/// cursor the instant the pointer leaves, when the window deactivates, or when
/// this seam goes away, so nothing can be left hidden. The transparent
/// `NSCursor` lives here and nowhere else.
///
/// The concrete type is file-private on purpose. The test target links the app
/// and sees its `internal` symbols, so making this `private` is what keeps a
/// test from naming or constructing it -- the test drives the controller
/// through the `HostPointer` protocol with a fake that records the hide/show
/// calls and never touches a real cursor.
private final class SystemHostPointer: HostPointer {
    var onSample: ((HostPointerSample) -> Void)?

    /// The machine view whose cursor rect carries the invisible cursor. Weak:
    /// the view owns this seam.
    private weak var view: KeyboardMTKView?

    /// Whether the invisible cursor rect should be installed. The view's
    /// `resetCursorRects` reads it through the provider below.
    private var cursorHidden = false

    /// A fully transparent 1x1 cursor: the host cursor made invisible over the
    /// view without hiding the application-wide cursor.
    private let invisibleCursor: NSCursor = {
        let image = NSImage(size: NSSize(width: 1, height: 1))
        image.lockFocus()
        NSColor.clear.set()
        NSBezierPath.fill(NSRect(x: 0, y: 0, width: 1, height: 1))
        image.unlockFocus()
        return NSCursor(image: image, hotSpot: .zero)
    }()

    /// Wire the seam to the view: the view asks the provider, from its
    /// `resetCursorRects`, for the cursor to install (the invisible one while
    /// hidden, nil otherwise, which leaves the real cursor).
    func attach(to view: KeyboardMTKView) {
        self.view = view
        view.hostCursorRectProvider = { [weak self] in
            (self?.cursorHidden ?? false) ? self?.invisibleCursor : nil
        }
    }

    func setCursorHidden(_ hidden: Bool) {
        guard hidden != cursorHidden else { return }
        cursorHidden = hidden
        // Re-evaluate the cursor rect now, so a change with no mouse movement
        // (a status, Command, or toggle change) takes effect at once.
        view?.refreshHostCursorRects()
    }

    deinit {
        // The provider is weak on self, so once this seam is gone it returns
        // nil and the real cursor shows; make that take effect immediately.
        cursorHidden = false
        view?.refreshHostCursorRects()
    }
}

/// Build the production host-pointer seam and wire it to the view for cursor
/// control. Internal so the view wiring can install it; the concrete type stays
/// file-private, so a test that reaches for the production implementation
/// cannot name it.
@MainActor
func makeSystemHostPointer(for view: KeyboardMTKView) -> HostPointer {
    let seam = SystemHostPointer()
    seam.attach(to: view)
    return seam
}
