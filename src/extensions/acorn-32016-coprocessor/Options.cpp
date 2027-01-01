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

// The co-processor's table of switches, by name: its own four, which are Beebium settings
// (manifest.json), then the chips' (OptionTable.hpp), which change by editing a default.

#include "Options.hpp"

using namespace option_rows;
using O = Options;

// The table itself, built once, on first use. FIELD(name) makes the small function that finds that
// field in an Options.
#define FIELD(name) [](O& o) -> auto& { return o.name; }
const std::vector<OptionRow>& option_table() {
    static const std::vector<OptionRow> table = [] {
        std::vector<OptionRow> rows = {
            choice<O, int>("ram", FIELD(ram_kbytes), {{"128", 128}, {"256", 256}, {"512", 512}, {"1024", 1024}}),
            path<O>("rom"),
            choice<O, int>("clock", FIELD(clock_mhz), {{"6", 6}, {"8", 8}, {"10", 10}}),
            choice<O, int>("rom_wait", FIELD(rom_wait), {{"0", 0}, {"1", 1}, {"2", 2}}),
        };
        append_chip_rows(rows);
        return rows;
    }();
    return table;
}
#undef FIELD

bool set_option(Options& options, const std::string& key, const std::string& value) {
    return set_in(option_table(), options, key, value);
}
