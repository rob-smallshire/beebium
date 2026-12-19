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


// The behaviour probes of ns32k-probe, run whole on the core and compared with what an NS32016 Rev. K and
// an NS32081 Rev. D did (MEASURED). These are the programs that ran on the hardware, not copies of them.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <iomanip>

#include "Data.hpp"
#include "Machine.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

constexpr uint32_t kHeaderBytes = 256, kRecordBytes = 128, kProgram = 0x1000;
constexpr uint32_t kRomArea = 0x800000;     // from here up, a write to the board's memory is lost
constexpr int kMostStarts = 10;

using Files = std::map<uint32_t, std::vector<uint8_t>>;     // by the first three letters of the name
constexpr uint32_t kResults = 0x534552;                     // "RES"

uint32_t word(std::span<const uint8_t> bytes, size_t offset) {
    return static_cast<uint32_t>(bytes[offset] | bytes[offset + 1] << 8 | bytes[offset + 2] << 16) |
           static_cast<uint32_t>(bytes[offset + 3]) << 24;
}

// Answers the few Pandora calls that the probes make, as Pandora did when they ran: the results' header
// has the values. A call is SVC and a byte with its number.
class Pandora {
public:
    // The program carries on from the files that an earlier run left.
    Pandora(const std::string& name, std::span<const uint8_t> hardware, Files& files)
        : hardware_(hardware), files_(files) {
        machine_.memory.load(kProgram, read_bytes(name + ".bin"));
        machine_.memory.cycle_hook = [this](const BusCycle& cycle) {
            if (cycle.is_write && cycle.address >= kRomArea) is_astray_ = true;
        };
    }

    // Runs the program from its entry; false if it goes astray. It has when it writes to the ROM area: its
    // stack is there, and so the return address is lost.
    bool run() {
        Cpu& cpu = machine_.cpu;
        cpu.reset();
        for (size_t n = 0; n < 8; ++n) cpu.set(static_cast<Register>(n), word(hardware_, 24 + 4 * n));
        // The program starts in user mode, on the user's stack, with these flags.
        cpu.set(Register::PSR, psr::I | psr::S | psr::U | hardware_[70]);
        cpu.set(Register::SP1, word(hardware_, 56));
        cpu.set(Register::SP0, 0x0FFE00);           // Pandora's own: not recorded
        cpu.set(Register::FP, word(hardware_, 60));
        cpu.set(Register::SB, word(hardware_, 64));
        cpu.set(Register::MOD, word(hardware_, 68) & 0xFFFF);
        cpu.set(Register::INTBASE, word(hardware_, 76));
        cpu.set(Register::CFG, 2);
        cpu.set(Register::PC, kProgram);
        for (int step = 0; step < 20'000'000 && !is_astray_; ++step) {
            const uint32_t pc = cpu.get(Register::PC);
            if (machine_.memory.at(pc) == 0xE2) {
                const auto next = call(machine_.memory.at(pc + 1), pc + 2);
                if (next && *next == 0) return true;        // OS_EXIT
                if (next) {
                    cpu.set(Register::PC, *next);
                    continue;
                }
            }
            cpu.step(kNoDeadline);
        }
        return false;
    }

private:
    uint32_t get(Register id) const { return machine_.cpu.get(id); }
    void set(Register id, uint32_t value) { machine_.cpu.set(id, value); }

    // Where the program goes on, 0 if it is over, or nothing if this is not a call that we know.
    std::optional<uint32_t> call(uint8_t number, uint32_t after) {
        switch (number) {
            case 1: case 2: case 4: return after;                                           // printing
            case 6: {                                                                       // OS_BYTE
                const uint32_t which = get(Register::R1) & 0xFF;
                set(Register::R2, word(hardware_, which == 0x83 ? 88 : which == 0x84 ? 92 : 96));
                return after;
            }
            case 10: file(); return after;
            case 17: return 0;
            case 21: return after + 1 + machine_.memory.at(after);                          // OS_INLINE
            case 32:                                                                        // OS_SVR
                set(Register::PSR, get(Register::PSR) & ~psr::U);
                return after;
            case 40: set(Register::INTBASE, get(Register::R1)); return after;               // OS_SETVDT
            case 52: set(Register::R1, word(hardware_, 80)); return after;                  // OS_VERSION
            case 54: set(Register::R1, word(hardware_, 84)); return after;                  // OS_CONFIG
            default: return std::nullopt;
        }
    }

