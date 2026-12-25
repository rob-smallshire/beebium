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

// The Cambridge Workstation's 32016 board ("Large 32016 Second Processor", drawing 0118,100/C):
// every run-time switch, with its default and the evidence behind it. The specification is
// docs/discussion/acw-32016-board.md, cited below by its sections (a to f); it reads the ACW 443
// service manual (Acorn 0420,001, January 1987) and its circuit diagram. Nothing on this board has
// been measured. Evidence labels as OptionTable.hpp gives them: [T] traced on the circuit diagram,
// [D] documented by the manual, [I] inferred, [G] a guess; and [P] seen in the photograph of one
// real board that the specification cites.
//
// Beebium offers five of these as settings in manifest.json: rom, ram, clock, refresh and wait.
// The rest, and the chips' switches (ChipOptions, shared with the co-processor), change by editing
// a default and rebuilding.

#pragma once

#include "OptionTable.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct AcwOptions : ChipOptions {
    // The CPU clock in MHz: 10 from the 20 MHz crystal the drawing and the bill of materials give,
    // with 10 MHz parts for the CPU, FPU and TCU [T, D; section c]. The manual's link notes also
    // treat an 8 MHz build with a 16 MHz crystal as one that existed (p99), so 8 is offered [D].
    // Nothing faster: the TCU's WAIT2, WAIT4 and WAIT8 are undriven, the parts are 10 MHz and the
    // DRAMs 150 ns [T]. Five CPU clocks a host cycle at 10, four at 8.
    int clock_mhz = 10;

    // RAM fitted, in kilobytes: 512 to 4096 in 512 KB steps. Eight banks of sixteen 256K x 1 chips,
    // chosen by A19 to A21, fill without gaps; production machines had 4 MB (p99) and a drawing
    // shows 1 MB at manufacture (p101) [T, D; section b]. Nothing above 4 MB: no provision [T].
    int ram_kbytes = 4096;

    // The refresh interval in CPU clocks, link S12: 64 for output 2QC, the middle of three and the
    // pair the drawing shows linked, because each refresh resets the counter, so 2QC first rises
    // after 64 clocks; 128 for 2QD. The manual's "every 16 us" is 2QC's nominal division by 128 at
    // 8 MHz, the divider's figure rather than the circuit's [T, medium; section b]. The hold, four
    // clocks, is the co-processor's measured figure and the core's; the chain looks the same [I].
    int refresh_clocks = 64;

    // The wait state on every bus cycle, link MLW1A, which ties the TCU's WAIT1 low [T; section c].
    // The manual's rule for it is "link if Xtal is > 16Mhz" (p99), and p89 says 10 MHz needs 150 ns
    // memory "and a single wait state" [D]; so auto, the default, means one at 10 MHz and none at
    // 8. On and off force it. MLW1B, a wait on ROM cycles only, is "no link required" and not
    // offered. The FPU's slave cycles are lengthened too, as the core counts them; whether they are
    // is not known (they do not start with ADS) [G].
    enum class Wait { Auto, On, Off };
    Wait wait = Wait::Auto;

    // The configuration byte at F90000, links S1 to S8 on AD0 to AD7, an open link reading 1 and a
    // fitted link meaning the part is absent (p99). FD: S1 open, the FPU fitted (on the bill of
    // materials) [I, high]; S2 fitted, no MMU known [I, medium]; S3 to S8 open, reserved, the
    // factory setting not stated [G]. The photograph disagrees: no shunt is visible on S1 to S8,
    // which would read FF and claim an MMU that is not there [P]. FD is kept because it is the
    // manual's rule for a board without an MMU, shunts may have been lost since, and Pandora V2.00
    // never reads the links (see "The configuration links"). The high byte of a word is undriven.
    // The core's FPU follows S1.
    uint8_t links = 0xFD;

    // What a read of an empty RAM bank below 4 MB gives, in each byte: the memory side of the data
    // bus has 3.3 kilohm packs RP1 and RP2, each linked to +5V or 0V, so all ones or all zeros [T];
    // which way they were linked is not stated, and all ones is taken [G; section a].
    uint8_t empty_bank_byte = 0xFF;

    uint32_t ram_bytes() const { return static_cast<uint32_t>(ram_kbytes) * 1024u; }

    // Wait states added to every bus cycle.
    int wait_states() const {
        switch (wait) {
            case Wait::On: return 1;
            case Wait::Off: return 0;
            case Wait::Auto: break;
        }
        return clock_mhz > 8 ? 1 : 0;  // a crystal over 16 MHz.
    }

    // The Tube access penalty in CPU clocks at this board's clock (ChipOptions::tube_access_ns): no
    // extra wait for the Tube is drawn on this board either [T], so the co-processor's measured
    // figure is carried over as a time [I].
    int tube_access_clocks() const { return ChipOptions::tube_access_clocks(clock_mhz); }
};

using AcwOptionRow = BasicOptionRow<AcwOptions>;
// The table of every switch, built on first use.
const std::vector<AcwOptionRow>& acw_option_table();

// Sets one switch from its name and its value as text. False for an unknown name or value.
bool set_acw_option(AcwOptions& options, const std::string& key, const std::string& value);
