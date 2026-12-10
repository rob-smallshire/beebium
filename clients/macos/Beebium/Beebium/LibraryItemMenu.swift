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

    /// The server's one-sentence verdict on an unusable item, e.g. "Needs a 6502
    /// second processor fitted." Shown beneath the title in the configurator's
    /// "what was withheld" sheet (spec 5.10). Empty for a usable item and for a
    /// listing that carried none.
    let reason: String

    /// The configurator's verdict (spec 5.10, #330): this item is unusable only
    /// for want of hardware or configuration the machine being built could still
    /// gain (a coprocessor, an extension, a disc controller, a different MOS, a
    /// ROM it depends on). False when usable, and false when the model itself,
    /// what is already fitted, or a lack of free sockets rules it out -- those
    /// are neither counted nor shown. The server's verdict, never derived from
    /// the reason text; a running-machine disc or tape menu ignores it.
    let couldFit: Bool

    /// One or two sentences from the manifest, for the item's tooltip. Empty
    /// when the listing carried none.
    let description: String

    /// Whether inserting the item gives this user a working copy the guest may
    /// write. Only a borrowed writable item offers Save a Copy... and Restore
    /// Original; a read-only borrowed item shows the badge and no actions.
    let writable: Bool

    /// A ROM's socket -- "mos", "sideways", "phrom" or "cartridge" -- which the
    /// configurator's pickers split on (the MOS field takes "mos", a sideways
    /// slot's Library submenu takes "sideways"). Empty for a disc or tape, and
    /// for the running-machine disc and cassette menus, which never read it.
    let socket: String

    /// How many ROMs a set fits together into adjacent banks: 0 for an item that
    /// is not a set, 2 for a two-ROM set (Logo, ISO Pascal). A set is one row in
    /// a sideways slot's Library submenu; choosing it for bank N fills N and N-1.
    let parts: Int

    /// Which library the item comes from: the machine's own (copied from its
    /// preset) or the server's built-in one. A Library menu lists the preset
    /// items first, then a separator, then the built-in ones. Defaults to
    /// `.builtin`, which is the server's and an older listing's implicit origin.
    let origin: LibraryOrigin

    init(id: String, title: String, usable: Bool, reason: String = "",
         couldFit: Bool = false, description: String = "",
         writable: Bool = true, socket: String = "", parts: Int = 0,
         origin: LibraryOrigin = .builtin) {
        self.id = id
        self.title = title
        self.usable = usable
        self.reason = reason
        self.couldFit = couldFit
        self.description = description
        self.writable = writable
        self.socket = socket
        self.parts = parts
        self.origin = origin
    }
}

/// Which library a `LibraryEntry` comes from (the server's `LibraryItemOrigin`):
/// the built-in library the server ships, or the machine's own, copied from its
/// preset. A Library menu draws the preset items first, then the built-in ones.
enum LibraryOrigin: Equatable {
    case builtin
    case preset
}

/// A Library menu's visible items split into the two groups it draws in order:
/// the machine's own (origin `.preset`) items first, then the built-in ones,
/// each already sorted by title. The view draws a separator between the groups
/// only when both are non-empty (`hasSeparator`); an empty group contributes no
/// rows and no separator. When both are empty (`isEmpty`) the caller shows its
/// single greyed "No library ... " line.
struct LibraryMenuGroups: Equatable {
    let preset: [LibraryEntry]
    let builtin: [LibraryEntry]

    /// Every visible item, preset first then built-in, for callers that render
    /// one flat list without a separator (and for the ordering tests).
    var all: [LibraryEntry] { preset + builtin }

    /// True when both groups are empty, so the caller shows its greyed line.
    var isEmpty: Bool { preset.isEmpty && builtin.isEmpty }

    /// True when a separator sits between the groups: both groups are non-empty.
    var hasSeparator: Bool { !preset.isEmpty && !builtin.isEmpty }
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
    ///
    /// The order is the one a menu draws: the machine's own (preset) items
    /// first, then the built-in ones, so a flat consumer and the grouped one
    /// agree. `visibleGroups` returns the same items split at that boundary, for
    /// a menu that draws a separator between the groups.
    static func visibleItems(from items: [LibraryEntry]) -> [LibraryEntry] {
        visibleGroups(from: items).all
    }

    /// The usable items split into the preset group and the built-in group, each
    /// sorted by title the way a user reads it (case- and diacritic-insensitive,
    /// with the id as a stable tie-break). A Library menu draws the preset rows,
    /// a separator when both groups are non-empty, then the built-in rows.
    static func visibleGroups(from items: [LibraryEntry]) -> LibraryMenuGroups {
        let usable = items.filter { $0.usable }
        return LibraryMenuGroups(
            preset: sortedByTitle(usable.filter { $0.origin == .preset }),
            builtin: sortedByTitle(usable.filter { $0.origin == .builtin }))
    }

