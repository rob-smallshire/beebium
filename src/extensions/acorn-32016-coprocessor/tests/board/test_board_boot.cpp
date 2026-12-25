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

// The boot latch: the ROM overlay at low addresses after a reset, cleared by the first CPU write.

#include "BoardTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <span>

using Device = Board::Device;
using ns32k::BusStatus;

namespace {
// A ROM whose byte at offset 0 differs from RAM, so the overlay is visible.
std::vector<uint8_t> overlay_rom() {
    std::vector<uint8_t> image(Board::kRomBytes, 0);
    image[0] = 0xA5;      // what the CPU fetches from address 0 while booting.
    image[0x1000] = 0x5A;
    return image;
}
}  // namespace

TEST_CASE("After a reset the ROM appears at address 0", "[boot]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    board.set_rom(overlay_rom());
    board.poke_ram(0, 0x3C);  // what RAM holds at 0, which must stay hidden while booting.

    REQUIRE(board.booting());
    // While booting, a read or fetch at 0 finds the ROM, and RAM is off wherever A19 is low.
    CHECK(board.decode(0x000000, BusStatus::Data, false).device == Device::Rom);
    CHECK(board.peek(0x000000) == 0xA5);

    std::array<uint8_t, 1> byte{};
    board.fetch(0x000000, std::span<uint8_t>(byte));
    CHECK(byte[0] == 0xA5);  // the boot overlay applies to instruction fetches too.

    // The overlay reaches wherever A19 is low, so 0x1000 fetches the ROM's 0x1000 as well.
    board.fetch(0x001000, std::span<uint8_t>(byte));
    CHECK(byte[0] == 0x5A);
}

TEST_CASE("The first CPU write clears the boot latch", "[boot]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    board.set_rom(overlay_rom());
    board.poke_ram(0, 0x3C);

    REQUIRE(board.booting());
    // Pandora's clearing write is MOVQB 0, @H'F90000, aimed at the links (ignored), but any CPU
    // write clears the latch [R].
    board.write(write_cycle(0xF90000), 0x00);
    CHECK_FALSE(board.booting());

    // Now RAM is visible at 0, and the ROM is only at its own addresses.
    CHECK(board.decode(0x000000, BusStatus::Data, false).device == Device::Ram);
    CHECK(board.peek(0x000000) == 0x3C);
    CHECK(board.decode(0xF00000, BusStatus::Data, false).device == Device::Rom);
}

TEST_CASE("RAM is off while booting, so a first write there is not stored", "[boot]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    board.set_rom(overlay_rom());

    REQUIRE(board.booting());
    // A write aimed at RAM during the boot overlay is decoded while RAM is still off, so it is not
    // stored; it does clear the latch. Whether the real board stores such a first write is not
    // known (the research analysis of the board, section 11); Pandora never does one (its first write is to
    // F90000), so nothing depends on it, and the overlay-faithful choice is taken [UNKNOWN]. This
    // test names the undecided case so a later hardware answer can change it in one place.
    board.write(write_cycle(0x000040), 0x7B);
    CHECK_FALSE(board.booting());
    CHECK(board.peek(0x000040) == 0x00);  // nothing stored.
    // A second write, now that booting is over, does store.
    board.write(write_cycle(0x000040), 0x7B);
    CHECK(board.peek(0x000040) == 0x7B);
}

TEST_CASE("A reset sets the boot latch again but keeps RAM", "[boot]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    board.set_rom(overlay_rom());
    clear_boot_latch(board);
    board.write(write_cycle(0x000080), 0x42);
    REQUIRE(board.peek(0x000080) == 0x42);

    board.reset();
    CHECK(board.booting());               // the latch is set once more.
    CHECK(board.peek_ram(0x80) == 0x42);  // DRAM keeps its contents across a reset.
}
