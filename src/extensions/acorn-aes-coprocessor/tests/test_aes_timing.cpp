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
// test_aes_timing.cpp, tests the board timing
// version 2.3.1, 9 December 2026.

// Time in crystal ticks: 50 ns each. Refresh is moved out of the way in most tests
// so that one cost is seen at a time.

#include "../AesTiming.hpp"
#include "ArmTest.hpp"

using M = AesOptions;
using Place = AesTiming::Place;

static AesOptions no_refresh() {
    AesOptions o;
    o.time_refresh_cost = 0;
    return o;
}

TEST(time_s_n_internal, "S 3 ticks, N 6, internal as S (DOC, SW p.33; SW p.32; 20 MHz, USER)") {
    AesOptions o = no_refresh();
    AesTiming t(o);
    t.memory_cycle(true, Place::Ram, 0x1004);
    CHECK_EQ(t.ticks(), 3);
    t.memory_cycle(false, Place::Ram, 0x1008);
    CHECK_EQ(t.ticks(), 9);
    t.internal_cycle(Place::Ram, 0x100C);
    CHECK_EQ(t.ticks(), 12);
}

TEST(time_rom_wait, "time.rom_wait: 8 PAL clocks of 3 ticks on an N cycle, sequential or not (INF from DOC, HW 5.1.4: no S path outside RAM; N+8 is a guess)") {
    AesOptions o = no_refresh();
    AesTiming t(o);
    t.memory_cycle(true, Place::Rom, 0x3000004);
    CHECK_EQ(t.ticks(), 6 + 24);
    o.time_rom_wait = 10;
    AesTiming u(o);
    u.memory_cycle(false, Place::Rom, 0x3000004);
    CHECK_EQ(u.ticks(), 6 + 30);
}

TEST(time_tube_wait, "time.tube_wait: 2 PAL clocks on an N cycle, sequential or not (INF, docs/arm1-and-aes.md, B15; INF from DOC, HW 5.1.4)") {
    AesOptions o = no_refresh();
    AesTiming t(o);
    t.memory_cycle(false, Place::Tube, 0x1000000);
    CHECK_EQ(t.ticks(), 6 + 6);
    t.memory_cycle(true, Place::Tube, 0x1000004);
    CHECK_EQ(t.ticks(), 2 * (6 + 6));
}

TEST(time_tube_sync, "A Tube cycle does not wait for the host's 2 MHz edge (INF, HW 5.3; the real AES, test 3's Tube loop; a switch until 3 Dec 2026)") {
    AesOptions d = no_refresh();
    AesTiming plain(d);
    plain.memory_cycle(false, Place::Ram, 0x1000);
    plain.memory_cycle(false, Place::Tube, 0x1000000);
    CHECK_EQ(plain.ticks(), 18);
}

TEST(time_nothing_no_wait, "Region 10, latch clear: no wait (INF, IC18 'do not wait for RAM' covers A24 low); N even if sequential (INF from DOC, HW 5.1.4)") {
    AesOptions o = no_refresh();
    AesTiming t(o);
    t.memory_cycle(false, Place::Nothing, 0x2000000);
    CHECK_EQ(t.ticks(), 6);
    t.memory_cycle(true, Place::Nothing, 0x2000004);
    CHECK_EQ(t.ticks(), 12);
}

TEST(time_block_break, "time.block_break: a sequential RAM cycle crossing a 32-word block costs as N (INF from DOC, IC9)") {
    AesOptions o = no_refresh();
    AesTiming t(o);
    t.memory_cycle(true, Place::Ram, 0x107C);
    CHECK_EQ(t.ticks(), 3);
    t.memory_cycle(true, Place::Ram, 0x1080);
    CHECK_EQ(t.ticks(), 9);
}

TEST(time_block_break_after_last_word, "Block break: a sequential RAM cycle is slow when the cycle before it, memory or internal, was at a block's last word (INF from DOC, IC9, HW 5.1.4; the real AES, test 17 EARLY and XLDR)") {
    AesOptions o = no_refresh();
    // EARLY: an internal cycle at X-4 (its address is the next fetch's), then the fetches of
    // X-4 and X: both slow.
    AesTiming early(o);
    early.internal_cycle(Place::Ram, 0x107C);
    early.memory_cycle(true, Place::Ram, 0x107C);
    early.memory_cycle(true, Place::Ram, 0x1080);
    CHECK_EQ(early.ticks(), 3 + 6 + 6);
    // XLDR: a data cycle elsewhere, an internal cycle at X, then the fetch of X: fast.
    AesTiming xldr(o);
    xldr.memory_cycle(false, Place::Ram, 0x1700);
    xldr.internal_cycle(Place::Ram, 0x1080);
    xldr.memory_cycle(true, Place::Ram, 0x1080);
    CHECK_EQ(xldr.ticks(), 6 + 3 + 3);
}

TEST(time_block_is_32_words, "Block break: a 16-word boundary is not a block end (INF from DOC, IC9: A2-A6)") {
    AesOptions o = no_refresh();
    AesTiming t(o);
    t.memory_cycle(true, Place::Ram, 0x103C);
    t.memory_cycle(true, Place::Ram, 0x1040);
    CHECK_EQ(t.ticks(), 3 + 3);
}

