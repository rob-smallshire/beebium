// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_LINUX_SERVERS_PRESET_LIBRARY_HPP
#define BEEBIUM_LINUX_SERVERS_PRESET_LIBRARY_HPP

#include "servers/CoreCli.hpp"

#include <QString>
#include <QStringList>

#include <vector>

namespace beebium::linux_client {

// The order the preset library lists presets in, as the macOS client's:
// by release date, a missing month or day as 00 and no date last, then by
// name as a person reads numbers in it.
std::vector<PresetListing> library_order(std::vector<PresetListing> presets);

// The catalogue's order and the New Machine picker's (5.1): the built-in base
// machines, then the other built-ins, then the user's presets, each group by
// name in natural, case-insensitive order ("Model B+ 64K" before "Model B+
// 128K").
std::vector<PresetListing> catalogue_order(std::vector<PresetListing> presets);
// Whether a preset is in the catalogue's first group: a built-in the server
// marks base.
bool listed_as_base(const PresetListing& preset);

// Whether a preset answers the catalogue's search (5.1): every word of the
// query, split on whitespace alone, found case-insensitively in its name,
// its description, a value of its facets or a keyword. An empty query
// matches every preset.
bool preset_matches(const PresetListing& preset, const QString& query);

// The preset library's commands, run by the preset's model's server:
// create-preset from another under a new name (its description and date
// come with it), export-preset to an archive, delete-preset of a user's.
QStringList duplicate_preset_arguments(const PresetListing& source, const QString& name);
QStringList export_preset_arguments(const PresetListing& preset, const QString& filepath);
QStringList delete_preset_arguments(const PresetListing& preset);

// The name Duplicate suggests: "<base> Copy", then "<base> Copy 2" and on,
// the first not taken, a copy's own "Copy N" giving way to the next.
QString duplicate_name(const QString& name, const QStringList& taken);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_SERVERS_PRESET_LIBRARY_HPP
