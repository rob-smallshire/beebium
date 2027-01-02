// Copyright © 2027 Robert Smallshire <robert@smallshire.org.uk>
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

/// Names a machine's sideways slots by what the draft puts in them, for the
/// options that take a slot's number (client-specification.md 5.11).
struct SidewaysSlotNames {
    let schema: SidewaysSchemaSection?
    /// Says which cartridge is fitted at a cartridge socket's point; nil on a
    /// model with no extensions.
    var extensionsSchema: ExtensionsSchemaSection?
    /// The ROM library listing, whose titles the Memory section shows.
    var library: [LibraryEntry] = []

    /// "<slot>: <contents>", the contents worded as the Memory section words them.
    @MainActor
    func label(ofSlot slot: Int, in draft: MachineDraft, titles: RomTitleCache) -> String {
        "\(slot): \(contents(ofSlot: slot, in: draft, titles: titles))"
    }

    @MainActor
    private func contents(ofSlot slot: Int, in draft: MachineDraft,
                          titles: RomTitleCache) -> String {
        let slots = draft.sidewaysBank?.slots ?? []
        guard let schema, let socket = schema.sockets.first(where: { $0.slots.contains(slot) }) else {
            let content = slots.first { $0.slot == slot }.map(SidewaysSocketEditor.Content.init(slot:))
            return titles.displayText(for: content ?? .empty, library: library)
        }
        let content = SidewaysSocketEditor(schema: schema).content(for: socket, in: slots)
        if socket.isCartridgeProvided, content.kind == .empty || !hasCartridge(socket, in: draft) {
            return "Cartridge"
        }
        return titles.displayText(for: content, library: library)
    }

    private func hasCartridge(_ socket: SidewaysSocketSchema, in draft: MachineDraft) -> Bool {
        guard let extensionsSchema else { return false }
        if case .cartridgePresent = CartridgeSockets(extensionsSchema: extensionsSchema)
            .state(of: socket, in: draft) { return true }
        return false
    }
}

extension View {
    /// Look up the titles of `images` in `titles`, and again when they change.
    func resolvingRomTitles(
        of images: [String], in titles: RomTitleCache,
        with resolver: (@MainActor (String) async -> RomHeaderInfo?)?
    ) -> some View {
        task(id: images) {
            titles.resolver = resolver
            for image in images { await titles.resolve(image) }
        }
    }
}

extension MachineDraft {
    /// The images of every sideways slot that has one.
    var sidewaysImages: [String] {
        (sidewaysBank?.slots ?? []).compactMap(\.imageUri)
    }
}
