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
constexpr uint8_t kHung = 4;

uint32_t word(std::span<const uint8_t> bytes, size_t offset) {
    return static_cast<uint32_t>(bytes[offset] | bytes[offset + 1] << 8 | bytes[offset + 2] << 16) |
           static_cast<uint32_t>(bytes[offset + 3]) << 24;
}

// Answers the few Pandora calls that the probes make, as Pandora did when they ran: the results' header
// has the values. A call is SVC and a byte with its number.
class Pandora {
public:
    // `saved` is the results file that an earlier run left, which the program carries on from.
    Pandora(const std::string& name, std::span<const uint8_t> hardware, std::vector<uint8_t> saved, uint32_t sp)
        : hardware_(hardware), results_(std::move(saved)), sp_(sp) {
        machine_.memory.load(kProgram, read_bytes(name + ".bin"));
    }

    // Runs the program from its entry; false if it goes astray.
    bool run() {
        Cpu& cpu = machine_.cpu;
        cpu.reset();
        for (size_t n = 0; n < 8; ++n) cpu.set(static_cast<Register>(n), word(hardware_, 24 + 4 * n));
        // The program starts in user mode, on the user's stack, with these flags.
        cpu.set(Register::PSR, psr::I | psr::S | psr::U | hardware_[70]);
        cpu.set(Register::SP1, sp_);
        cpu.set(Register::SP0, 0x0FFE00);           // Pandora's own: not recorded
        cpu.set(Register::FP, word(hardware_, 60));
        cpu.set(Register::SB, word(hardware_, 64));
        cpu.set(Register::MOD, word(hardware_, 68) & 0xFFFF);
        cpu.set(Register::INTBASE, word(hardware_, 76));
        cpu.set(Register::CFG, 2);
        cpu.set(Register::PC, kProgram);
        for (int step = 0; step < 20'000'000; ++step) {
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

    std::span<const uint8_t> results() const { return results_; }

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

    // OS_FILE, for the results alone: the other file has the number of the test that is running.
    void file() {
        set(Register::PSR, get(Register::PSR) & ~psr::F);
        const uint32_t action = get(Register::R1), address = get(Register::R4);
        const bool is_results = machine_.memory.peek(get(Register::R2), 3) == 0x534552;      // "RES"
        if (action == 5) {                                          // does it exist, and how long is it?
            const bool exists = is_results && !results_.empty();
            set(Register::R1, exists);
            if (exists) set(Register::R6, static_cast<uint32_t>(results_.size()));
        } else if (action == 0xFFFFFFFF && is_results) {            // load
            machine_.memory.load(address, results_);
        } else if (action == 0 && is_results) {                     // save
            results_.clear();
            for (uint32_t at = get(Register::R6); at < get(Register::R7); ++at) {
                results_.push_back(machine_.memory.at(at));
            }
        }
    }

    Machine machine_{kAcorn32016Board};
    std::span<const uint8_t> hardware_;
    std::vector<uint8_t> results_;
    uint32_t sp_;
};

struct Outcome {
    std::vector<uint8_t> hardware, core;
};

// Each program is run once, for both of the test cases that look at it.
const Outcome& outcome(const std::string& name) {
    static std::map<std::string, Outcome> outcomes;
    const auto [at, is_new] = outcomes.try_emplace(name);
    if (is_new) {
        at->second.hardware = read_bytes(name + ".results");
        const std::span<const uint8_t> hardware = at->second.hardware;
        const auto run = [&](std::vector<uint8_t> saved, uint32_t sp) {
            Pandora pandora(name, hardware, std::move(saved), sp);
            const bool is_finished = pandora.run();
            return is_finished ? std::vector<uint8_t>(pandora.results().begin(), pandora.results().end())
                               : std::vector<uint8_t>{};
        };
        at->second.core = run({}, word(hardware, 56));
        if (name == "probe6" && at->second.core.size() == hardware.size()) {
            // The real machine stopped in operand.movqd-immediate. The program was run again, and went on
            // from the next test. From then on SP was H'345678 within a test, as operand.jsr-register shows,
            // and so four more at the entry. UNKNOWN: how it came to be that. It is the low part of what
            // operand.movd-immediate wrote, but that test ends by putting the old SP back.
            constexpr size_t kFirstOfLastRun = 306;
            std::vector<uint8_t> saved = at->second.core;
            std::fill(saved.begin() + kHeaderBytes + kRecordBytes * kFirstOfLastRun, saved.end(), uint8_t{0});
            saved[20] = 0;                  // not complete
            at->second.core = run(saved, 0x34567C);
        }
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
        // Two tests write to a constant, which is a write to SP, and stopped the real machine.
        if (wanted[0] == kHung || (row.at("fpu") == "1") != with_fpu) continue;
        INFO(row.at("id") << ": " << row.at("code"));
        CHECK(hex(actual) == hex(wanted));
        ++checked;
    }
    CHECK(checked > 0);
}

}  // namespace

#if NS32016_TEST_INTEGER
TEST_CASE("ns32016_probe: PROBE's integer results", NS32016_TEST_TAGS) { check_probe("probe", false); }
TEST_CASE("ns32016_probe: PROBE6's integer results", NS32016_TEST_TAGS) { check_probe("probe6", false); }
#endif
#if NS32016_TEST_FPU
TEST_CASE("ns32016_probe: PROBE's floating-point results", NS32016_TEST_TAGS) { check_probe("probe", true); }
TEST_CASE("ns32016_probe: PROBE6's floating-point results", NS32016_TEST_TAGS) { check_probe("probe6", true); }
#endif