TEST(time_refresh_cost, "time.refresh_period 192 ticks, time.refresh_cost 9: taken on the next non-sequential cycle (INF, docs/arm1-and-aes.md, B13; INF from DOC, HW p.36; DOC, HW IC9)") {
    AesOptions o;
    AesTiming t(o);
    for (int i = 0; i < 64; i++) t.memory_cycle(true, Place::Ram, 0x1004);
    CHECK_EQ(t.ticks(), 192);
    t.memory_cycle(false, Place::Ram, 0x1008);
    CHECK_EQ(t.ticks(), 192 + 6 + 9);
    t.memory_cycle(false, Place::Ram, 0x100C);
    CHECK_EQ(t.ticks(), 192 + 6 + 9 + 6);
}

TEST(time_refresh_cost_default, "time.refresh_cost: 5 clocks CAS to CAS through a refresh, 3 more than N, so 9 ticks (INF from DOC, HW p.36)") {
    AesOptions o;
    CHECK_EQ(o.time_refresh_cost, 9);
}

TEST(time_refresh_waits_in_page, "time.refresh_cost: a pending refresh waits through sequential RAM cycles inside a block, and starts on the cycle after the block's last word, with the break (INF from DOC, HW 5.1.4; docs/arm1-and-aes.md, B14; the block break)") {
    AesOptions o;
    AesTiming t(o);
    for (int i = 0; i < 70; i++) t.memory_cycle(true, Place::Ram, 0x1004);
    CHECK_EQ(t.ticks(), 210);
    t.memory_cycle(true, Place::Ram, 0x107C);
    CHECK_EQ(t.ticks(), 210 + 3);
    t.memory_cycle(true, Place::Ram, 0x1080);
    CHECK_EQ(t.ticks(), 210 + 3 + 6 + 9);
}

TEST(time_refresh_internal, "Refresh: an internal cycle in RAM holds SEQ high (DOC, HW 4.3), so it starts one only with A2-A6 all 1; elsewhere it can (INF from DOC, HW 5.1.4, RFADD)") {
    AesOptions o;
    AesTiming u(o);
    for (int i = 0; i < 70; i++) u.memory_cycle(true, Place::Ram, 0x1004);
    u.internal_cycle(Place::Ram, 0x1008);
    CHECK_EQ(u.ticks(), 210 + 3);
    u.internal_cycle(Place::Ram, 0x107C);
    CHECK_EQ(u.ticks(), 210 + 3 + 3 + 9);
    AesTiming v(o);
    for (int i = 0; i < 70; i++) v.memory_cycle(true, Place::Ram, 0x1004);
    v.internal_cycle(Place::Rom, 0x3000008);
    CHECK_EQ(v.ticks(), 210 + 3 + 9);
}

TEST(time_refresh_internal_six, "A refresh due during the internal cycle after the data of a load into R15 starts under it; before the jump's non-sequential fetch it nets 6 ticks, not 9 (INF from DOC, HW 5.1.4, PHIEN; the real AES, 2 Dec 2026, test 23 TRAP 1032 cs; docs/arm1-and-aes.md, B13)") {
    AesOptions o;
    AesTiming t(o);
    for (int i = 0; i < 70; i++) t.memory_cycle(true, Place::Ram, 0x1004);
    t.internal_cycle(Place::Ram, 0x1008, true);
    CHECK_EQ(t.ticks(), 210 + 3);
    t.memory_cycle(false, Place::Ram, 0x2000);
    CHECK_EQ(t.ticks(), 210 + 3 + 6 + 6);
    // Before a sequential cycle nothing changes: the refresh waits for its usual point, 9 ticks.
    AesTiming u(o);
    for (int i = 0; i < 70; i++) u.memory_cycle(true, Place::Ram, 0x1004);
    u.internal_cycle(Place::Ram, 0x1008, true);
    u.memory_cycle(true, Place::Ram, 0x100C);
    CHECK_EQ(u.ticks(), 210 + 3 + 3);
    u.memory_cycle(false, Place::Ram, 0x2000);
    CHECK_EQ(u.ticks(), 210 + 3 + 3 + 6 + 9);
    // No refresh due: the internal cycle and the N cycle cost as ever.
    AesTiming v(o);
    v.internal_cycle(Place::Ram, 0x1008, true);
    v.memory_cycle(false, Place::Ram, 0x2000);
    CHECK_EQ(v.ticks(), 3 + 6);
}

TEST(time_refresh_internal_not_shift, "Any other internal cycle, a register shift's, holds the refresh back, 9 on the next N cycle, a jump's included (the real AES: test 2's register-shift loop, 15 Nov, and test 20's, 2 Dec 2026, read 152 cs, as 9 always; test 32's register-shifted jump, 3 Dec 2026, 1048 cs; other internal cycles held as before, UNK; was time.refresh_internal)") {
    AesOptions o;
    AesTiming t(o);
    for (int i = 0; i < 70; i++) t.memory_cycle(true, Place::Ram, 0x1004);
    t.internal_cycle(Place::Ram, 0x1008);
    t.memory_cycle(false, Place::Ram, 0x2000);
    CHECK_EQ(t.ticks(), 210 + 3 + 6 + 9);
}

TEST(time_refresh_keeps_beat, "time.refresh_period: a late refresh does not move the next request (INF, docs/arm1-and-aes.md, B13: the counter runs on M8REF)") {
    AesOptions o;
    AesTiming t(o);
    for (int i = 0; i < 70; i++) t.memory_cycle(true, Place::Ram, 0x1004);
    t.memory_cycle(false, Place::Ram, 0x1008);
    CHECK_EQ(t.ticks(), 225);
    for (int i = 0; i < 53; i++) t.memory_cycle(true, Place::Ram, 0x1004);
    CHECK_EQ(t.ticks(), 384);
    t.memory_cycle(false, Place::Ram, 0x1008);
    CHECK_EQ(t.ticks(), 384 + 6 + 9);
}
