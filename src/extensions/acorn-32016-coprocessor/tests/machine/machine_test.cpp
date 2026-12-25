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

// machine_test.cpp: the Acorn 32016 Co-Processor plugin inside a real Beebium Model B+, in one
// process. For what only a whole boot can show. Built by the plugin's CMakeLists (ns32016_machine),
// so it runs in ctest without the Python client or any disc tooling. Tied to the bundled Pandora
// V2.00 ROM and Beebium's own MOS/BASIC/DFS ROMs; it is not built if the Pandora ROM is not present.
//
// What it records: the unmeasured timing paths (ns32k design 4.3) that Pandora exercises on its way
// to the prompt. Each is a rule that stood in where the probes measured nothing; knowing which the
// firmware actually reaches guides the phase-6 measurement work. The core notes them on the CPU,
// reachable through Tube32016, and this is the only place a whole-firmware boot drives the core
// inside Beebium, so it is where the list is worth reading and reporting.

#include "Board.hpp"
#include "beebium/Debug32016.hpp"
#include "beebium/Tube32016.hpp"
#include "sequence_contract.hpp"

#include <beebium/Machines.hpp>
#include <beebium/tube/TubeSocket.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace beebium;

namespace {

std::vector<uint8_t> file_bytes(const std::string& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// Pandora prints its banner through the Tube to the host, which puts it on screen; at boot the host
// is in MODE 7, whose screen is the top 1K of main RAM. So the banner can be read straight from the
// host's memory, with no video pipeline.
bool screen_has(ModelBPlus& machine, const std::string& text) {
    for (uint32_t at = 0x7C00; at + text.size() <= 0x8000; at++) {
        size_t matched = 0;
        while (matched < text.size() &&
               machine.state().memory.read(uint16_t(at + matched)) == uint8_t(text[matched])) {
            matched++;
        }
        if (matched == text.size()) return true;
    }
    return false;
}

// A Model B+ with the 32016 plugin installed on its Tube, assembled in one process (the shape of the
// AES plugin's machine test). The B+ is the model the plugin's preset uses, and its integral DFS
// carries the Tube host code Pandora talks to.
struct Machine32016 {
    ModelBPlus machine;
    Options options;
    std::unique_ptr<Tube32016> tube;

    explicit Machine32016(int clock_mhz = 6) {
        options.clock_mhz = clock_mhz;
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
        tube = std::make_unique<Tube32016>(coprocessor_board(options), *socket.tube_ula());
        tube->set_rom(file_bytes(NS32016_BUNDLED_PANDORA_FILEPATH));
        tube->reset();
        socket.install_coprocessor(tube.get());
    }
};

}  // namespace

TEST_CASE("32016: Pandora boots on a Model B+ and reports the timing paths it exercises", "[ns32016]") {
    // At every clock the setting offers: the boot is the whole firmware against the host's Tube code,
    // so a ratio or a Tube penalty that broke the handshake at 8 or 10 MHz would show here.
    const int clock_mhz = GENERATE(6, 8, 10);
    INFO(clock_mhz << " MHz");
    Machine32016 m(clock_mhz);
    // ~20 emulated seconds at 2 MHz: long enough for Pandora's RAM probe, its banner and its prompt.
    m.machine.run(40'000'000);
    REQUIRE(screen_has(m.machine, "Pandora"));

    const auto paths = m.tube->cpu().unmeasured_paths();
    std::string listed;
    for (auto name : paths) {
        listed += ' ';
        listed.append(name);
    }
    // Always in the run's log (as the AES machine test records its counts), so the phase-6 work can
    // see which paths the firmware reaches without a failure.
    std::printf("unmeasured timing paths exercised by Pandora's boot:%s\n",
                paths.empty() ? " (none)" : listed.c_str());
    const auto known = ns32k::Cpu::all_unmeasured_paths();
    for (auto name : paths) {
        INFO("unmeasured path reported by the core: " << name);
        CHECK(std::find(known.begin(), known.end(), name) != known.end());
    }
}

TEST_CASE("32016: sequence() counts every change made through the debugger", "[ns32016][debugger][sequence]") {
    Machine32016 m;
    Debug32016 debug(*m.tube);
    check_sequence_contract(debug, "ram");
}
