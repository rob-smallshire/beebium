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

/// One disc in the server's library listing, as the Library submenu needs it.
///
/// The server's LibraryService decides what is in the library and whether each
/// item is usable on the running machine; this is the little the menu needs
/// from each item. LibraryClient maps the listing (the generated
/// `Beebium_LibraryItem`) onto this type, so the menu's filtering and ordering
/// stay transport-independent and can be built and tested without the stubs.
struct LibraryDisc: Equatable {
    /// The item's stem -- the bare name InsertDisc takes where it would
    /// otherwise take a path. A library reference, never a file path.
    let id: String

    /// What the user sees, from the manifest: "Acorn Welcome Disc 1.22".
    /// Carries the version, because two versions can sit side by side.
    let title: String

    /// Whether the server judged the item usable on the running machine.
    /// Unusable items are dropped from the menu, not shown disabled.
    let usable: Bool

    /// One or two sentences from the manifest, for the item's tooltip. Empty
    /// when the listing carried none.
    let description: String

    init(id: String, title: String, usable: Bool, description: String = "") {
        self.id = id
        self.title = title
        self.usable = usable
        self.description = description
    }
}

/// The pure rules behind the Library submenu, kept out of the view so the
/// filtering and ordering are testable on their own.
enum LibraryDiscMenu {
    /// The discs to show in the Library submenu, in menu order: the usable ones
    /// only, sorted by title the way a user reads them (case- and
    /// diacritic-insensitive), with the id as a stable tie-break so equal
    /// titles do not reorder between listings.
    ///
    /// Unusable discs are dropped entirely -- the server has already decided,
    /// and a disabled row only invites "how do I enable it?". When the result
    /// is empty the caller shows the single greyed "No library discs for this
    /// machine" line, as Recent shows "No Recent Discs".
    static func visibleDiscs(from discs: [LibraryDisc]) -> [LibraryDisc] {
        discs
            .filter { $0.usable }
            .sorted { lhs, rhs in
                switch lhs.title.localizedCaseInsensitiveCompare(rhs.title) {
                case .orderedAscending: return true
                case .orderedDescending: return false
                case .orderedSame: return lhs.id < rhs.id
                }
            }
    }
}
