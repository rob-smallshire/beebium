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
/// samples); the cursor is controlled through `NSCursor`.
///
/// The concrete type is file-private on purpose. The test target links the app
/// and sees its `internal` symbols, so making this `private` is what keeps a
/// test from naming or constructing it -- the test drives the controller
/// through the `HostPointer` protocol with a fake. No cursor is hidden this
/// milestone (`setCursorHidden` is milestone 3's), and nothing here moves,
/// warps or dissociates the cursor; that too is milestone 3, added behind this
/// same seam.
private final class SystemHostPointer: HostPointer {
    var onSample: ((HostPointerSample) -> Void)?

    /// How many unbalanced hide requests are outstanding. `NSCursor.hide()` and
    /// `.unhide()` are a counted pair application-wide, so the seam balances
    /// them and never leaves the cursor hidden.
    private var hiddenDepth = 0

    func setCursorHidden(_ hidden: Bool) {
        if hidden {
            hiddenDepth += 1
            NSCursor.hide()
        } else if hiddenDepth > 0 {
            hiddenDepth -= 1
            NSCursor.unhide()
        }
    }

    deinit {
        // Never leave the shared cursor hidden if we go away mid-hide.
        while hiddenDepth > 0 {
            hiddenDepth -= 1
            NSCursor.unhide()
        }
    }
}

/// Build the production host-pointer seam. Internal so the view wiring can
/// install it; the concrete type stays file-private, so a test that reaches for
/// the production implementation cannot name it.
@MainActor
func makeSystemHostPointer() -> HostPointer {
    SystemHostPointer()
}
