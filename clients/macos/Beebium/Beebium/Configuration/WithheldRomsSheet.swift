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

/// The sheet behind a ROM picker's "N more need hardware not yet fitted..." line
/// (spec 5.10, #330): it lists, by title, the library ROMs this draft could take
/// once the right hardware is fitted, with the server's reason sentence beneath
/// each. It informs and fits nothing; its one control is Close. The user fits the
/// hardware in the Tube or Peripherals step and finds the ROM in the submenu on
/// return, since the listing is re-fetched when the draft changes.
struct WithheldRomsSheet: View {
    /// The sheet's content: the withheld items for a socket, already sorted by
    /// title. Identifiable so `.sheet(item:)` drives it.
    struct Model: Identifiable {
        let id = UUID()
        let items: [LibraryEntry]
    }

    /// The title and intro match the Linux client's dialog, so both clients read
    /// the same (spec 5.10, #330).
    static let title = "ROMs That Need Hardware"
    static let intro = "This machine could take these ROMs once it has what each needs. Fit the hardware in another step, and the ROM is offered in the Library menu."

    let model: Model
    let onClose: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text(Self.title)
                .font(.headline)
            Text(Self.intro)
                .font(.callout)
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            ScrollView {
                VStack(alignment: .leading, spacing: 12) {
                    ForEach(model.items, id: \.id) { item in
                        VStack(alignment: .leading, spacing: 2) {
                            Text(item.title)
                                .fontWeight(.medium)
                            Text(item.reason)
                                .font(.callout)
                                .foregroundColor(.secondary)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .frame(maxHeight: 260)

            HStack {
                Spacer()
                Button("Close", action: onClose)
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(20)
        .frame(width: 420)
    }
}
