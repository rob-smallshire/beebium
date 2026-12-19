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
// Beebium offers two of these as settings in manifest.json, rom and ram, filled in through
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

// The board's switches, one field each. Extension fills rom and ram from the plugin's settings;
// every part of the board keeps a copy.
struct Options {
    // RAM fitted, in kilobytes: 128, 256, 512 or 1024. LK1 and the bank count choose it; Pandora's
    // size probe (Board.cpp) must find the right answer for each [R, F0018E to F001E2].
    int ram_kbytes = 1024;

    // The path of the Pandora ROM image (32 KB, two 27128 EPROMs), read when the machine starts.
    // Beebium always passes one (the manifest default acorn-pandora_2_00.rom), and every test names
    // its own, so there is no built-in fallback name here.
    std::string rom;

    // Whether an NMI that arrives before a handler's RETT is taken at once, nesting inside it. The
    // datasheet says it is [D], so it is here, provisionally. Nesting also fits PROBE5's transfer
    // edges best: without it the byte transfers (types 0 and 1) need 2 and 3 us more a byte than on
    // the board. But that fit rests on the cost of entering an NMI, which has never been timed and
    // is charged as an UND trap's [G]; with a cheaper entry the bytes might fit without nesting.
    // Only the hardware can settle it: PROBE8 is to time NMI entry alone, and to see whether a
    // second NMI is taken before RETT.
    bool nmi_nesting = true;

    // Clocks a Tube access costs beyond a RAM access, the same for a read and a write. That a read
    // costs something is measured: PROBE5's loop of Tube reads with the BBC quiet takes 5.772 us a
    // turn on the board, 5.772 here at 1 or 2, and 5.484 at 0 [M, build 0C062F77]. The value 1 is
    // inferred: at 2, page transfers to the 32016 fail at the 9 us a byte that the board keeps up
    // with, and ns32k-research's own model of PROBE5's loops finds 2 too slow and 1 the best [I].
    // Nothing shows what a write costs; that model allows 0 to 2, so it is charged as a read [I].
    // The cause is unknown.
    int tube_access_penalty = 1;

    // What every undriven data line reads as: the configuration link's spare bits, the Tube's
    // undriven high byte, and anything no device answers. The real value is unknown; the board's
    // multiplexed bus could leave old address bits there [G].
    uint8_t undriven_byte = 0xFF;

    // The Tube clock pause: when host and coprocessor select the Tube together the whole board
    // stops for as long as the host's select lasts [T, D]. Off until it is built (design 3.5),
    // then low priority; LK13 on the real board turns it off.
    bool clock_pause = false;

    // A forgiving Tube: holds data for the coprocessor long enough that a too-fast host filing
    // system does not corrupt a transfer. Off by default, so the emulation is faithful and ADFS
    // 1.30/1.50/2.03 hard-disc transfers may corrupt as on the real board [I, never tried on
    // hardware]; documented for people who just want their discs to work (design 4.10).
    bool forgiving_tube = false;

    // NS32081 Rev. D faults, kept as the real chip has them [D, National's errata]:
    //   fpu_movlf_zero_underflow  MOVLF of zero reports an underflow (and traps if enabled).
    //   fpu_false_inexact         converting some exact values to integers reports them inexact;
    //                             emulated only for the values the open-behaviour table lists, the
    //                             general rule being unknown (design 3.7).
    bool fpu_movlf_zero_underflow = true;
    bool fpu_false_inexact = true;

    // RAM fitted, in bytes, from ram_kbytes.
    uint32_t ram_bytes() const { return static_cast<uint32_t>(ram_kbytes) * 1024u; }
};

// One row per switch, named by its dotted name (tube.access_penalty): how to set it from text and
// read it back. See Options.cpp for why the switches are a table. Two are also in manifest.json.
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
