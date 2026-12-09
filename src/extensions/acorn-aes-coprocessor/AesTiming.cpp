// Copyright 2026 James Sargent <acheton1984@letterboxes.org>
//
// This file is part of AESulator, a plugin for Beebium.
//
// AESulator is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. AESulator is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with AESulator.
// If not, see <https://www.gnu.org/licenses/>.

// AESulator: the Acorn ARM Evaluation System, a Beebium plugin.
// AesTiming.cpp, cycle costs and refresh, in crystal ticks
// version 2.3.1, 9 December 2026.

// Board time. AesTiming is the board's clock: AesMemory passes it every memory cycle and every
// internal cycle the ARM makes, and it adds each one's cost to a running total of crystal ticks,
// ticks_. AesTube compares that total with the host's time to keep the ARM in step with the BBC,
// the debugger shows it as the cycle count, and the Tube log stamps its rows with it. So every
// cycle must come through here, and its cost must include the two things that can stretch it:
// the RAM's refresh, and the wait states of the ROM and the Tube.
//
// The units:
//   tick         one period of the 20 MHz crystal, 50 ns.
//   S cycle      a sequential memory cycle, to the word after the last one: 3 ticks.
//   N cycle      a non-sequential memory cycle: 6 ticks.
//   PAL clock    the clock of the board's logic chips: 3 ticks.
//   wait         PAL clocks a slower device adds to its cycle (time.rom_wait, time.tube_wait).
//   refresh      every time.refresh_period ticks the RAM asks for a refresh, which stops the ARM
//                for time.refresh_cost ticks.
//   block break  RAM works in blocks of 32 words; a sequential cycle that crosses into a new
//                block costs N, not S (the block break, below).
// The switches and their defaults are in AesOptions.hpp.
//
// For example, an LDR that reads a word from ROM: its data cycle is an N cycle (6 ticks) plus the
// ROM's wait (8 PAL clocks of 3 ticks by default, 24), so 30 ticks; and if a refresh is due, its
// cost on top.

#include "AesTiming.hpp"

// The cycle times in ticks: S, N, the PAL clock the waits are counted in, and one host cycle
// (the BBC's 2 MHz).
const int kS = 3, kN = 6;
const int kPalClock = 3;
const int kHostCycle = 10;
const uint32_t kBlockWordBits = 0x7C;  // Address bits A2-A6: the word's place in its block.

namespace {

// Whether a cycle went to RAM, the only place with S cycles and block breaks.
bool is_ram(AesTiming::Place place) {
    return place == AesTiming::Place::Ram;
}

}  // namespace

// The clock starts at 0, with the first refresh request one period away.
AesTiming::AesTiming(const AesOptions& options)
    : opt_(options), next_refresh_(options.time_refresh_period) {}

// Adds one cycle's cost to the clock, then runs a refresh if one is due and the cycle ended at a
// point where one may start. The ARM is stopped during a refresh, so its cost is simply added.
// Requests come at a steady beat, so a refresh that starts late does not delay the next request:
// next_refresh_ moves on by whole periods past the present.
void AesTiming::pass(int cost, bool refresh_can_start) {
    ticks_ += cost;
    if (refresh_can_start && ticks_ >= next_refresh_) {
        ticks_ += opt_.time_refresh_cost;
        while (next_refresh_ <= ticks_) next_refresh_ += opt_.time_refresh_period;
        under_internal_ = false;
    }
}

// Costs one memory cycle, from whether it is sequential, which device it reached (`place`, as
// AesMemory decides it) and its address, which the block break needs.
void AesTiming::memory_cycle(bool seq, Place place, uint32_t addr) {
    const bool ram = is_ram(place);
    // The block break: a sequential cycle breaks when the cycle before it, memory or internal, was
    // at a block's last word, and a refresh may start at the same point. IC9's equations read
    // literally (INF from DOC, HW 5.1.4); decided by the real AES, tests 13, 17 and 22
    // (docs/arm1-and-aes.md, 1.3; was time.block_break).
    const bool at_point = seq && (last_addr_ & kBlockWordBits) == kBlockWordBits;
    const bool breaks = at_point;
    // Kept for the next cycle's block-break test.
    last_addr_ = addr;

    // Only a sequential RAM cycle that does not break costs S; everything else, ROM, Tube and
    // empty addresses included, costs N.
    int cost = (ram && seq && !breaks) ? kS : kN;
    // The ROM and the Tube add their waits, in PAL clocks.
    if (place == Place::Rom) cost += opt_.time_rom_wait * kPalClock;
    if (place == Place::Tube) cost += opt_.time_tube_wait * kPalClock;
    // A refresh that became due during the internal cycle after a load into R15 started under it
    // (PHIEN has no /RFADD term, INF from DOC, HW 5.1.4), so before a non-sequential cycle its
    // first PAL clock is already paid: it nets 3 ticks less. Decided by the real AES, test 23's
    // TRAP loop and test 32 (docs/arm1-and-aes.md, 1.3 and B13; was time.refresh_internal).
    const bool started_under = under_internal_ && !seq;
    under_internal_ = false;
    if (started_under) {
        ticks_ += cost + (opt_.time_refresh_cost > kPalClock ? opt_.time_refresh_cost - kPalClock : 0);
        while (next_refresh_ <= ticks_) next_refresh_ += opt_.time_refresh_period;
    } else {
        // Outside RAM, or on a non-sequential cycle, a refresh may always start; on a sequential
        // RAM cycle only at the block break's point.
        pass(cost, !ram || !seq || at_point);
    }
    // A Tube cycle does not wait for the host's 2 MHz edge. Decided by the real AES, test 3's
    // Tube loop (docs/arm1-and-aes.md, 1.3 and B15; was time.tube_sync).
}

// Costs one internal cycle, which uses no memory: the same as an S cycle. It counts as
// sequential, so in RAM it holds back a refresh unless its address is a block's last word; in
// ROM or the Tube a refresh may start at once. `load_pc`: the internal cycle after the data of a
// load into R15, under which a refresh may start (memory_cycle).
void AesTiming::internal_cycle(Place place, uint32_t addr, bool load_pc) {
    const bool block_end = (addr & kBlockWordBits) == kBlockWordBits;
    last_addr_ = addr;
    const bool can_start = !is_ram(place) || block_end;
    pass(kS, can_start);
    // Held back in RAM after the data of a load into R15: it has in fact started, and the jump's
    // fetch nets it 6 (memory_cycle). The real AES showed this case: test 23's TRAP enters by
    // LDR PC at &04. The documents allow it under any internal cycle before a non-sequential
    // fetch (INF from DOC, HW 5.1.4), but the board rules that out: its register-shift loops (test
    // 2's and test 20's would read 150, not 152) and test 32's register-shifted jump
    // (1048, not 1032). After any other internal cycle the refresh is held; a load into another
    // register was not timed alone on the board (UNK).
    if (load_pc && !can_start && ticks_ >= next_refresh_) under_internal_ = true;
}
