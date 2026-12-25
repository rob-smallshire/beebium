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

// The Workstation board's table of switches: its five settings (manifest.json), its two further
// board switches, then the chips' (OptionTable.hpp).

#include "AcwOptions.hpp"

using namespace option_rows;
using O = AcwOptions;

#define FIELD(name) [](O& o) -> auto& { return o.name; }
const std::vector<AcwOptionRow>& acw_option_table() {
    static const std::vector<AcwOptionRow> table = [] {
        Names<int> sizes;
        for (int kbytes = 512; kbytes <= 4096; kbytes += 512) sizes.push_back({std::to_string(kbytes), kbytes});
        std::vector<AcwOptionRow> rows = {
            path<O>("rom"),
            choice<O, int>("ram", FIELD(ram_kbytes), sizes),
            choice<O, int>("clock", FIELD(clock_mhz), {{"8", 8}, {"10", 10}}),
            choice<O, int>("refresh", FIELD(refresh_clocks), {{"64", 64}, {"128", 128}}),
            choice<O, O::Wait>("wait", FIELD(wait), {{"auto", O::Wait::Auto}, {"on", O::Wait::On}, {"off", O::Wait::Off}}),
            byte_number<O>("links.byte", FIELD(links)),
            byte_number<O>("empty_bank.byte", FIELD(empty_bank_byte)),
        };
        append_chip_rows(rows);
        return rows;
    }();
    return table;
}
#undef FIELD

bool set_acw_option(AcwOptions& options, const std::string& key, const std::string& value) {
    return set_in(acw_option_table(), options, key, value);
}
