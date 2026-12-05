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

// MARK: - Wire-free value types
//
// The controller and its tests speak in these plain types wherever they can,
// so the pointer logic -- mapping a view point to a frame pixel, the button
// mapping, the sequence numbers -- can be exercised without a server or a
// window. The gRPC boundary (PointerClient) translates to and from the
// generated protobuf structs; the one place the controller does touch a
// generated type is the PointerEvent it builds for the sink, since that is the
// value under test.

/// The host mouse buttons that can be down at once, as the view reports them.
/// Named for the host's three physical positions, not the guest's device
/// buttons: the mapping between the two is the controller's job (see
/// `PointerController.pressedDeviceButtonIndices`).
struct HostButtons: OptionSet, Equatable {
    let rawValue: Int
    init(rawValue: Int) { self.rawValue = rawValue }

    static let left = HostButtons(rawValue: 1 << 0)
    static let right = HostButtons(rawValue: 1 << 1)
    static let middle = HostButtons(rawValue: 1 << 2)
}

/// One host pointer event, as the `HostPointer` seam hands it to the controller.
/// Free of AppKit and of the real cursor, so a test builds these directly.
struct HostPointerSample: Equatable {
    enum Kind: Equatable {
        /// The host pointer is over the view at this normalised point (top-left
        /// origin, 0,0 at the view's top-left and 1,1 at its bottom-right).
        case moved(CGPoint)
        /// The host pointer left the view.
        case left
    }

    var kind: Kind
    /// The host buttons physically down at this moment.
    var buttons: HostButtons
    /// The host Option key, which remaps a left press to the middle button for
    /// the one- and two-button mice and trackpads most people have.
    var optionHeld: Bool
    /// The host Command key, which stays the host's qualifier: a press made
    /// under Command never reaches the guest (the view routes a Command drag to
    /// text selection, and this is the controller's matching guard).
    var commandHeld: Bool

    init(kind: Kind, buttons: HostButtons = [], optionHeld: Bool = false,
         commandHeld: Bool = false) {
        self.kind = kind
        self.buttons = buttons
        self.optionHeld = optionHeld
        self.commandHeld = commandHeld
    }
}

/// A pointing device the server listed, named the way `ListPointers` gives it:
/// the instance id, a display name, and the buttons in the device's own
/// left-to-right order (AMX: execute, move, cancel). The controller maps the
/// host's buttons onto these by position.
struct PointerDevice: Equatable {
    var id: String
    var displayName: String
    /// Button ids, left to right. Index 0 is the device's first (left) button,
    /// index 1 its second (middle), index 2 its third (right).
    var buttonIDs: [String]
    /// Button display names (`PointerButton.display_name`), in the same
    /// left-to-right order as `buttonIDs`. Used for the Peripherals-sidebar
    /// legend; empty when the server listed no names.
    var buttonNames: [String] = []

    /// The one-line button legend for the Peripherals sidebar, or nil when the
    /// device names no buttons. See `PointerButtonLegend`.
    var buttonLegend: String? {
        PointerButtonLegend.line(forButtonNames: buttonNames)
    }
}

/// Composes the one-line button legend shown in a fitted pointing device's
/// Peripherals-sidebar entry (spec 15): the device's own button names, left to
/// right, each paired with the macOS host gesture that reaches it, so a user
/// without a middle button (a trackpad or Magic Mouse) discovers the second
/// button where they look. The names are the server's; the gestures are the
/// platform's and state exactly what `KeyboardMTKView` / `PointerController`
/// implement -- left is the first button, Option-click or the middle button the
/// second, right-click or Control-click the third (macOS delivers a
/// Control-click as a right-button event).
enum PointerButtonLegend {
    /// The macOS gesture for the device's first, second and third buttons.
    static let gestures = [
        "click",
        "middle button or Option-click",
        "right-click or Control-click",
    ]

    /// "Execute: click. Move: middle button or Option-click. Cancel:
    /// right-click or Control-click" for the AMX's three names. One clause per
    /// button that has both a name and a known host gesture, joined with ". ";
    /// nil when there are no names.
    static func line(forButtonNames names: [String]) -> String? {
        guard !names.isEmpty else { return nil }
        let clauses = zip(names, gestures).map { "\($0): \($1)" }
        return clauses.isEmpty ? nil : clauses.joined(separator: ". ")
    }
}

/// How the server knows where the guest's pointer is. Mirrors the proto's
/// `PointerObserver`; the client keeps its own so no view imports the generated
/// enum.
enum PointerObserverKind: Equatable {
    case none
    case memory
    case sprite
}

// MARK: - Seams

/// Everything that touches the real host cursor and the real host events, behind
/// one protocol so no test reaches the real thing. The production conformance
/// (`SystemHostPointer`) is file-private to its own file and uses `NSEvent` and
/// `NSCursor`; a test conformance records the cursor calls and feeds samples.
///
/// The cursor controls are declared now though milestone 2 never hides the
/// cursor (the host cursor is always visible), so milestone 3's ownership rule
/// adds no new seam and no new wiring.
@MainActor
protocol HostPointer: AnyObject {
    /// Installed by the controller; the source calls it for every host pointer
    /// sample it produces.
    var onSample: ((HostPointerSample) -> Void)? { get set }

