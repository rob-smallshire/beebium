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

// The address-decoding equations of design 3.3, the device repeats, the configuration links, the
// Tube window and the interrupt-acknowledge rule.

#include "BoardTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>

using Device = Board::Device;
using ns32k::BusStatus;

namespace {
// Decode after booting (RAM visible), as the machine spends almost all its life.
Device device_at(Board& board, uint32_t address, BusStatus status = BusStatus::Data,
                 bool is_write = false) {
    return board.decode(address, status, is_write).device;
}
}  // namespace

TEST_CASE("Decode selects each device at its documented address", "[decode]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);  // RAM is off while booting; the table below is the running machine.

    // (address, read status, write status) -> device, from the research analysis of the board, section 2.
    CHECK(device_at(board, 0x000000) == Device::Ram);      // RAM from 0.
    CHECK(device_at(board, 0x0FFFFF) == Device::Ram);      // the top of 1 MB of RAM.
    CHECK(device_at(board, 0xF00000) == Device::Rom);      // ROM at F00000 (A23, not A19).
    CHECK(device_at(board, 0xF7FFFF) == Device::Rom);      // the top of the ROM area.
    CHECK(device_at(board, 0xF90000) == Device::Config);   // the links, on a read.
    CHECK(device_at(board, 0xFFFFF0) == Device::Tube);     // the Tube's first register.
    CHECK(device_at(board, 0xFFFFFE) == Device::Tube);     // the Tube's last register.
}

TEST_CASE("The configuration links answer reads only", "[decode]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    // CONFIG = A23 and A19 and not A18 and read: a write to the links decodes to nothing, which is
    // how Pandora's boot write (MOVQB 0, @H'F90000) is ignored by them.
    CHECK(board.decode(0xF90000, BusStatus::Data, /*is_write=*/false).device == Device::Config);
    CHECK(board.decode(0xF90000, BusStatus::Data, /*is_write=*/true).device == Device::None);
}

TEST_CASE("A20 to A22 are ignored, so the devices repeat", "[decode][repeats]") {
    FakeTube tube;
    Options options;  // 1 MB.
    Board board(options, tube);
    clear_boot_latch(board);

    SECTION("RAM repeats eight times through the bottom 8 MB") {
        // A20 ignored: 0x100000 aliases 0; A22 ignored: 0x700000 aliases 0 as well.
        CHECK(board.decode(0x100000, BusStatus::Data, false).offset ==
              board.decode(0x000000, BusStatus::Data, false).offset);
        CHECK(board.decode(0x700000, BusStatus::Data, false).offset ==
              board.decode(0x000000, BusStatus::Data, false).offset);
        CHECK(device_at(board, 0x700000) == Device::Ram);
    }
    SECTION("the top megabyte repeats from 0x800000 up") {
        // The Tube answers at 0x8FFFF0 as well as 0xFFFFF0 (A23 set, A20 to A22 ignored).
        CHECK(device_at(board, 0x8FFFF0) == Device::Tube);
        CHECK(device_at(board, 0xF00000) == Device::Rom);
        CHECK(device_at(board, 0x800000) == Device::Rom);
    }
    SECTION("the Tube's 16 bytes repeat through its 256 KB") {
        // The Tube decodes A1 to A3 only, so register 0 is reached at FFFFF0 and FFFF00 and FC0000.
        CHECK(board.decode(0xFFFFF0, BusStatus::Data, false).offset == 0);
        CHECK(board.decode(0xFFFF00, BusStatus::Data, false).offset == 0);
        CHECK(board.decode(0xFC0000, BusStatus::Data, false).offset == 0);
        CHECK(device_at(board, 0xFC0000) == Device::Tube);
    }
}

TEST_CASE("Each Tube register is selected by A1 to A3", "[decode][tube]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    for (uint32_t reg = 0; reg < 8; ++reg) {
        const uint32_t address = 0xFFFFF0 + reg * 2;  // registers at even addresses.
        CHECK(board.decode(address, BusStatus::Data, false).device == Device::Tube);
        CHECK(board.decode(address, BusStatus::Data, false).offset == reg);
    }
}

TEST_CASE("The interrupt-acknowledge cycles never select the Tube", "[decode][tube]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    // The CPU acknowledges an interrupt by reading FFFF00, and ends one (RETI) at FFFF00 too; both
    // addresses are inside the Tube's area, but their bus status has ST3 low, so the Tube is not
    // selected [T]. A plain data read of the same address would reach register 0.
    CHECK(device_at(board, 0xFFFF00, BusStatus::Data) == Device::Tube);
    CHECK(device_at(board, 0xFFFF00, BusStatus::InterruptAcknowledge) == Device::None);
    CHECK(device_at(board, 0xFFFF00, BusStatus::EndOfInterrupt) == Device::None);
}

TEST_CASE("A Tube cycle is time-ordered and costs the access penalty", "[decode][tube][timing]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);

    SECTION("a Tube data cycle is time-ordered with the penalty") {
        const auto traits = board.traits(0xFFFFF0, BusStatus::Data, false);
        CHECK(traits.is_time_ordered);
        CHECK(traits.extra_clocks == 1);  // the default tube.access_ns at the default 6 MHz.
    }
    SECTION("RAM and ROM cycles are free and not time-ordered") {
        CHECK_FALSE(board.traits(0x000000, BusStatus::Data, false).is_time_ordered);
        CHECK(board.traits(0x000000, BusStatus::Data, false).extra_clocks == 0);
        CHECK_FALSE(board.traits(0xF00000, BusStatus::Data, false).is_time_ordered);
    }
    SECTION("an acknowledge cycle in the Tube's area is neither") {
        const auto traits = board.traits(0xFFFF00, BusStatus::InterruptAcknowledge, false);
        CHECK_FALSE(traits.is_time_ordered);
        CHECK(traits.extra_clocks == 0);
    }
    SECTION("the penalty turns off") {
        Options off = options;
        off.tube_access_ns = 0;
        Board plain(off, tube);
        clear_boot_latch(plain);
        CHECK(plain.traits(0xFFFFF0, BusStatus::Data, false).extra_clocks == 0);
        CHECK(plain.traits(0xFFFFF0, BusStatus::Data, false).is_time_ordered);  // still ordered.
    }
}
