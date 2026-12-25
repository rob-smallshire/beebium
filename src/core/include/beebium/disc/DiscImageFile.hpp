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

#pragma once

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace beebium {

// Update a disc image in place: open the file, have `update` seek, read and
// write in it, and close it. Returns why the image was not wholly updated, or
// nullopt when it was. Closing is part of the test, since a full volume may
// refuse the bytes only then.
template <typename Update>
std::optional<std::string> update_disc_image(const std::filesystem::path& filepath,
                                             Update&& update) {
    if (filepath.empty()) return "the disc has no image file";
    const auto reason = [](const char* otherwise) {
        return errno != 0 ? std::generic_category().message(errno) : std::string(otherwise);
    };
    errno = 0;
    std::fstream file(filepath, std::ios::binary | std::ios::in | std::ios::out);
    if (!file.is_open()) return reason("the file could not be opened");
    errno = 0;
    std::forward<Update>(update)(file);
    file.close();
    if (!file) return reason("the file could not be read and written in full");
    return std::nullopt;
}

}  // namespace beebium
