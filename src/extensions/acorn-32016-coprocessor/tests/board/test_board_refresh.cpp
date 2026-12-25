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

// DRAM refresh. The counter and the hold rule of the research analysis of the board, section 4, live in the
// core's ns32k::Bus, parameterised by BoardTiming (kAcorn32016Board = {64, 0}); the board only
// names those parameters. The board constant is checked here now; the dynamic rule is tested
// against ns32k::Bus once its implementation lands (phase 2, the core developer's), and is tagged
// pending until then (the core's interface header is present but has no .cpp yet, so a Bus cannot
// be built in this suite). The section-4 cases are written below as the data that test will use.

#include "ns32k/Bus.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("The board's refresh timing is the Acorn board's", "[refresh]") {
    // LK7 at B, as drawn: the counter asks for a refresh after 64 counts (not 128: the divide ratio
    // is 128 but it first goes high after 64), and there are no wait states [M, T].
    STATIC_REQUIRE(ns32k::kAcorn32016Board.refresh_count == 64);
    STATIC_REQUIRE(ns32k::kAcorn32016Board.bus_extra == 0);
}

// The section-4 hold rule, as a table of the quantities the phase-2 test will drive through
// ns32k::Bus. `start` is when a bus cycle wants to begin, `due` when the next refresh is due; the
// rule produces the cycle's held start, the restart (when the counter may count again) and the new
// due. A cycle's T2 is at start + 1 and its T4 at start + 3 (4-clock cycle).
//
//   while due <= start:
//       if the last cycle's T2 or T3 covers due:  due = that cycle's T4; continue
//       if start < due + 4:  start = due + 4;  restart = start + 1      # held
//       else:                restart = min(due + 8, start + 1)          # it happened in idle time
//       due = restart + 64
//
struct RefreshCase {
    ns32k::Clock start;       // when the bus cycle wants to begin
    ns32k::Clock due;         // when the refresh is due
    ns32k::Clock held_start;  // the cycle's start after any hold
    ns32k::Clock restart;     // when the counter may count again
    ns32k::Clock new_due;     // the next time a refresh is due
};

// A few representative rows from section 4, kept here so the phase-2 ns32k::Bus test is seeded.
static constexpr RefreshCase kSection4Cases[] = {
    // The refresh is not yet due: the cycle runs unheld and due is unchanged.
    {100, 200, 100, 100, 200},
    // The refresh is due before the cycle and the cycle is held to due + 4; the counter restarts a
    // clock later and the next refresh is 64 counts on.
    {200, 150, 154, 155, 219},
    // The refresh fell in idle time before the cycle: no hold, the counter restarted at due + 8.
    {200, 150, 200, 158, 222},
};

TEST_CASE("The section-4 refresh cases are tested against ns32k::Bus in phase 2", "[refresh][.pending]") {
    // Pending: ns32k::Bus has only its interface header in this tree; its implementation (and the
    // refresh counter it owns) lands with the core developer's phase 2, when this becomes a
    // data-driven check that drives each row through Bus::data_cycle and reads Bus::free().
    STATIC_REQUIRE(sizeof(kSection4Cases) / sizeof(kSection4Cases[0]) == 3);
    SUCCEED("refresh dynamics deferred to phase 2, driven through ns32k::Bus");
}
