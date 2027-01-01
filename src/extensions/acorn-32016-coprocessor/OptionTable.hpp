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

// The switches both 32016 boards share, and the table machinery each board's options use: every
// switch is one row, so the plugin's settings, set_option and the tests all use one list, and a
// name or value not in it is refused rather than ignored. `choice` makes the row for a switch with
// named values, `boolean` the row for an on/off switch, `number` the row for a number with limits,
// `byte_number` the row for a byte, and `path` the row for the ROM; each row holds a function to
// set the field from text and one to read it back as text.
//
// Evidence labels, as the design uses them: [M] measured on hardware, [R] read from the Pandora ROM,
// [T] traced on the circuit diagram, [D] documented by Acorn or National, [I] inferred, [G] a guess.
// "The measured board" is the 6 MHz 32016 Co-Processor; nothing has been measured on the Cambridge
// Workstation's board.

#pragma once

#include "ns32k/Cpu.hpp"

#include <charconv>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// The switches that belong to the chips and the Tube, not to one board's decoding.
struct ChipOptions {
    // Which revisions of the NS32016 and NS32081 are fitted, as printed on the chips: whose fitted
    // clocks the instructions take. K/D, an NS32016 Rev. K with an NS32081 Rev. D, is the 6 MHz board
    // the timing was measured on [M]; R/E, a Rev. R with a Rev. E, is a 10 MHz board's [M, 2027-01-01].
    // The instructions behave the same on both [M]: only their clocks differ, the strings, CHECK, DEI,
    // MEI, SAVE, RESTORE, ENTER, EXIT and the floating-point instructions by a few clocks.
    ns32k::ChipRevision revision = ns32k::ChipRevision::KD;

    // The path of the Pandora ROM image (32 KB, two 27128 EPROMs), read when the machine starts.
    // Beebium always passes one (the manifest default acorn-pandora_2_00.rom), and every test names
    // its own, so there is no built-in fallback name here.
    std::string rom;

    // Whether an NMI that arrives before a handler's RETT is taken at once, nesting inside it. The
    // datasheet says it is [D], and on the measured board three NMIs 40 us apart, with a handler of
    // about 150 us, nested three deep [M, PROBEA, 2026-12-20].
    bool nmi_nesting = true;

    // Nanoseconds a Tube access costs beyond a RAM access, the same for a read and a write. On the
    // measured 6 MHz board a read costs 0.8 to 1.0 clocks more and a write 0.9 (133 to 167 ns),
    // while the ROM and the links cost the same as RAM [M, PROBE9, 2026-12-20]; one clock matches
    // the board, and at two, page transfers to the 32016 fail here at the 9 us a byte that the board
    // keeps up with [M, PROBE5]. The cause is unknown; no wait for the Tube is drawn on either
    // board's circuit diagram. Taken as a time, the Tube ULA's own access being fixed in
    // nanoseconds, and rounded up to whole clocks because the TCU lengthens a cycle by whole wait
    // states [I]: 1 clock at 6 MHz, 2 at 8 and 10 for anything in the measured range. Not measured
    // at 8 or 10 MHz. If the extra clock comes instead from logic clocked by the board, it would stay
    // 1 at every clock.
    int tube_access_ns = 150;

    // What every undriven data line reads as: the configuration links' spare bits, the Tube's
    // undriven high byte, and anything no device answers. The real value is unknown; the
    // multiplexed bus could leave old address bits there [G].
    uint8_t undriven_byte = 0xFF;

    // The Tube clock pause: when host and coprocessor select the Tube together the whole board
    // stops for as long as the host's select lasts [T, D]. Off until it is built (design 3.5),
    // then low priority. LK13 turns it off on the co-processor; the Workstation's board has no such
    // link.
    bool clock_pause = false;

    // NS32081 Rev. D faults, kept as the real chip has them [D, National's errata; M]:
    //   fpu_movlf_checks_exponent_only
    //       MOVLF of a zero or a denormal gives a zero and reports an underflow (and traps if
    //       enabled), and MOVLF of a NaN or an infinity traps as an overflow.
    //   fpu_false_inexact
    //       converting some exact values to integers reports them inexact; emulated only for the
    //       values the open-behaviour table lists, the general rule being unknown (design 3.7).
    //   fpu_missed_inexact
    //       converting some negative fractions to integers does not report them inexact [M]; the
    //       rule is inferred from a few numbers [I].
    // The Workstation's FPU revision is not known; the same faults are assumed [G].
    bool fpu_movlf_checks_exponent_only = true;
    bool fpu_false_inexact = true;
    bool fpu_missed_inexact = true;

    // The Tube access penalty in CPU clocks at `clock_mhz`: tube_access_ns rounded up to whole
    // clocks, exactly (a 6 MHz clock is 166.7 ns, so 166 ns is one clock and 167 two).
    int tube_access_clocks(int clock_mhz) const { return (tube_access_ns * clock_mhz + 999) / 1000; }

