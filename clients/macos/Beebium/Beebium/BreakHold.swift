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

/// A deliberate-press hold on the host Break key, modelled the way macOS guards
/// its own Caps Lock: a firm, held press, not a fumbled tap. Break on a real
/// machine halts the CPU and resets it on release, so an accidental brush of the
/// host Break key (Option+F12) is costly. The client waits a hold time with the
/// key down before asserting the machine's Break line; a tap shorter than the
/// hold sends nothing; a key held past it asserts Break once and releases it
/// when the host key comes up.
///
/// This is the pure timing decision, driven by explicit inputs (the host key
/// down and up, and the hold elapsing) so it is unit-testable without a real
/// timer or a server. `KeyboardClient` owns the timer that turns a `.armHold`
/// into a later `.holdElapsed`, and turns the outputs into the usual Break-down
/// / Break-up on the wire -- so Ctrl and Shift are whatever matrix keys are held
/// at the moment Break fires, exactly as for an immediate Break.
///
/// Auto-repeat is ignored: the view drops `isARepeat` key-downs before they
/// reach the client, and a second `.down` while armed or asserted is a no-op
/// here too.
struct BreakHold {
    /// What happened to the host Break key, or to the hold timer.
    enum Input {
        /// The host Break key went down (not an auto-repeat).
        case down
        /// The host Break key came up.
        case up
        /// The hold time elapsed with the key still down.
        case holdElapsed
    }

    /// What the client should do on the wire in response.
    enum Output: Equatable {
        /// Start (or, with a zero hold, skip) the hold timer.
        case armHold
        /// Assert the Break line now (the usual Break-down).
        case assert
        /// Release the Break line now (the usual Break-up).
        case release
        /// Do nothing: a tap too short to fire, a repeat, or a stale timer.
        case nothing
    }

    private enum Phase {
        case idle       // the host key is up and nothing is pending
        case armed      // the key is down, the hold not yet elapsed
        case asserted   // Break is asserted on the machine
    }

    /// When true the hold is zero: Break fires the instant the key goes down,
    /// the behaviour before the hold existed (BEEBIUM_BREAK_HOLD_MS=0).
    let fireImmediately: Bool

    private var phase: Phase = .idle

    /// Whether Break is currently asserted on the machine (for the caller's
    /// focus-loss and disconnect handling).
    var isAsserted: Bool { phase == .asserted }

    /// Whether anything is pending or asserted -- the key is down in some phase.
    var isActive: Bool { phase != .idle }

    init(fireImmediately: Bool) {
        self.fireImmediately = fireImmediately
    }

    /// Fold one input into the hold and report what the client should do.
    mutating func receive(_ input: Input) -> Output {
        switch (phase, input) {
        case (.idle, .down):
            // A zero hold fires at once; otherwise arm the timer and wait.
            if fireImmediately {
                phase = .asserted
                return .assert
            }
            phase = .armed
            return .armHold

        case (.armed, .holdElapsed):
            // Held long enough: assert Break (with whatever Ctrl/Shift are held).
            phase = .asserted
            return .assert

        case (.armed, .up):
            // Released before the hold: a fumble, not a Break. Send nothing.
            phase = .idle
            return .nothing

        case (.asserted, .up):
            // The deliberate press ends: release the Break line.
            phase = .idle
            return .release

        case (.armed, .down), (.asserted, .down):
            // Auto-repeat or a redundant down while the key is already down.
            return .nothing

        case (.idle, .up), (.idle, .holdElapsed), (.asserted, .holdElapsed):
            // An up with nothing armed, or a timer that fired after the hold was
            // cancelled or already asserted: nothing to do.
            return .nothing
        }
    }
}
