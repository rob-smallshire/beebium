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
// V2.00 ROM and Beebium's own MOS/BASIC/DFS ROMs; it skips if the Pandora ROM is not present.
//
// What it records: the unmeasured timing paths (ns32k design 4.3) that Pandora exercises on its way
// to the prompt. Each is a rule that stood in where the probes measured nothing; knowing which the
// firmware actually reaches guides the phase-6 measurement work. The core notes them on the CPU,
// reachable through Tube32016, and this is the only place a whole-firmware boot drives the core
// inside Beebium, so it is where the list is worth reading and reporting.

#include "beebium/Tube32016.hpp"

#include <beebium/Machines.hpp>
#include <beebium/tube/TubeSocket.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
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

// The names the core gives its unmeasured timing paths: the second field of each Cost{} the core
// raises where the probes measured nothing, plus the fallbacks in its timing table (ns32k Cpu.cpp
// and Timing.cpp). A reported name outside this set is either a new rule the core added -- add it
// here once it is understood -- or a corrupt read, which is what the check guards against. The core
// owns these strings; this mirror is the plugin test's and is updated when the core's set changes.
constexpr std::array<std::string_view, 11> kDocumentedUnmeasuredPaths{
    "trace", "NMI", "INT", "inert", "RETI", "DIA", "WAIT", "SETCFG", "FPU.trap",
    "operation.form", "BICPSRi.4",
};

bool is_documented(std::string_view name) {
    return std::find(kDocumentedUnmeasuredPaths.begin(), kDocumentedUnmeasuredPaths.end(), name) !=
           kDocumentedUnmeasuredPaths.end();
}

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

    Machine32016() {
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
        tube = std::make_unique<Tube32016>(options, *socket.tube_ula());
        tube->set_rom(file_bytes(NS32016_BUNDLED_PANDORA_FILEPATH));
        tube->reset();
        socket.install_coprocessor(tube.get());
    }
};

}  // namespace

TEST_CASE("32016: Pandora boots on a Model B+ and reports the timing paths it exercises", "[ns32016]") {
    Machine32016 m;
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
    for (auto name : paths) {
        INFO("unmeasured path reported by the core: " << name);
        CHECK(is_documented(name));
    }
}
