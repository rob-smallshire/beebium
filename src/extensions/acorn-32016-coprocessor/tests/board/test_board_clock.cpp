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

// The clock setting: 6 MHz as most boards were sold, 8 MHz as a few were, and 10 MHz as some owners
// have upgraded theirs. What the board does with it: the Tube access penalty, which is a time in
// nanoseconds and so more CPU clocks on a faster board. The core's instruction timings are in CPU
// clocks and do not change; the clock ratio itself is Tube32016's (tests/machine).

#include "BoardTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using ns32k::BusStatus;

TEST_CASE("The clock setting takes 6, 8 and 10 MHz and nothing else", "[options][clock]") {
    Options options;
    CHECK(options.clock_mhz == 6);  // the default: the board as most were sold.
    for (const auto& [text, mhz] : {std::pair{"6", 6}, std::pair{"8", 8}, std::pair{"10", 10}}) {
        INFO("clock " << text);
        Options target;
        REQUIRE(set_option(target, "clock", text));
        CHECK(target.clock_mhz == mhz);
    }
    for (const char* refused : {"", "4", "7", "12", "6.0", "6 MHz", "6000000", "-6"}) {
        INFO("clock '" << refused << "'");
        Options target;
        CHECK_FALSE(set_option(target, "clock", refused));
        CHECK(target.clock_mhz == 6);  // a refused value leaves the default.
    }
}

TEST_CASE("The Tube access penalty is a time, so a faster clock costs more clocks", "[options][clock][tube]") {
    // 150 ns, rounded up to whole clocks: 1 clock at 6 MHz (167 ns), as measured; 2 at 8 (125 ns) and
    // at 10 (100 ns), inferred.
    const auto [mhz, clocks] = GENERATE(table<int, int>({{6, 1}, {8, 2}, {10, 2}}));
    INFO(mhz << " MHz");
    Options options;
    options.clock_mhz = mhz;
    CHECK(options.tube_access_clocks() == clocks);

    FakeTube tube;
    Board board(options, tube);
    clear_boot_latch(board);
    CHECK(board.traits(0xFFFFF0, BusStatus::Data, false).extra_clocks == clocks);
    // RAM and ROM cycles stay free at every clock: no wait state is inserted [G].
    CHECK(board.traits(0x000000, BusStatus::Data, false).extra_clocks == 0);
    CHECK(board.traits(0xF00000, BusStatus::Data, false).extra_clocks == 0);
}

TEST_CASE("The Tube penalty rounds up and turns off", "[options][clock][tube]") {
    Options options;
    options.clock_mhz = 6;
    options.tube_access_ns = 166;  // within one 6 MHz clock (166.7 ns): one.
    CHECK(options.tube_access_clocks() == 1);
    options.tube_access_ns = 167;  // just over: two.
    CHECK(options.tube_access_clocks() == 2);
    options.tube_access_ns = 1;
    CHECK(options.tube_access_clocks() == 1);
    options.tube_access_ns = 0;
    CHECK(options.tube_access_clocks() == 0);
    options.clock_mhz = 10;
    CHECK(options.tube_access_clocks() == 0);
}

TEST_CASE("The board's other behaviour does not depend on the clock", "[options][clock]") {
    // Decoding, RAM and the boot latch are the same at every clock: only timing moves.
    const int mhz = GENERATE(6, 8, 10);
    INFO(mhz << " MHz");
    Options options;
    options.clock_mhz = mhz;
    FakeTube tube;
    Board board(options, tube);
    CHECK(board.booting());
    clear_boot_latch(board);
    CHECK(board.decode(0x000000, BusStatus::Data, false).device == Board::Device::Ram);
    CHECK(board.decode(0xF00000, BusStatus::Data, false).device == Board::Device::Rom);
    CHECK(board.decode(0xFFFFF0, BusStatus::Data, false).device == Board::Device::Tube);
    board.write(write_cycle(0x1234), 0x5A);
    CHECK(board.peek(0x1234) == 0x5A);
}
