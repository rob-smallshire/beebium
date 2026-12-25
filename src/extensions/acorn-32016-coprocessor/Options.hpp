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

// The Acorn 32016 Co-Processor plugin: every run-time switch for the board, with its default and
// the evidence behind it. docs/discussion/ns32016-coprocessor-design.md (sections 3 to 4) is the
// specification. Each comment names its source with the evidence label the design uses: [M]
// measured on hardware, [R] read from the Pandora ROM, [T] traced on the circuit diagram, [D]
// documented by Acorn or National, [I] inferred, [G] a guess to fill a gap.
//
// Beebium offers three of these as settings in manifest.json, rom, ram and clock, filled in through
// set_option when the machine is built. To change any other, edit its default here and rebuild;
// the test options_defaults_are_in_range checks the edit, because Beebium does not see these.
// The core's own switches (the NS32016 and NS32081 behaviours that belong to the chips, not the
// board) live in ns32k/ and are reached through the core's options once that header lands; the
// two Rev. D FPU faults are kept here because the design lists them among this plugin's switches.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The board's switches, one field each. Extension fills rom, ram and clock from the plugin's
// settings; every part of the board keeps a copy.
struct Options {
    // The CPU clock, in MHz: 6, 8 or 10, from a 12, 16 or 20 MHz crystal. Most boards were sold at 6
    // [M, the measured board; D], a few at 8 [D], and some owners have since fitted 10 MHz parts [D,
    // owners' reports]. The instruction timings are in CPU clocks and hold at every clock (the chips
    // take the same clocks whatever their speed); what moves is time on the board:
    //   - the DRAM refresh counter runs on the board's clock, since stopping the TCU's clock stops it
    //     [T, design 3.5], so it stays 64 CPU clocks and a refresh comes sooner in real time:
    //     10.7 us at 6 MHz, 8 us at 8 and 6.4 us at 10 [I];
    //   - the Tube access penalty is a time, so it is more clocks on a faster board (below);
    //   - no wait state is added to RAM or ROM at 8 or 10 MHz [G]. Whether a faster board needs one
    //     depends on the parts its owner fitted; a timing loop run from RAM and from ROM on an 8 or
    //     10 MHz board would settle it.
    // The 3,067-loop oracle and CONFORM were run at 6 MHz; at 8 and 10 the board figures are
    // inferred, not measured.
    int clock_mhz = 6;

    // RAM fitted, in kilobytes: 128, 256, 512 or 1024. LK1 and the bank count choose it; Pandora's
    // size probe (Board.cpp) must find the right answer for each [R, F0018E to F001E2].
    int ram_kbytes = 1024;

    // The path of the Pandora ROM image (32 KB, two 27128 EPROMs), read when the machine starts.
    // Beebium always passes one (the manifest default acorn-pandora_2_00.rom), and every test names
    // its own, so there is no built-in fallback name here.
    std::string rom;

    // Whether an NMI that arrives before a handler's RETT is taken at once, nesting inside it. The
    // datasheet says it is [D], and on the board three NMIs 40 us apart, with a handler of about
    // 150 us, nested three deep [M, PROBEA, 2026-12-20].
    bool nmi_nesting = true;

    // Nanoseconds a Tube access costs beyond a RAM access, the same for a read and a write. On the
    // 6 MHz board a read costs 0.8 to 1.0 clocks more and a write 0.9 (133 to 167 ns), while the ROM
    // and the links cost the same as RAM [M, PROBE9, 2026-12-20]; one clock matches the board, and at
    // two, page transfers to the 32016 fail here at the 9 us a byte that the board keeps up with
    // [M, PROBE5]. The cause is unknown. Taken as a time, the Tube ULA's own access being fixed in
    // nanoseconds, and rounded up to whole clocks because the TCU lengthens a cycle by whole wait
    // states [I]: 1 clock at 6 MHz, 2 at 8 and 10 for anything in the measured range. Not measured
    // at 8 or 10 MHz. If the extra clock comes instead from logic clocked by the board, it would stay
    // 1 at every clock.
    int tube_access_ns = 150;

    // What every undriven data line reads as: the configuration link's spare bits, the Tube's
    // undriven high byte, and anything no device answers. The real value is unknown; the board's
    // multiplexed bus could leave old address bits there [G].
    uint8_t undriven_byte = 0xFF;

    // The Tube clock pause: when host and coprocessor select the Tube together the whole board
    // stops for as long as the host's select lasts [T, D]. Off until it is built (design 3.5),
    // then low priority; LK13 on the real board turns it off.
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
    bool fpu_movlf_checks_exponent_only = true;
    bool fpu_false_inexact = true;
    bool fpu_missed_inexact = true;

    // RAM fitted, in bytes, from ram_kbytes.
    uint32_t ram_bytes() const { return static_cast<uint32_t>(ram_kbytes) * 1024u; }

    // The Tube access penalty in CPU clocks at this clock: tube_access_ns rounded up to whole clocks,
    // exactly (a 6 MHz clock is 166.7 ns, so 166 ns is one clock and 167 two).
    int tube_access_clocks() const { return (tube_access_ns * clock_mhz + 999) / 1000; }
};

// One row per switch, named by its dotted name (tube.access_ns): how to set it from text and
// read it back. See Options.cpp for why the switches are a table. Three are also in manifest.json.
struct OptionRow {
    std::string key;
    std::vector<std::string> choices;  // For a number, its least and greatest. Empty for a path.
    std::function<bool(Options&, const std::string&)> set;
    std::function<std::string(const Options&)> get;
};
// The table of every switch, built on first use.
const std::vector<OptionRow>& option_table();

// Sets one switch from its name and its value as text. False for an unknown name or value, so that
// nothing is quietly left at its default.
bool set_option(Options& options, const std::string& key, const std::string& value);
