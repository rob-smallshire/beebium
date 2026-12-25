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

// The Workstation board behind the shared Tube side: the clock ratio and the wait state's cost on a
// bare Tube chip, and Pandora V2.00 booting on a Model B+ and finding the RAM fitted.

#include "AcwBoard.hpp"
#include "beebium/Tube32016.hpp"

#include <beebium/Machines.hpp>
#include <beebium/tube/TubeSocket.hpp>
#include <beebium/tube/TubeUla.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using namespace beebium;

namespace {

std::vector<uint8_t> file_bytes(const std::string& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// A ROM holding one instruction at 0, BR to itself, which the boot overlay puts at address 0.
std::vector<uint8_t> loop_rom() {
    std::vector<uint8_t> rom(Ns32016Board::kRomBytes, 0);
    rom[0] = 0xEA;  // BR *+0
    rom[1] = 0x00;
    return rom;
}

// Runs the loop for `host_cycles`, 64 at a time as a machine feeds the host's time.
struct LoopRun {
    uint64_t clocks;
    uint64_t instructions;
};
LoopRun run_loop(const AcwOptions& options, uint64_t host_cycles) {
    TubeUla ula;
    Tube32016 tube(acw_board(options), ula);
    tube.set_rom(loop_rom());
    tube.reset();
    for (uint64_t host = 64; host <= host_cycles; host += 64) tube.run_until(host);
    return {tube.clocks_spent(), tube.instructions()};
}

// The MODE 7 screen, the top 1K of the host's RAM, where Pandora's banner lands.
std::string screen_text(ModelBPlus& machine) {
    std::string text;
    for (uint32_t at = 0x7C00; at < 0x8000; at++) {
        const uint8_t c = machine.state().memory.read(uint16_t(at));
        text.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ');
    }
    return text;
}

}  // namespace

TEST_CASE("ACW 32016: five CPU clocks a host cycle at 10 MHz, four at 8", "[acw][clock]") {
    const int mhz = GENERATE(8, 10);
    INFO(mhz << " MHz");
    AcwOptions options;
    options.clock_mhz = mhz;
    TubeUla ula;
    Tube32016 tube(acw_board(options), ula);
    CHECK(beebium::nominal_clock_hz(tube.board_timing()) == static_cast<uint64_t>(mhz) * 1'000'000u);
    const LoopRun run = run_loop(options, 600'000);
    // The core runs to the host's deadline, overshooting by at most one instruction; the first
    // batch, which the reset rebases the clock over, is the only time not counted.
    CHECK(run.clocks >= (600'000u - 64) * static_cast<uint64_t>(mhz) / 2);
    CHECK(run.clocks <= 600'000u * static_cast<uint64_t>(mhz) / 2 + 64);
}

TEST_CASE("ACW 32016: the wait state slows every bus cycle", "[acw][timing]") {
    // The same clocks, so the same time; with a wait state on every cycle fewer loops fit.
    AcwOptions with_wait;
    with_wait.wait = AcwOptions::Wait::On;
    AcwOptions without = with_wait;
    without.wait = AcwOptions::Wait::Off;
    const LoopRun slow = run_loop(with_wait, 200'000);
    const LoopRun fast = run_loop(without, 200'000);
    INFO("instructions with a wait state " << slow.instructions << ", without " << fast.instructions);
    CHECK(slow.instructions < fast.instructions);
    CHECK(slow.clocks / slow.instructions > fast.clocks / fast.instructions);
}

namespace {
// A Model B+ with the Workstation board on its Tube, as the co-processor's machine suite builds one.
struct AcwMachine {
    ModelBPlus machine;
    std::unique_ptr<Tube32016> tube;

    explicit AcwMachine(const AcwOptions& options) {
        const std::string roms = BEEBIUM_ROM_DIR;
        const auto mos = file_bytes(roms + "/acorn-mos_2_0.rom");
        const auto basic = file_bytes(roms + "/bbc-basic_2.rom");
        const auto dfs = file_bytes(roms + "/acorn-dfs_2_26.rom");
        machine.memory().load_mos(mos.data(), mos.size());
        machine.memory().load_basic(basic.data(), basic.size());
        machine.memory().load_dfs(dfs.data(), dfs.size());
        TubeSocket& socket = machine.state().memory.tube_socket;
        socket.enable();
        machine.reset();
        tube = std::make_unique<Tube32016>(acw_board(options), *socket.tube_ula());
        tube->set_rom(file_bytes(ACW32016_BUNDLED_PANDORA_FILEPATH));
        tube->reset();
        socket.install_coprocessor(tube.get());
    }
};
}  // namespace

TEST_CASE("ACW 32016: Pandora boots on a Model B+ and finds the RAM fitted", "[acw][boot]") {
    // The manual shows the banner with 4096 KB (p104). Pandora's probe stops where a marker does not
    // stay, which on this board is the first empty bank, or 4 MB.
    struct Case {
        int clock;
        int kbytes;
    };
    const Case c = GENERATE(Case{10, 4096}, Case{10, 512}, Case{8, 2048});
    INFO(c.clock << " MHz, " << c.kbytes << " KB");
    AcwOptions options;
    options.clock_mhz = c.clock;
    options.ram_kbytes = c.kbytes;
    AcwMachine m(options);
    m.machine.run(40'000'000);  // ~20 emulated seconds: the probe, the banner and the prompt.
    const std::string screen = screen_text(m.machine);
    INFO("screen: " << screen);
    CHECK(screen.find("Pandora") != std::string::npos);
    CHECK(screen.find(std::to_string(c.kbytes) + " K") != std::string::npos);
}