    /// Hide or show the real host cursor over the view. Balanced across calls.
    /// Unused in milestone 2.
    func setCursorHidden(_ hidden: Bool)

    /// The view feeds a host mouse event here: the normalised point over the
    /// view (top-left origin) and the host buttons and qualifiers now in force.
    /// The default turns it into a `.moved` sample; the production source reads
    /// the values off an `NSEvent`, a test passes them directly.
    func viewPointer(movedToNormalizedPoint point: CGPoint,
                     buttons: HostButtons, optionHeld: Bool, commandHeld: Bool)

    /// The view feeds the host pointer leaving the view here. The default turns
    /// it into a `.left` sample.
    func viewPointerLeft()
}

extension HostPointer {
    func viewPointer(movedToNormalizedPoint point: CGPoint,
                     buttons: HostButtons, optionHeld: Bool, commandHeld: Bool) {
        onSample?(HostPointerSample(kind: .moved(point), buttons: buttons,
                                    optionHeld: optionHeld, commandHeld: commandHeld))
    }

    func viewPointerLeft() {
        onSample?(HostPointerSample(kind: .left))
    }
}

/// Where the controller sends the events it builds. The live sink is
/// `PointerClient`, driving a `StreamPointer` client-streaming RPC; a test sink
/// records the events so the translation can be asserted without a channel.
@MainActor
protocol PointerStreamSink: AnyObject {
    func send(_ event: Beebium_PointerEvent)
}

// The view-to-frame mapping uses the same `RenderGeometrySource` the text
// selection does (`MetalRenderer` is the live source, a crafted geometry the
// test source), so the two never drift and there is one geometry seam.

// MARK: - Preferences

/// The View menu's "Host Pointer" states, exclusive. `shownWhenApart` is the
/// default and the ownership rule (the host cursor hidden over the display
/// while the guest owns the pointer, shown otherwise); `shown` keeps the host
/// cursor over the display always; `hidden` hides it over the display always,
/// apart or not. Stored as its raw string so `@AppStorage` and the client read
/// the same key. The follower and what the client sends are the same in every
/// state.
enum HostPointerVisibility: String, CaseIterable {
    case hidden
    case shownWhenApart
    case shown
}

/// The persisted "Host Pointer" View-menu setting, behind one key so the menu
/// (`@AppStorage`) and the client read the same place. Default `shownWhenApart`.
/// Takes an injectable `UserDefaults` so a test uses an isolated suite and never
/// touches the host's real settings.
struct PointerPreferences {
    static let visibilityKey = "HostPointerVisibility"

    /// The pre-2026-12-05 boolean toggle, read once by `migrateLegacy` and then
    /// unused. `true` meant "always show", which is now `shown`.
    static let legacyShowHostPointerKey = "ShowHostPointer"

    var defaults: UserDefaults

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
    }

    /// The host-pointer visibility state. `shownWhenApart` when unset, which is
    /// the default.
    var hostPointerVisibility: HostPointerVisibility {
        get {
            guard let raw = defaults.string(forKey: Self.visibilityKey),
                  let state = HostPointerVisibility(rawValue: raw) else {
                return .shownWhenApart
            }
            return state
        }
        nonmutating set { defaults.set(newValue.rawValue, forKey: Self.visibilityKey) }
    }

    /// Migrate the old boolean to the enum once, at startup: `true` -> `shown`,
    /// absent or `false` -> `shownWhenApart`. Runs only while the new key is
    /// unset, so it is idempotent; it then clears the old key, which is unused
    /// thereafter. No backward-compat shim beyond this one read.
    static func migrateLegacy(defaults: UserDefaults = .standard) {
        guard defaults.string(forKey: visibilityKey) == nil else { return }
        let wasAlwaysShown = defaults.bool(forKey: legacyShowHostPointerKey)
        defaults.set((wasAlwaysShown ? HostPointerVisibility.shown : .shownWhenApart).rawValue,
                     forKey: visibilityKey)
        defaults.removeObject(forKey: legacyShowHostPointerKey)
    }
}

// MARK: - View routing (pure, testable)

/// Whether a plain mouse interaction over the machine view is the guest
/// pointer's, decided without any AppKit types so it can be unit-tested and so
/// the view and the controller agree.
enum PointerInputRouting {
    /// A press or drag reaches the guest pointer only when neither Command is
    /// held (Command is the host's qualifier -- a Command drag is text
    /// selection, a Command click is the host's) nor a text selection is live.
    /// Hover with no button follows the same rule.
    static func reachesGuest(commandHeld: Bool, selectionActive: Bool) -> Bool {
        !commandHeld && !selectionActive
    }
}
