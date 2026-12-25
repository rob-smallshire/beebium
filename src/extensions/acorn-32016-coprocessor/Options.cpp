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

// The table of switches, by name: sets and checks each Options field (Options.hpp) from a name and
// a value. Three are Beebium settings (manifest.json); the rest change by editing a default.
//
// Why a table: every switch is one row, so the plugin's settings (Extension.cpp), set_option and
// the tests all use one list, and a name or value not in it is refused rather than ignored.
// `choice` makes the row for a switch with named values, `boolean` the row for an on/off switch,
// `number` the row for a number with limits, and `path` the row for the ROM; each row holds a
// function to set the field from text and one to read it back as text. FIELD(name), below, is
// shorthand for a small function that finds that field in an Options.

#include "Options.hpp"

#include <charconv>
#include <utility>

namespace {

using O = Options;

// A switch's choices: each name a user types, with the value it stands for.
template <class Field>
using Names = std::vector<std::pair<std::string, Field>>;

// A row for a switch with a fixed list of named values. `field` finds the switch in the options;
// `names` pairs each name a user types with the value it stands for. get turns the value back into
// its name, which the tests use to check that every default would itself be accepted.
template <class Field>
OptionRow choice(const std::string& key, Field& (*field)(O&), Names<Field> names) {
    std::vector<std::string> choices;
    for (const auto& [name, value] : names) choices.push_back(name);
    const auto get = [field, names](const O& options) {
        const Field now = field(const_cast<O&>(options));
        for (const auto& [name, value] : names) {
            if (value == now) return name;
        }
        return std::string();
    };
    const auto set = [field, names](O& options, const std::string& text) {
        for (const auto& [name, value] : names) {
            if (name == text) {
                field(options) = value;
                return true;
            }
        }
        return false;
    };
    return {key, choices, set, get};
}

// A row for an on/off switch, written "on" or "off".
OptionRow boolean(const std::string& key, bool& (*field)(O&)) {
    return choice<bool>(key, field, {{"on", true}, {"off", false}});
}

// A row for a number, refused outside its limits. The limits stop values that would break the
// emulator or make no sense (a negative penalty, a byte over 255).
OptionRow number(const std::string& key, int& (*field)(O&), int low, int high) {
    const auto get = [field](const O& options) { return std::to_string(field(const_cast<O&>(options))); };
    const auto set = [field, low, high](O& options, const std::string& text) {
        int value = 0;
        const char* end = text.data() + text.size();
        const auto [at, error] = std::from_chars(text.data(), end, value);
        if (error != std::errc() || at != end || value < low || value > high) return false;
        field(options) = value;
        return true;
    };
    return {key, {std::to_string(low), std::to_string(high)}, set, get};
}

// A row for the undriven byte, a number stored in a uint8_t: the same as number but with its own
// field accessor, so the limits keep it to a byte.
OptionRow byte_number(const std::string& key, uint8_t& (*field)(O&)) {
    const auto get = [field](const O& options) {
        return std::to_string(field(const_cast<O&>(options)));
    };
    const auto set = [field](O& options, const std::string& text) {
        int value = 0;
        const char* end = text.data() + text.size();
        const auto [at, error] = std::from_chars(text.data(), end, value);
        if (error != std::errc() || at != end || value < 0 || value > 255) return false;
        field(options) = static_cast<uint8_t>(value);
        return true;
    };
    return {key, {"0", "255"}, set, get};
}

// The row for the rom setting: a file path, taken as given. Board checks the file when it loads it.
OptionRow path(const std::string& key) {
    const auto get = [](const O& options) { return options.rom; };
    const auto set = [](O& options, const std::string& text) {
        options.rom = text;
        return true;
    };
    return {key, {}, set, get};
}

}  // namespace

// The table itself. The keys are the switches' dotted names: tube.access_ns for
// tube_access_ns. Beebium offers three of these (manifest.json); the rest are changed by editing
// their defaults. The table is built once, on first use. FIELD(name) makes the small function that
// finds that field in an Options.
#define FIELD(name) [](O& o) -> auto& { return o.name; }
const std::vector<OptionRow>& option_table() {
    static const std::vector<OptionRow> table = {
        choice<int>("ram", FIELD(ram_kbytes), {{"128", 128}, {"256", 256}, {"512", 512}, {"1024", 1024}}),
        path("rom"),
        choice<int>("clock", FIELD(clock_mhz), {{"6", 6}, {"8", 8}, {"10", 10}}),

        boolean("nmi.nesting", FIELD(nmi_nesting)),
        number("tube.access_ns", FIELD(tube_access_ns), 0, 10000),
        byte_number("undriven.byte", FIELD(undriven_byte)),
        boolean("tube.clock_pause", FIELD(clock_pause)),
        boolean("fpu.movlf_checks_exponent_only", FIELD(fpu_movlf_checks_exponent_only)),
        boolean("fpu.false_inexact", FIELD(fpu_false_inexact)),
        boolean("fpu.missed_inexact", FIELD(fpu_missed_inexact)),
    };
    return table;
}
#undef FIELD

// Sets one switch from its name and its value as text. False for an unknown name or a refused
// value, so that the caller can report it instead of quietly leaving the default.
bool set_option(Options& options, const std::string& key, const std::string& value) {
    for (const OptionRow& row : option_table()) {
        if (row.key == key) return row.set(options, value);
    }
    return false;
}
