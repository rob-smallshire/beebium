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

// The chip revision setting: whose fitted clocks the core takes. K/D, the pair the board was measured
// with, by default; R/E, the pair on a 10 MHz board.

#include "BoardTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>

using ns32k::ChipRevision;

TEST_CASE("The chip revision takes K/D and R/E and nothing else", "[options][revision]") {
    Options options;
    CHECK(options.revision == ChipRevision::KD);
    for (const auto& [text, revision] : {std::pair{"K/D", ChipRevision::KD}, std::pair{"R/E", ChipRevision::RE}}) {
        INFO("chip_revision " << text);
        Options target;
        REQUIRE(set_option(target, "chip_revision", text));
        CHECK(target.revision == revision);
    }
    for (const char* refused : {"", "K", "R", "RE", "r/e", "K/E", "R/D", "Rev R"}) {
        INFO("chip_revision '" << refused << "'");
        Options target;
        CHECK_FALSE(set_option(target, "chip_revision", refused));
        CHECK(target.revision == ChipRevision::KD);
    }
}

TEST_CASE("The board's profile carries the chip revision to the core", "[options][revision]") {
    for (const ChipRevision revision : {ChipRevision::KD, ChipRevision::RE}) {
        Options options;
        options.revision = revision;
        FakeTube tube;
        const Board board(options, tube);
        CHECK(board.profile().cpu.revision == revision);
    }
}