    /// The withheld "could fit" items (spec 5.10, #330), sorted by title the way
    /// a user reads it: the unusable items the server marks `could_fit`, i.e.
    /// ones the draft could still gain the hardware or configuration for. Feeds
    /// the "N more need hardware not yet fitted..." line and the reason sheet.
    /// Items the model can never take (not usable and not `could_fit`) are
    /// excluded, so they are neither counted nor shown.
    static func withheld(from items: [LibraryEntry]) -> [LibraryEntry] {
        sortedByTitle(items.filter { !$0.usable && $0.couldFit })
    }

    /// The configurator's "N more need hardware not yet fitted..." line (spec
    /// 5.10). Kept here so both ROM pickers, and the tests, share one wording,
    /// which matches the Linux client's: "1 more needs ..." for a single item,
    /// "N more need ..." otherwise.
    static func withheldLineLabel(count: Int) -> String {
        let verb = count == 1 ? "needs" : "need"
        return "\(count) more \(verb) hardware not yet fitted..."
    }

    /// Sort by title as a user reads it, with the id as a stable tie-break so
    /// equal titles do not reorder between listings.
    private static func sortedByTitle(_ items: [LibraryEntry]) -> [LibraryEntry] {
        items.sorted { lhs, rhs in
            switch lhs.title.localizedCaseInsensitiveCompare(rhs.title) {
            case .orderedAscending: return true
            case .orderedDescending: return false
            case .orderedSame: return lhs.id < rhs.id
            }
        }
    }
}

/// The pure rules behind the configurator's library ROM pickers (spec 5.10),
/// kept out of the views so the socket split, the set rule and the id lookups
/// are testable on their own. The listing is the server's `list-library rom`
/// for the draft being built, so `usable` already reflects the whole machine (a
/// DFS gone once one is fitted, a set gone when the machine has too few free
/// banks); these rules add only the picker-specific splits the server cannot
/// make, since it does not know which field or slot the user opened.
enum RomLibraryMenu {
    /// The items for the MOS field's picker, split into the preset and built-in
    /// groups a menu draws in order: the usable "mos"-socket ones, by title (MOS
    /// 1.20 and 2.00 on a Model B; 3.20 and 3.50 on a Master).
    static func mosGroups(from items: [LibraryEntry]) -> LibraryMenuGroups {
        LibraryItemMenu.visibleGroups(from: items.filter { $0.socket == "mos" })
    }

    /// The MOS picker's items as one flat list, preset first then built-in.
    static func mosItems(from items: [LibraryEntry]) -> [LibraryEntry] {
        mosGroups(from: items).all
    }

    /// The items for a sideways slot's Library submenu: the usable
    /// "sideways"-socket ones, by title. A set (parts >= 2) is offered on the
    /// same terms as a single ROM: usability is the server's own verdict, and it
    /// already counts the draft's free ROM-capable sockets, so an offered set has
    /// somewhere for its later parts without the client second-guessing where.
    /// An empty result means the caller shows the single greyed "No library ROMs
    /// for this slot" line, as the disc and tape menus show their own empty line.
    static func sidewaysGroups(from items: [LibraryEntry]) -> LibraryMenuGroups {
        LibraryItemMenu.visibleGroups(from: items.filter { $0.socket == "sideways" })
    }

    /// A sideways slot's offered items as one flat list, preset first then
    /// built-in.
    static func sidewaysItems(from items: [LibraryEntry]) -> [LibraryEntry] {
        sidewaysGroups(from: items).all
    }

    /// The withheld "could fit" MOS-socket items for the MOS picker's "N more
    /// need hardware not yet fitted..." line and sheet (spec 5.10), by title.
    static func mosWithheld(from items: [LibraryEntry]) -> [LibraryEntry] {
        LibraryItemMenu.withheld(from: items.filter { $0.socket == "mos" })
    }

    /// The withheld "could fit" sideways-socket items for a slot's Library
    /// submenu's "N more need hardware not yet fitted..." line and sheet (spec
    /// 5.10), by title.
    static func sidewaysWithheld(from items: [LibraryEntry]) -> [LibraryEntry] {
        LibraryItemMenu.withheld(from: items.filter { $0.socket == "sideways" })
    }