    // OS_FILE. One file has the results, and another the number of the test that is running.
    void file() {
        set(Register::PSR, get(Register::PSR) & ~psr::F);
        const uint32_t action = get(Register::R1), address = get(Register::R4);
        const auto name = static_cast<uint32_t>(machine_.memory.peek(get(Register::R2), 3));
        const auto found = files_.find(name);
        const bool exists = found != files_.end();
        if (action == 5) {                                          // does it exist, and how long is it?
            set(Register::R1, exists);
            if (exists) set(Register::R6, static_cast<uint32_t>(found->second.size()));
        } else if (action == 0xFFFFFFFF && exists) {                // load
            machine_.memory.load(address, found->second);
        } else if (action == 0) {                                   // save
            std::vector<uint8_t>& bytes = files_[name];
            bytes.clear();
            for (uint32_t at = get(Register::R6); at < get(Register::R7); ++at) {
                bytes.push_back(machine_.memory.at(at));
            }
        }
    }

    Machine machine_{kAcorn32016Board};
    std::span<const uint8_t> hardware_;
    Files& files_;
    bool is_astray_ = false;
};

struct Outcome {
    std::vector<uint8_t> hardware, core;
    int starts = 0;
};

// Each program is run once, for both of the test cases that look at it. Like the person at the real machine,
// we start it again when it goes astray: it marks the test that it was in, and goes on from its last save.
const Outcome& outcome(const std::string& name) {
    static std::map<std::string, Outcome> outcomes;
    const auto [at, is_new] = outcomes.try_emplace(name);
    if (is_new) {
        Outcome& result = at->second;
        result.hardware = read_bytes(name + ".results");
        Files files;
        bool is_finished = false;
        while (!is_finished && result.starts < kMostStarts) {
            ++result.starts;
            is_finished = Pandora(name, result.hardware, files).run();
        }
        if (is_finished) result.core = files[kResults];
    }
    return at->second;
}

std::string hex(std::span<const uint8_t> bytes) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const uint8_t byte : bytes) out << std::setw(2) << int{byte};
    return out.str();
}

void check_probe(const std::string& name, bool with_fpu) {
    const Outcome& result = outcome(name);
    REQUIRE(result.core.size() == result.hardware.size());
    // Two of PROBE6's tests write to a constant, spoil the SP that the program saved, and stop it.
    CHECK(result.starts == (name == "probe6" ? 3 : 1));
    const std::span<const uint8_t> hardware = result.hardware, core = result.core;
    if (!with_fpu) {
        INFO("the header, but for the number of runs");
        CHECK(hex(core.first(16)) == hex(hardware.first(16)));
        CHECK(hex(core.subspan(20, 80)) == hex(hardware.subspan(20, 80)));
    }
    int checked = 0;
    for (const Row& row : read_table("probes.tsv")) {
        if (row.at("probe") != name) continue;
        const size_t index = std::stoul(row.at("index"));
        const auto wanted = hardware.subspan(kHeaderBytes + kRecordBytes * index, kRecordBytes);
        const auto actual = core.subspan(kHeaderBytes + kRecordBytes * index, kRecordBytes);
        if ((row.at("fpu") == "1") != with_fpu) continue;
        INFO(row.at("id") << ": " << row.at("code"));
        CHECK(hex(actual) == hex(wanted));
        ++checked;
    }
    CHECK(checked > 0);
}

}  // namespace

TEST_CASE("ns32016_probe: PROBE's integer results", "[probes]") { check_probe("probe", false); }
TEST_CASE("ns32016_probe: PROBE6's integer results", "[probes]") { check_probe("probe6", false); }
TEST_CASE("ns32016_probe: PROBE's floating-point results", "[probes]") { check_probe("probe", true); }
TEST_CASE("ns32016_probe: PROBE6's floating-point results", "[probes]") { check_probe("probe6", true); }
