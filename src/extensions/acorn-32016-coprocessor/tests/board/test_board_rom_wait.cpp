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

// The rom_wait setting: LK3's wait states on the ROM, none by default, as on the measured 6 MHz board;
// a 10 MHz board has LK3 at PW1, one.

#include "BoardTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("The ROM wait takes 0, 1 and 2 and nothing else", "[options][rom_wait]") {
    Options options;
    CHECK(options.rom_wait == 0);
    for (const auto& [text, wait] : {std::pair{"0", 0}, std::pair{"1", 1}, std::pair{"2", 2}}) {
        INFO("rom_wait " << text);
        Options target;
        REQUIRE(set_option(target, "rom_wait", text));
        CHECK(target.rom_wait == wait);
    }
    for (const char* refused : {"", "3", "-1", "PW1", "one"}) {
        INFO("rom_wait '" << refused << "'");
        Options target;
        CHECK_FALSE(set_option(target, "rom_wait", refused));
        CHECK(target.rom_wait == 0);
    }
}

TEST_CASE("The board's profile carries the ROM wait to the core's bus", "[options][rom_wait]") {
    for (const int wait : {0, 1, 2}) {
        Options options;
        options.rom_wait = wait;
        FakeTube tube;
        const Board board(options, tube);
        const ns32k::BoardTiming timing = board.profile().timing;
        CHECK(timing.rom_wait == wait);
        CHECK(timing.refresh_count == ns32k::kAcorn32016Board.refresh_count);
        CHECK(timing.bus_extra == ns32k::kAcorn32016Board.bus_extra);
    }
}
