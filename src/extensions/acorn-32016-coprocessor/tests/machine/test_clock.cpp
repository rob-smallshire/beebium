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

// The clock setting as Beebium runs it: the crystal ticks per host cycle and the clock Beebium is
// told, and a program running in step with the host at 6, 8 and 10 MHz. The board's own figures
// per clock are tests/board/test_board_clock.cpp's.

#include "Board.hpp"
#include "beebium/Tube32016.hpp"

#include <beebium/tube/TubeUla.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <vector>

TEST_CASE("32016 clock: the crystal and the clock Beebium is told follow the setting", "[ns32016][clock]") {
    // Crystal 12, 16 or 20 MHz: 6, 8 or 10 ticks a 2 MHz host cycle, a CPU clock two ticks.
    const int mhz = GENERATE(6, 8, 10);
    INFO(mhz << " MHz");
    const beebium::BoardTiming label = Tube32016::board_label(mhz);
    CHECK(label.ticks_per_host_cycle.numerator == static_cast<uint64_t>(mhz));
    CHECK(label.ticks_per_host_cycle.denominator == 1u);
    CHECK(beebium::nominal_clock_hz(label) == static_cast<uint64_t>(mhz) * 1'000'000u);

    Options options;
    options.clock_mhz = mhz;
    beebium::TubeUla ula;
    Tube32016 tube(coprocessor_board(options), ula);
    CHECK(beebium::nominal_clock_hz(tube.board_timing()) == static_cast<uint64_t>(mhz) * 1'000'000u);
}

namespace {

// Host cycles a board at `mhz` needs to spend `clocks` CPU clocks running a one-instruction loop
// (BR to itself, at address 0 while the boot latch puts the ROM there), fed the host's time 64
// cycles at a time as a machine would. The ROM is made here: the loop needs no Pandora.
uint64_t host_cycles_to_spend(int mhz, uint64_t clocks) {
    Options options;
    options.clock_mhz = mhz;
    beebium::TubeUla ula;
    Tube32016 tube(coprocessor_board(options), ula);
    std::vector<uint8_t> rom(Board::kRomBytes, 0);
    rom[0] = 0xEA;  // BR *+0
    rom[1] = 0x00;
    tube.set_rom(std::move(rom));
    tube.reset();
    uint64_t host = 0;
    while (tube.clocks_spent() < clocks) {
        host += 64;
        tube.run_until(host);
    }
    return host;
}

}  // namespace

TEST_CASE("32016 clock: a loop runs 0.75 and 0.6 of the host time at 8 and 10 MHz", "[ns32016][clock]") {
    constexpr uint64_t kClocks = 3'000'000;  // half a second of host time at 6 MHz.
    const uint64_t at6 = host_cycles_to_spend(6, kClocks);
    const uint64_t at8 = host_cycles_to_spend(8, kClocks);
    const uint64_t at10 = host_cycles_to_spend(10, kClocks);
    INFO("host cycles: 6 MHz " << at6 << ", 8 MHz " << at8 << ", 10 MHz " << at10);
    // Three, four and five CPU clocks a host cycle. The only slack is the batching: the count is
    // checked after whole batches of 64 host cycles, so it may land up to two batches late (one to
    // reach the next multiple of 64, one more for the first batch, which runs the reset).
    CHECK(at6 >= kClocks / 3);
    CHECK(at6 <= kClocks / 3 + 128);
    CHECK(at8 >= kClocks / 4);
    CHECK(at8 <= kClocks / 4 + 128);
    CHECK(at10 >= kClocks / 5);
    CHECK(at10 <= kClocks / 5 + 128);
    CHECK(static_cast<double>(at10) / static_cast<double>(at6) == Catch::Approx(0.6).epsilon(0.001));
    CHECK(static_cast<double>(at8) / static_cast<double>(at6) == Catch::Approx(0.75).epsilon(0.001));
}