    // The CpuOptions the core wants, for a board with or without its FPU.
    ns32k::CpuOptions cpu_options(bool has_fpu) const {
        ns32k::CpuOptions cpu;
        cpu.revision = revision;
        cpu.has_fpu = has_fpu;
        cpu.fpu_movlf_checks_exponent_only = fpu_movlf_checks_exponent_only;
        cpu.fpu_false_inexact = fpu_false_inexact;
        cpu.fpu_missed_inexact = fpu_missed_inexact;
        cpu.nmi_nests = nmi_nesting;
        return cpu;
    }
};

// One row of a board's table: a switch named by its dotted name (tube.access_ns), how to set it
// from text and read it back.
template <class O>
struct BasicOptionRow {
    std::string key;
    std::vector<std::string> choices;  // For a number, its least and greatest. Empty for a path.
    std::function<bool(O&, const std::string&)> set;
    std::function<std::string(const O&)> get;
};

namespace option_rows {

// A switch's choices: each name a user types, with the value it stands for.
template <class Field>
using Names = std::vector<std::pair<std::string, Field>>;

// A row for a switch with a fixed list of named values. `field` finds the switch in the options;
// `names` pairs each name a user types with the value it stands for. get turns the value back into
// its name, which the tests use to check that every default would itself be accepted.
template <class O, class Field>
BasicOptionRow<O> choice(const std::string& key, Field& (*field)(O&), Names<Field> names) {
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
template <class O>
BasicOptionRow<O> boolean(const std::string& key, bool& (*field)(O&)) {
    return choice<O, bool>(key, field, {{"on", true}, {"off", false}});
}

// A whole number from text, all of it, within limits.
inline bool parse_int(const std::string& text, int low, int high, int& value) {
    const char* end = text.data() + text.size();
    const auto [at, error] = std::from_chars(text.data(), end, value);
    return error == std::errc() && at == end && value >= low && value <= high;
}

// A row for a number, refused outside its limits. The limits stop values that would break the
// emulator or make no sense (a negative penalty).
template <class O>
BasicOptionRow<O> number(const std::string& key, int& (*field)(O&), int low, int high) {
    const auto get = [field](const O& options) { return std::to_string(field(const_cast<O&>(options))); };
    const auto set = [field, low, high](O& options, const std::string& text) {
        int value = 0;
        if (!parse_int(text, low, high, value)) return false;
        field(options) = value;
        return true;
    };
    return {key, {std::to_string(low), std::to_string(high)}, set, get};
}

// A row for a byte: a number from 0 to 255 stored in a uint8_t.
template <class O>
BasicOptionRow<O> byte_number(const std::string& key, uint8_t& (*field)(O&)) {
    const auto get = [field](const O& options) { return std::to_string(field(const_cast<O&>(options))); };
    const auto set = [field](O& options, const std::string& text) {
        int value = 0;
        if (!parse_int(text, 0, 255, value)) return false;
        field(options) = static_cast<uint8_t>(value);
        return true;
    };
    return {key, {"0", "255"}, set, get};
}

// The row for the rom setting: a file path, taken as given. The board checks the file when it
// loads it.
template <class O>
BasicOptionRow<O> path(const std::string& key) {
    const auto get = [](const O& options) { return options.rom; };
    const auto set = [](O& options, const std::string& text) {
        options.rom = text;
        return true;
    };
    return {key, {}, set, get};
}

// The rows for ChipOptions' switches, the same on every board, after the board's own.
template <class O>
void append_chip_rows(std::vector<BasicOptionRow<O>>& table) {
#define CHIP_FIELD(name) [](O& o) -> auto& { return o.name; }
    using ns32k::ChipRevision;
    table.push_back(choice<O, ChipRevision>("chip_revision", CHIP_FIELD(revision),
                                            {{"K/D", ChipRevision::KD}, {"R/E", ChipRevision::RE}}));
    table.push_back(boolean<O>("nmi.nesting", CHIP_FIELD(nmi_nesting)));
    table.push_back(number<O>("tube.access_ns", CHIP_FIELD(tube_access_ns), 0, 10000));
    table.push_back(byte_number<O>("undriven.byte", CHIP_FIELD(undriven_byte)));
    table.push_back(boolean<O>("tube.clock_pause", CHIP_FIELD(clock_pause)));
    table.push_back(boolean<O>("fpu.movlf_checks_exponent_only", CHIP_FIELD(fpu_movlf_checks_exponent_only)));
    table.push_back(boolean<O>("fpu.false_inexact", CHIP_FIELD(fpu_false_inexact)));
    table.push_back(boolean<O>("fpu.missed_inexact", CHIP_FIELD(fpu_missed_inexact)));
#undef CHIP_FIELD
}

// Sets one switch from its name and its value as text. False for an unknown name or a refused
// value, so that the caller can report it instead of quietly leaving the default.
template <class O>
bool set_in(const std::vector<BasicOptionRow<O>>& table, O& options, const std::string& key,
            const std::string& value) {
    for (const auto& row : table) {
        if (row.key == key) return row.set(options, value);
    }
    return false;
}

}  // namespace option_rows
