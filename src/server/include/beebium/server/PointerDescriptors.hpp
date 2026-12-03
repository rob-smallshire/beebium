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

// Where the library says the software a machine is running keeps its pointer
// (#211): the "pointer" blocks of its fitted ROMs and mounted discs.

#pragma once

#include "beebium/library/Library.hpp"
#include "beebium/pointing/PointerFollower.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace beebium::server {

// The names a machine may give the RAM a manifest calls `address_space`.
inline std::vector<std::string> regions_of_address_space(const std::string& address_space) {
    if (address_space == "main") return {"main_ram"};
    if (address_space == "shadow") return {"shadow_ram", "lynne"};
    return {"bank_" + address_space.substr(address_space.find(':') + 1)};
}

// Only words in graphics units, which are all the server can follow.
inline void add_pointer_variables(const library::Item& item, PointerVariables& variables) {
    if (!item.pointer) return;
    const auto& pointer = *item.pointer;
    if (pointer.units != "graphics" || pointer.x.width != 2 || pointer.y.width != 2) return;
    for (const auto& region : regions_of_address_space(pointer.address_space)) {
        variables.x.push_back({region, pointer.x.address, pointer.gain, pointer.x.lowest,
                               pointer.x.highest});
        variables.y.push_back({region, pointer.y.address, pointer.gain, pointer.y.lowest,
                               pointer.y.highest});
    }
}

// `disc_ids` are the library ids of the discs in the drives.
inline PointerVariables known_pointer_variables(const library::Library& roms,
                                                const std::set<std::string>& fitted_rom_sha1s,
                                                const library::Library& discs,
                                                const std::set<std::string>& disc_ids) {
    PointerVariables variables;
    for (const auto& disc : discs.items()) {
        if (disc_ids.contains(disc.id)) add_pointer_variables(disc, variables);
    }
    for (const auto& rom : roms.items()) {
        const bool fitted =
            rom.is_set() ? std::all_of(rom.parts.begin(), rom.parts.end(),
                                       [&](const library::Part& part) {
                                           return fitted_rom_sha1s.contains(part.sha1);
                                       })
                         : fitted_rom_sha1s.contains(rom.sha1);
        if (fitted) add_pointer_variables(rom, variables);
    }
    return variables;
}

}  // namespace beebium::server
