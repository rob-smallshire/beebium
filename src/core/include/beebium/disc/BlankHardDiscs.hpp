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

// Blank hard disc templates: a directory of empty hard discs, each a pair of
// files sharing a base name, which is the label a user chooses it by:
// "<label>.dat.gz", the image compressed with gzip (an empty disc is nearly
// all zeros), and "<label>.dsc", its geometry. As with the floppy templates
// (BlankDiscs.hpp), Beebium makes no disc format itself: a new blank hard disc
// is the template's image inflated to "<destination>.dat", with a copy of its
// .dsc beside it. The server finds the directory (blank-hard-discs/ beside its
// presets); the CLI's list-blank-hard-discs and create-hard-disc and
// DiscService's ListBlankHardDiscs and CreateHardDisc all come here.

#pragma once

#include "BlankDiscs.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace beebium {

// One blank hard disc template.
struct BlankHardDiscTemplate {
    std::string label;                     // the base name the two files share
    std::filesystem::path image_filepath;  // "<label>.dat.gz"
    std::filesystem::path dsc_filepath;    // "<label>.dsc"
    std::uintmax_t size_bytes;             // the image's size inflated
};

// The templates in `dirpath`, in label order: each .dat.gz with a .dsc beside
// it. Hidden files, an image without its .dsc and a .dsc without its image are
// left out. No directory means no templates.
std::vector<BlankHardDiscTemplate> list_blank_hard_discs(
    const std::optional<std::filesystem::path>& dirpath);

// The template labelled `label` in `dirpath`, if there is one.
std::optional<BlankHardDiscTemplate> find_blank_hard_disc(
    const std::optional<std::filesystem::path>& dirpath, const std::string& label);

// Inflate the template labelled `label` in `dirpath` to a .dat at
// `destination_filepath` and copy its .dsc beside it. A destination without
// an extension gets .dat, and one with another extension is refused, since
// the server opens a hard disc by its .dat. An existing .dat or .dsc there is
// refused unless `overwrite`. The created .dat's path is the result's
// created_filepath; the two new files are ordinary writable files.
CreateBlankDiscResult create_blank_hard_disc(const std::optional<std::filesystem::path>& dirpath,
                                             const std::string& label,
                                             const std::filesystem::path& destination_filepath,
                                             bool overwrite);

}  // namespace beebium
