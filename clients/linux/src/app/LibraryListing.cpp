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

#include "app/LibraryListing.hpp"

#include <QMenu>

#include <grpcpp/grpcpp.h>

#include <algorithm>
#include <iterator>

namespace beebium::linux_client {

std::vector<LibraryEntry> visible_library_entries(const std::vector<LibraryEntry>& entries) {
    std::vector<LibraryEntry> visible;
    std::copy_if(entries.begin(), entries.end(), std::back_inserter(visible),
                 [](const LibraryEntry& entry) { return entry.usable; });
    std::stable_sort(visible.begin(), visible.end(), [](const LibraryEntry& a, const LibraryEntry& b) {
        if (a.from_preset != b.from_preset) {
            return a.from_preset;
        }
        const int order = QString::compare(a.title, b.title, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.id < b.id;
    });
    return visible;
}

void LibraryMenuSections::before_item(bool from_preset) {
    if (!from_preset && preset_added_ && !separated_) {
        menu_->addSeparator();
        separated_ = true;
    }
    preset_added_ = preset_added_ || from_preset;
}

const LibraryEntry* find_library_entry(const std::vector<LibraryEntry>& entries, const QString& id) {
    for (const auto& entry : entries) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

std::vector<LibraryEntry> list_library(beebium::LibraryService::Stub& stub,
                                       grpc::ClientContext& context, beebium::LibraryItemKind kind) {
    beebium::ListLibraryRequest request;
    request.set_kind(kind);
    beebium::ListLibraryResponse response;
    std::vector<LibraryEntry> entries;
    if (!stub.ListLibrary(&context, request, &response).ok()) {
        return entries;
    }
    for (const auto& item : response.items()) {
        entries.push_back({QString::fromStdString(item.id()), QString::fromStdString(item.title()),
                           QString::fromStdString(item.description()),
                           QString::fromStdString(item.filename()), item.usable(), item.writable(),
                           item.origin() == beebium::LIBRARY_ITEM_ORIGIN_PRESET});
    }
    return entries;
}

}  // namespace beebium::linux_client
