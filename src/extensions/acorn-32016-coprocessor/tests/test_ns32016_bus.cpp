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


// The wait states on the ROM, as ns32k-probe's tests/test_revisions.py has them for its bus.py, and then
// on the core: a reset starts the board booting, when the ROM answers at every low address, and the
// first write ends it.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Bus.hpp"
#include "Machine.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

BoardTiming rom_waiting(int wait) {
    BoardTiming board;
    board.rom_wait = wait;
    return board;
}

// How long `count` NOPs take, from a reset or from construction, at address 0.
Clock nops(int wait, bool reset, int count) {
    TestMemory memory;
    memory.background = [](uint32_t) { return uint8_t{0xA2}; };         // NOP
    Cpu cpu(memory, rom_waiting(wait));
    if (reset) cpu.reset();
    const Clock start = cpu.clock();
    for (int k = 0; k < count; ++k) REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed);
    return cpu.clock() - start;
}

}  // namespace

TEST_CASE("The ROM is decoded as on Acorn's board", "[bus]") {
    CHECK(is_rom(0xF00000, false));
    CHECK(is_rom(0xF7FFFF, false));
    CHECK(is_rom(0x800000, false));
    CHECK_FALSE(is_rom(0xF90000, false));       // the links
    CHECK_FALSE(is_rom(0xFFFFF0, false));       // the Tube
    CHECK_FALSE(is_rom(0x001000, false));
    CHECK(is_rom(0x001000, true));
    CHECK_FALSE(is_rom(0x080000, true));
}

TEST_CASE("A ROM wait lengthens only the cycles on the ROM", "[bus]") {
    const int wait = GENERATE(0, 1, 2);
    Bus bus(rom_waiting(wait), 0x2000);
    bus.prefetch();
    CHECK(bus.data_cycle(0xF00000) == 0);
    CHECK(bus.free() == 4 + wait);
    for (const uint32_t address : {0x3000u, 0xF90000u}) {       // RAM, and the links
        INFO(std::hex << address);
        bus.prefetch();
        const Clock start = bus.data_cycle(address);
        CHECK(bus.free() - start == 4);
    }
}

TEST_CASE("Fetches from the ROM wait too", "[bus]") {
    Bus bus(rom_waiting(1), 0xF00000);
    bus.take(2);
    CHECK(bus.time() == 5);
}

TEST_CASE("While booting the ROM answers at 0, until a write", "[bus]") {
    Bus bus(rom_waiting(1), 0, true);
    CHECK(bus.booting());
    bus.prefetch();
    bus.data_cycle(0x100);
    CHECK(bus.free() == 5);
    bus.data_cycle(0x200, true);
    CHECK_FALSE(bus.booting());
    const Clock start = bus.data_cycle(0x100);
    CHECK(bus.free() - start == 4);
}

TEST_CASE("Acorn's boards have no ROM wait unless it is asked for", "[bus]") {
    STATIC_REQUIRE(kAcorn32016Board.rom_wait == 0);
    STATIC_REQUIRE(kIdealBoard.rom_wait == 0);
}

TEST_CASE("After a reset the core's fetches at 0 wait as the ROM's do", "[bus][core]") {
    CHECK(nops(1, true, 16) > nops(0, true, 16));
    CHECK(nops(2, true, 16) > nops(1, true, 16));
}

// A test that places a program in RAM constructs the core and sets the PC; it is not booting.
TEST_CASE("A core that was not reset is not booting", "[bus][core]") {
    CHECK(nops(1, false, 16) == nops(0, false, 16));
}

TEST_CASE("The core's first write ends booting", "[bus][core]") {
    const auto run = [](int wait) {
        TestMemory memory;
        memory.background = [](uint32_t) { return uint8_t{0xA2}; };     // NOP
        memory.load(0, std::array<uint8_t, 4>{0x54, 0x05, 0x90, 0x00});  // MOVB R0, @0x1000
        Cpu cpu(memory, rom_waiting(wait));
        cpu.reset();
        for (int k = 0; k < 4; ++k) REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed);
        const Clock start = cpu.clock();
        for (int k = 0; k < 16; ++k) REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed);
        return cpu.clock() - start;
    };
    CHECK(run(1) == run(0));
}

TEST_CASE("A data cycle on the ROM ends its strobe later by the wait", "[bus][core]") {
    const auto strobe = [](int wait) {
        TestMemory memory;
        std::vector<TestMemory::Cycle> log;
        memory.log = &log;
        memory.load(0x1000, std::array<uint8_t, 6>{0x14, 0xA8, 0xC0, 0xF0, 0x00, 0x00});  // MOVB @0xF00000, R0
        Cpu cpu(memory, rom_waiting(wait));
        cpu.set(Register::PC, 0x1000);
        REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed);
        REQUIRE(log.size() == 1);
        return log[0].bus.clock;
    };
    CHECK(strobe(1) == strobe(0) + 1);
    CHECK(strobe(2) == strobe(0) + 2);
}
