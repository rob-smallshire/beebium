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

/// Tracks the guest's input readiness across resets, from the `guest_ready`
/// field of `KeyboardService.WatchTypingStatus` (#232/#338).
///
/// Caps Lock is driven host -> guest only at the rising edge of readiness, and
/// never between a reset and it: the MOS takes a key held during its reset (and
/// the reset service calls of its ROMs) for the filing-system selection, and
/// with a Tube coprocessor that selection comes a second or more into the boot
/// -- right where a wall-clock-timed caps tap, or the taps a duty-cycled lock
/// LED set off, used to land. So the machine booted with no filing system (a
/// Master with the ARM Evaluation System booted without "Acorn ADFS").
///
/// A reset lowers readiness, so the next rise is a fresh edge: two boots (or a
/// boot and a Ctrl-Break) mean two syncs. The guest's own later change of its
/// caps latch is followed by the display reflection (issue #73), not fought.
struct GuestReadinessTracker {
    /// Whether the guest has asked the MOS for input since its last reset.
    /// False before the first status and after every reset.
    private(set) var ready: Bool = false

    /// Fold in a `guest_ready` value from the typing stream. Returns true when
    /// this is a rising edge (not-ready -> ready) -- the one moment Caps Lock
    /// is synced host -> guest. Records the new readiness before returning, so a
    /// sync fired on the edge sees the guest ready and is not deferred by its
    /// own readiness gate.
    mutating func update(guestReady: Bool) -> Bool {
        let rose = guestReady && !ready
        ready = guestReady
        return rose
    }

    /// Lower readiness without observing a status -- used when the stream drops
    /// (disconnect), so a reconnect re-arms the edge and syncs afresh.
    mutating func reset() {
        ready = false
    }
}
