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

// The Acorn 32016 Co-Processor plugin: every run-time switch for the board, with its default and
// the evidence behind it. docs/discussion/ns32016-coprocessor-design.md (sections 3 to 4) is the
// specification. Each comment names its source with the evidence label the design uses: [M]
// measured on hardware, [R] read from the Pandora ROM, [T] traced on the circuit diagram, [D]
// documented by Acorn or National, [I] inferred, [G] a guess to fill a gap.
//
// Beebium offers four of these as settings in manifest.json, rom, ram, clock and rom_wait, filled in through
// set_option when the machine is built. To change any other, edit its default here and rebuild;
// the test options_defaults_are_in_range checks the edit, because Beebium does not see these.
// The switches that belong to the chips and the Tube rather than this board (NMI nesting, the Tube
// penalty, the undriven byte, the clock pause and the NS32081's Rev. D faults) are ChipOptions',
// in OptionTable.hpp, which the Cambridge Workstation's board shares.

#pragma once

#include "OptionTable.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The board's switches, one field each, beside the chips' (ChipOptions). Extension fills rom, ram
// and clock from the plugin's settings; every part of the board keeps a copy.
struct Options : ChipOptions {
    // The CPU clock, in MHz: 6, 8 or 10, from a 12, 16 or 20 MHz crystal. Most boards were sold at 6
    // [M, the measured board; D], a few at 8 [D], and some owners have since fitted 10 MHz parts [D,
    // owners' reports]. The instruction timings are in CPU clocks and hold at every clock (the chips
    // take the same clocks whatever their speed); what moves is time on the board:
    //   - the DRAM refresh counter runs on the board's clock, since stopping the TCU's clock stops it
    //     [T, design 3.5], so it stays 64 CPU clocks and a refresh comes sooner in real time:
    //     10.7 us at 6 MHz, 8 us at 8 and 6.4 us at 10 [I];
    //   - the Tube access penalty is a time, so it is more clocks on a faster board
    //     (ChipOptions::tube_access_ns);
    //   - no wait state is added to RAM at any clock: a 10 MHz board's RAM has none [M, 2027-01-01].
    //     Its ROM has one, from LK3, which rom_wait sets.
    // The 3,067-loop oracle and CONFORM were run at 6 MHz, and a 3,681-loop oracle on a 10 MHz board
    // with rom_wait 1 and the R/E chips; at 8 MHz the board figures are inferred, not measured.
    int clock_mhz = 6;

    // Wait states on every bus cycle, fetch or data, that reaches the ROM: 0, 1 or 2, from LK3 (PW1
    // gives 1, PW2 gives 2) [T]. None on the measured 6 MHz board, whose ROM costs the same as RAM
    // [M, PROBE9]; one on a 10 MHz board, with LK3 at PW1, where the model then meets its reads of the
    // ROM to within 0.15 clocks a read [M, PROBEB, 2027-01-01]. Whether the wait follows the ROM's
    // select while the board boots, when the ROM answers at low addresses, is read from the
    // diagram, not traced [I].
    int rom_wait = 0;

    // RAM fitted, in kilobytes: 128, 256, 512 or 1024. LK1 and the bank count choose it; Pandora's
    // size probe (Board.cpp) must find the right answer for each [R, F0018E to F001E2].
    int ram_kbytes = 1024;

    // RAM fitted, in bytes, from ram_kbytes.
    uint32_t ram_bytes() const { return static_cast<uint32_t>(ram_kbytes) * 1024u; }

    // The Tube access penalty in CPU clocks at this board's clock.
    int tube_access_clocks() const { return ChipOptions::tube_access_clocks(clock_mhz); }
};

// One row per switch, named by its dotted name (tube.access_ns): how to set it from text and
// read it back. See OptionTable.hpp for why the switches are a table. Four, and the chips'
// chip_revision, are also in manifest.json.
using OptionRow = BasicOptionRow<Options>;
// The table of every switch, built on first use.
const std::vector<OptionRow>& option_table();

// Sets one switch from its name and its value as text. False for an unknown name or value, so that
// nothing is quietly left at its default.
bool set_option(Options& options, const std::string& key, const std::string& value);
