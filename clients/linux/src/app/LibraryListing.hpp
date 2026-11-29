// Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_LINUX_APP_LIBRARY_LISTING_HPP
#define BEEBIUM_LINUX_APP_LIBRARY_LISTING_HPP

#include "library.grpc.pb.h"

#include <QString>

class QMenu;

#include <vector>

namespace grpc {
class ClientContext;
}

namespace beebium::linux_client {

// One item of the server's library, a disc or a tape, as its listing gives
// it: the server has judged it against the running machine
// (docs/discussion/library-design.md).
struct LibraryEntry {
    QString id;           // the bare name an insert takes; never a path
    QString title;        // "Acorn Welcome Disc 1.22"
    QString description;  // a sentence or two, for a tooltip
    QString filename;     // the id with its extension: a copy's name
    bool usable = false;
    bool writable = false;
    bool from_preset = false;  // the machine's own library's, from its preset
};

// What a Library menu offers, in its order: the usable items only, the
// machine's own before the built-in ones, each by title as a person reads
// it, case aside, the id settling equal titles.
std::vector<LibraryEntry> visible_library_entries(const std::vector<LibraryEntry>& entries);

// Draws a Library menu's two groups, given its items in order: a separator
// where the built-in items start after the machine's own, and none where
// either group is empty (client specification 9.8).
class LibraryMenuSections {
public:
    explicit LibraryMenuSections(QMenu* menu) : menu_(menu) {}

    // Called before each item is added to the menu.
    void before_item(bool from_preset);

private:
    QMenu* menu_;
    bool preset_added_ = false;
    bool separated_ = false;
};

// The entry with this id, or none.
const LibraryEntry* find_library_entry(const std::vector<LibraryEntry>& entries, const QString& id);

// The library's items of one kind, asked for by that kind so that no other
// kind's items arrive; none where the call fails.
std::vector<LibraryEntry> list_library(beebium::LibraryService::Stub& stub,
                                       grpc::ClientContext& context, beebium::LibraryItemKind kind);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_LIBRARY_LISTING_HPP
