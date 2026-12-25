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

// The Workstation board's decoding, row by row from docs/discussion/acw-32016-board.md section a,
// the boot overlay, and the acknowledge cycles that select the Tube (section e).

#include "AcwTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <span>
#include <string>

using Device = AcwBoard::Device;
using ns32k::BusStatus;

namespace {
const char* device_name(Device d) {
    switch (d) {
        case Device::Ram: return "RAM";
        case Device::EmptyBank: return "empty bank";
        case Device::Rom: return "ROM";
        case Device::Config: return "links";
        case Device::Tube: return "Tube";
        case Device::None: return "nothing";
    }
    return "?";
}
}  // namespace

TEST_CASE("After booting each address selects the device the analysis tables", "[acw][decode]") {
    FakeTube tube;
    AcwOptions options;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    struct Row {
        uint32_t address;
        Device device;
        uint32_t offset;
    };
    const Row rows[] = {
        {0x000000, Device::Ram, 0x000000},
        {0x07FFFF, Device::Ram, 0x07FFFF},   // the end of bank 0.
        {0x080000, Device::Ram, 0x080000},   // bank 1, chosen by A19.
        {0x200000, Device::Ram, 0x200000},   // bank 4, A21.
        {0x3FFFFF, Device::Ram, 0x3FFFFF},   // the last byte of 4 MB.
        {0x400000, Device::None, 0},         // no RAM repeat above 4 MB.
        {0x7FFFFF, Device::None, 0},
        {0x800000, Device::None, 0},         // no devices repeat below the top megabyte.
        {0xEFFFFF, Device::None, 0},
        {0xF00000, Device::Rom, 0x0000},
        {0xF07FFF, Device::Rom, 0x7FFF},
        {0xF08000, Device::Rom, 0x0000},     // the 32 KB image repeating within its 64 KB.
        {0xF80000, Device::Rom, 0x0000},     // A19 not decoded: the ROM again.
        {0xF10000, Device::Config, 0},
        {0xF90000, Device::Config, 0},       // where software reads the links (p93).
        {0xF20000, Device::None, 0},         // Y2 to Y6, marked NC.
        {0xF30000, Device::None, 0},
        {0xF40000, Device::None, 0},
        {0xF50000, Device::None, 0},
        {0xF60000, Device::None, 0},
        {0xFE0000, Device::None, 0},
        {0xF70000, Device::Tube, 0},         // A19 not decoded: the Tube at F70000 too.
        {0xFFFFF0, Device::Tube, 0},
        {0xFFFFF2, Device::Tube, 1},
        {0xFFFFFE, Device::Tube, 7},
        {0xFF0010, Device::Tube, 0},         // A1 to A3 only: sixteen bytes repeating.
    };
    for (const Row& row : rows) {
        INFO("address " << std::hex << row.address);
        const auto d = board.decode(row.address, BusStatus::Data, false);
        INFO("decoded as " << device_name(d.device));
        CHECK(d.device == row.device);
        if (d.device == row.device && (row.device == Device::Ram || row.device == Device::Rom || row.device == Device::Tube)) {
            CHECK(d.offset == row.offset);
        }
    }
    // The links answer reads only.
    CHECK(board.decode(0xF90000, BusStatus::Data, true).device == Device::None);
}

TEST_CASE("While booting the ROM answers at every address", "[acw][decode][boot]") {
    FakeTube tube;
    AcwOptions options;
    AcwBoard board(options, tube);
    std::vector<uint8_t> rom(Ns32016Board::kRomBytes, 0);
    rom[0x0000] = 0xA5;
    rom[0x3456] = 0x5A;
    rom[0x7FF0] = 0x3C;
    board.set_rom(rom);
    board.poke_ram(0, 0x11);
    REQUIRE(board.booting());
    // Unlike the co-processor, where the overlay needs A19 low, here no address line takes part.
    for (uint32_t address : {0x000000u, 0x123456u, 0x400000u, 0x880000u, 0xF90000u, 0xFFFFF0u}) {
        INFO("address " << std::hex << address);
        CHECK(board.decode(address, BusStatus::Data, false).device == Device::Rom);
    }
    CHECK(board.peek(0x000000) == 0xA5);
    CHECK(board.peek(0x123456) == 0x5A);  // repeating every 32 KB.
    CHECK(board.peek(0xFFFFF0) == 0x3C);  // the Tube's place, high up, is ROM too.
    std::array<uint8_t, 1> byte{};
    board.fetch(0x883456, std::span<uint8_t>(byte));
    CHECK(byte[0] == 0x5A);  // the overlay applies to fetches.
    CHECK(tube.reads.empty());

    // The first write clears it; RAM shows through again.
    clear_boot_latch(board);
    CHECK_FALSE(board.booting());
    CHECK(board.peek(0x000000) == 0x11);
    CHECK(board.decode(0x123456, BusStatus::Data, false).device == Device::Ram);
}

TEST_CASE("The acknowledge cycles select the Tube and read register 1's status", "[acw][decode][interrupts]") {
    // No ST3 in the Tube's decoding (section e): the core's acknowledge cycle at FFFF00 and RETI's
    // end-of-interrupt cycle at FFFE00 are Tube cycles, and A1 to A3 being zero, both read the
    // register numbered 0, register 1's status.
    FakeTube tube;
    tube.value[0] = 0x4F;  // a status byte with P clear: under F0, so no cascaded path.
    AcwOptions options;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    for (const auto& [address, status] : {std::pair{0xFFFF00u, BusStatus::InterruptAcknowledge},
                                          std::pair{0xFFFE00u, BusStatus::EndOfInterrupt}}) {
        INFO("address " << std::hex << address);
        const auto d = board.decode(address, status, false);
        CHECK(d.device == Device::Tube);
        CHECK(d.offset == 0);
        CHECK(board.traits(address, status, false).is_time_ordered);
        tube.reads.clear();
        CHECK(board.read(read_cycle(address, 1, status)) == 0x4F);
        CHECK(tube.reads == std::vector<int>{0});
    }
}

TEST_CASE("Tube cycles are time-ordered and cost the penalty; others are free", "[acw][decode][timing]") {
    FakeTube tube;
    AcwOptions options;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    const auto t = board.traits(0xFFFFF0, BusStatus::Data, false);
    CHECK(t.is_time_ordered);
    CHECK(t.extra_clocks == 2);  // 150 ns at 10 MHz, rounded up.
    CHECK_FALSE(board.traits(0x000000, BusStatus::Data, false).is_time_ordered);
    CHECK(board.traits(0x000000, BusStatus::Data, false).extra_clocks == 0);
    CHECK(board.traits(0xF00000, BusStatus::Data, false).extra_clocks == 0);
}

TEST_CASE("The Tube window drives the low lane only", "[acw][tube]") {
    FakeTube tube;
    tube.value[1] = 0x42;
    AcwOptions options;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    CHECK(board.read(read_cycle(0xFFFFF2)) == 0x42);
    CHECK(board.read(read_cycle(0xFFFFF3)) == 0xFF);  // odd: strobed, but the high lane is read.
    CHECK(board.read(read_cycle(0xFFFFF2, 2)) == 0xFF42);
    CHECK(tube.reads == std::vector<int>{1, 1, 1});
    board.write(write_cycle(0xFFFFF4), 0x99);
    CHECK(tube.writes == std::vector<std::pair<int, uint8_t>>{{2, 0x99}});
    CHECK(board.peek(0xFFFFF2) == 0x42);
    CHECK(tube.reads.size() == 3);  // peek strobes nothing.
}
