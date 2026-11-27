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

/// One item in the server's library listing, as a Library submenu needs it --
/// a disc on the floppy drive, a tape on the cassette deck; the rules are the
/// same for both.
///
/// The server's LibraryService decides what is in the library and whether each
/// item is usable on the running machine; this is the little a menu needs from
/// each item. The disc and cassette clients map the listing (the generated
/// `Beebium_LibraryItem`) onto this type, so the menu's filtering and ordering
/// stay transport-independent and can be built and tested without the stubs.
struct LibraryEntry: Equatable {
    /// The item's stem -- the bare name InsertDisc or InsertTape takes where it
    /// would otherwise take a path. A library reference, never a file path.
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

    /// Whether inserting the item gives this user a working copy the guest may
    /// write. Only a borrowed writable item offers Save a Copy... and Restore
    /// Original; a read-only borrowed item shows the badge and no actions.
    let writable: Bool

    init(id: String, title: String, usable: Bool, description: String = "",
         writable: Bool = true) {
        self.id = id
        self.title = title
        self.usable = usable
        self.description = description
        self.writable = writable
    }
}

/// Which actions a borrowed item's occupied row offers (a disc drive, a cassette
/// deck), derived from the drive or deck's library id and the server's listing.
/// Kept pure so the visibility rule is testable without the view: Save a Copy...
/// and Restore Original appear only for an item borrowed from the library that
/// is writable; a file-backed item and a read-only borrowed item offer neither.
enum BorrowedItemActions {
    /// True when the drive or deck holds a writable borrowed item. `libraryID`
    /// is its library id (empty for a file-backed item); `items` is the server's
    /// current listing, in which the borrowed item's writable flag is found by
    /// id.
    static func showsSaveAndRestore(libraryID: String,
                                    in items: [LibraryEntry]) -> Bool {
        guard !libraryID.isEmpty else { return false }
        guard let item = items.first(where: { $0.id == libraryID }) else {
            // The listing should hold every borrowed item; if it somehow does
            // not, offer nothing rather than a writable action on an unknown
            // item. The server refuses a read-only item regardless.
            return false
        }
        return item.writable
    }
}

/// The pure rules behind the Library submenu, kept out of the view so the
/// filtering and ordering are testable on their own.
enum LibraryItemMenu {
    /// The items to show in a Library submenu, in menu order: the usable ones
    /// only, sorted by title the way a user reads them (case- and
    /// diacritic-insensitive), with the id as a stable tie-break so equal
    /// titles do not reorder between listings.
    ///
    /// Unusable items are dropped entirely -- the server has already decided,
    /// and a disabled row only invites "how do I enable it?". When the result
    /// is empty the caller shows the single greyed "No library discs/tapes for
    /// this machine" line, as Recent shows its own empty line.
    static func visibleItems(from items: [LibraryEntry]) -> [LibraryEntry] {
        items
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
