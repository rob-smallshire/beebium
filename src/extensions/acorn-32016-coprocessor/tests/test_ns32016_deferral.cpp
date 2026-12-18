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

// Deferral: an instruction that has to stop in front of a time-ordered cycle, as often as may be, must end
// as if it had never stopped, with the same cycles at the same clocks, and each of them performed once.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>
#include <string>
#include <vector>

#include "Data.hpp"
#include "Machine.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

constexpr int kInstructions = 3;        // of each program: the second and third start from a used queue

// A device: each read of it gives another value, so that a repeated one shows.
struct Device {
    uint32_t reads = 0, writes = 0;
};

struct Run {
    Machine machine{kAcorn32016Board};
    std::vector<TestMemory::Cycle> cycles;
    std::vector<Clock> finished;
    int deferrals = 0;

    Run(const std::vector<uint8_t>& code, uint32_t seed) {
        TestMemory& memory = machine.memory;
        memory.background = [seed](uint32_t address) {
            return static_cast<uint8_t>((address * 2654435761u + seed) >> 13);
        };
        memory.load(kCodeAddress, code);
        std::mt19937 random(seed);
        for (size_t n = 0; n < 8; ++n) machine.cpu.set(static_cast<Register>(n), static_cast<uint32_t>(random()));
        machine.cpu.set(Register::R0, random() & 7);            // strings count down from here
        machine.cpu.set(Register::PSR, random() & (psr::C | psr::F | psr::Z | psr::S));
        memory.log = &cycles;
        // Everything is time-ordered, and some cycles are longer.
        memory.traits_hook = [](uint32_t address, BusStatus, bool) {
            return CycleTraits{true, static_cast<uint8_t>(address % 3)};
        };
        // Reading changes memory, as reading a FIFO does.
        memory.cycle_hook = [this](const BusCycle& cycle) {
            if (!cycle.is_write) machine.memory.poke(cycle.address, 1, machine.memory.at(cycle.address) + 1u);
        };
    }

    void step(bool defers) {
        Cpu& cpu = machine.cpu;
        if (!defers) {
            REQUIRE(cpu.step(kNoDeadline) != StepStatus::Deferred);
        } else {
            Clock deadline = cpu.clock();
            for (;;) {
                const size_t before = cycles.size();
                const Clock clock = cpu.clock();
                const StepStatus status = cpu.step(deadline);
                for (size_t k = before; k < cycles.size(); ++k) REQUIRE(cycles[k].bus.clock <= deadline);
                if (status != StepStatus::Deferred) break;
                ++deferrals;
                REQUIRE(cpu.mid_instruction());
                REQUIRE(cpu.clock() == clock);
                REQUIRE(cpu.deferred_until() > deadline);
                deadline = cpu.deferred_until();
            }
        }
        REQUIRE_FALSE(cpu.mid_instruction());
        finished.push_back(cpu.clock());
    }
};

// Runs a program both ways, and returns how often it was deferred.
int compare(const std::vector<uint8_t>& code, uint32_t seed, bool interrupts) {
    Run straight(code, seed), deferred(code, seed);
    Step record;
    straight.machine.cpu.record_to(&record);
    for (int k = 0; k < kInstructions; ++k) {
        if (straight.machine.cpu.is_waiting() && !interrupts) break;        // for ever
        for (Run* run : {&straight, &deferred}) {
            if (interrupts) {
                run->machine.cpu.set(Register::PSR, run->machine.cpu.get(Register::PSR) | psr::I);
                run->machine.cpu.set_int(k == 1);
                if (k == 2) run->machine.cpu.signal_nmi();
            }
            run->step(run == &deferred);
        }
        REQUIRE(record.access_count <= record.accesses.size());
    }
    REQUIRE(straight.finished == deferred.finished);
    REQUIRE(straight.cycles == deferred.cycles);
    for (const RegisterInfo& info : registers()) {
        INFO(info.name);
        REQUIRE(straight.machine.cpu.get(info.id) == deferred.machine.cpu.get(info.id));
    }
    return deferred.deferrals;
}

}  // namespace

TEST_CASE("ns32016_deferral: an instruction that stops at every cycle ends as if it had not", "[deferral]") {
    int deferrals = 0;
    uint32_t seed = 1;
    for (const char* filename : {"decoder-vectors.tsv", "cases.tsv"}) {
        for (const Row& row : read_table(filename)) {
            INFO(row.at("source") << " " << row.at("hex"));
            deferrals += compare(from_hex(row.at("hex")), ++seed, false);
        }
    }
    CHECK(deferrals > 10000);
}

TEST_CASE("ns32016_deferral: interrupt entries stop at any cycle too", "[deferral]") {
    int deferrals = 0;
    uint32_t seed = 1;
    for (const Row& row : read_table("cases.tsv")) {
        INFO(row.at("source"));
        deferrals += compare(from_hex(row.at("hex")), ++seed, true);
    }
    CHECK(deferrals > 1000);
}

TEST_CASE("ns32016_deferral: no interrupt comes between an instruction and its resumption", "[deferral]") {
    const bool is_nmi = GENERATE(false, true);
    Machine machine;
    for (const Row& row : read_table("programs.tsv")) {
        if (row.at("name") == "deferred") machine.memory.load(kCodeAddress, from_hex(row.at("hex")));
    }
    machine.memory.traits_hook = [](uint32_t, BusStatus, bool) { return CycleTraits{true, 0}; };
    Cpu& cpu = machine.cpu;
    cpu.set(Register::PSR, psr::I);
    cpu.set(Register::R0, 0x12345678);
    REQUIRE(cpu.step(0) == StepStatus::Deferred);
    if (is_nmi) cpu.signal_nmi(); else cpu.set_int(true);
    REQUIRE(cpu.step(cpu.deferred_until()) == StepStatus::Deferred);    // the second word
    REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed);
    CHECK(machine.memory.peek(0x3FFC, 4) == 0x12345678);
    CHECK_FALSE(machine.trapped());
    REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed);
    CHECK(machine.trapped() == (is_nmi ? Trap::NMI : Trap::NVI));
    CHECK(machine.memory.peek(cpu.get(Register::SP0), 4) == kCodeAddress + 2);
    CHECK_FALSE(cpu.nmi_pending());
}