    /// The banks a `partCount`-part set occupies when fitted at `startBank`:
    /// part 1 at `startBank`, then each further part in the nearest free bank,
    /// below `startBank` for preference (startBank-1, startBank-2, ...) and above
    /// it otherwise (startBank+1, startBank+2, ...). `freeBanks` holds the banks
    /// that can take a later part (ROM-capable, not a cartridge bank, empty), not
    /// `startBank` itself. Returns one bank per part, in fit order (part 1 first),
    /// or nil when there are too few free banks for the later parts -- which the
    /// server's usability verdict should already have ruled out. The same
    /// preference the server resolves a bare set id by, so fitting the parts out
    /// as files lands them where the server would.
    static func banksForSet(partCount: Int, startBank: Int,
                            freeBanks: Set<Int>) -> [Int]? {
        let below = freeBanks.filter { $0 < startBank }.sorted(by: >)
        let above = freeBanks.filter { $0 > startBank }.sorted()
        let laterBanks = below + above
        let needed = max(partCount, 1) - 1
        guard laterBanks.count >= needed else { return nil }
        return [startBank] + laterBanks.prefix(needed)
    }

    /// The library item whose id is `id` (a bare library reference held by a
    /// slot's image or the MOS field), or nil when the image is a file path or
    /// an id the current listing does not carry. Lets a field show the server's
    /// title for a borrowed ROM, as it shows a browsed file's.
    static func item(forID id: String, in items: [LibraryEntry]) -> LibraryEntry? {
        items.first { $0.id == id }
    }

    /// The images to write to fit the set `set` at this bank: part 1 for this
    /// bank, part 2 for the bank below, and so on, in bank order (part 1 first).
    ///
    /// The server fills the lower banks itself from a bare set id, but writing
    /// the parts out as their own files gives the configurator one consistent
    /// representation -- the same the server resolves a set id to, and the same a
    /// saved machine's preset carries -- so every bank classifies on its own
    /// image and both rows read as taken at once. Each part's file is
    /// "<id>.<n>.rom", the server's set convention (n from 1).
    static func partImages(forSet set: LibraryEntry) -> [String] {
        let count = max(set.parts, 1)
        return (1...count).map { "\(set.id).\($0).rom" }
    }

    /// Classify a sideways bank's image as a part of a ROM set, or nil when it is
    /// not one (an ordinary single ROM, a browsed file, or empty). Reads against
    /// the current listing, so a set the machine can no longer fit still reads as
    /// a set if its parts are in the draft.
    ///
    /// Two forms classify: the resolved part file "<id>.<n>.rom" is part n; the
    /// bare set id (held only between choosing a set and the next re-resolve) is
    /// part 1. The set must be in `items` with its parts count.
    static func setPart(ofImage image: String, in items: [LibraryEntry]) -> RomSetPart? {
        guard !image.isEmpty, !image.contains("/") else { return nil }
        if let (stem, n) = splitPartFilename(image),
           let set = items.first(where: { $0.id == stem && $0.parts >= 2 }), n <= set.parts {
            return RomSetPart(setID: set.id, setTitle: set.title,
                              partNumber: n, totalParts: set.parts)
        }
        if let set = items.first(where: { $0.id == image && $0.parts >= 2 }) {
            return RomSetPart(setID: set.id, setTitle: set.title,
                              partNumber: 1, totalParts: set.parts)
        }
        return nil
    }

    /// Split a set part's file "<stem>.<n>.rom" into its stem and 1-based part
    /// number; nil for anything that is not that exact shape. Shipped ROM stems
    /// spell their version with underscores, so an ordinary ROM file has no inner
    /// dot and never splits.
    static func splitPartFilename(_ image: String) -> (stem: String, part: Int)? {
        guard image.hasSuffix(".rom") else { return nil }
        let base = image.dropLast(".rom".count)
        guard let dot = base.lastIndex(of: "."),
              let part = Int(base[base.index(after: dot)...]), part >= 1 else { return nil }
        let stem = String(base[..<dot])
        guard !stem.isEmpty else { return nil }
        return (stem, part)
    }
}

/// A sideways bank's image seen as a part of a ROM set: which set, and which of
/// its parts this bank holds. Lets the Memory rows show the set's title across
/// the banks it fills -- the chosen bank as the set, the bank below as its part
/// 2 -- and clear the parts together.
struct RomSetPart: Equatable {
    /// The set's library id (its stem, "<id>.<n>.rom" without the ".<n>.rom").
    let setID: String
    /// The set's title from the listing, "Acornsoft Logo 1.0e".
    let setTitle: String
    /// Which part this bank holds, 1 for the chosen bank.
    let partNumber: Int
    /// How many parts the set has.
    let totalParts: Int
}
