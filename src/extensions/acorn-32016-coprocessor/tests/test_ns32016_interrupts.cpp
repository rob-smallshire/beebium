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

// Interrupts, trace traps, WAIT and reset. What is asserted is from the NS32016's datasheet (3.8) and the
// NS32000 Guide (after ISR 6), but for what is marked otherwise.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "Data.hpp"
#include "Machine.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

constexpr uint32_t kAcknowledge = 0xFFFF00, kController = 0xFFFE00;

struct Interrupts : Machine {
    std::vector<TestMemory::Cycle> cycles;

    explicit Interrupts(const std::string& program, const CpuOptions& options = {}) : Machine(kIdealBoard, options) {
        for (const Row& row : read_table("programs.tsv")) {
            if (row.at("name") == program) memory.load(kCodeAddress, from_hex(row.at("hex")));
        }
        memory.log = &cycles;
    }

    uint32_t get(Register id) const { return cpu.get(id); }
    void set(Register id, uint32_t value) { cpu.set(id, value); }
    void step() { REQUIRE(cpu.step(kNoDeadline) == StepStatus::Completed); }

    // The frame on the interrupt stack.
    void check_frame(uint32_t pc, uint32_t saved_psr) const {
        const uint32_t sp = get(Register::SP0);
        CHECK(memory.peek(sp, 4) == pc);
        CHECK(memory.peek(sp + 4, 2) == 0x40);
        CHECK(memory.peek(sp + 6, 2) == saved_psr);
        CHECK(get(Register::MOD) == kHandlerModule);
        CHECK(get(Register::SB) == 0xE800);
    }

    // The first cycle since the log was last cleared.
    void check_first_cycle(uint32_t address, BusStatus status) {
        REQUIRE_FALSE(cycles.empty());
        CHECK(cycles.front().bus.address == address);
        CHECK(cycles.front().bus.status == status);
        CHECK_FALSE(cycles.front().bus.is_write);
        cycles.clear();
    }
};

}  // namespace

TEST_CASE("ns32016_interrupts: INT is a level that PSR.I allows", "[interrupts]") {
    Interrupts m("nops");
    m.cpu.set_int(true);
    m.step();
    CHECK(m.get(Register::PC) == kCodeAddress + 1);
    m.set(Register::PSR, psr::I | psr::S | psr::U | psr::Z);
    m.step();
    CHECK(m.trapped() == Trap::NVI);
    m.check_frame(kCodeAddress + 1, psr::I | psr::S | psr::U | psr::Z);
    CHECK(m.get(Register::PSR) == psr::Z);
    CHECK(m.get(Register::SP1) == 0x5000);
    m.check_first_cycle(kAcknowledge, BusStatus::InterruptAcknowledge);
    // It is still there, but its handler runs.
    m.memory.poke(handler(Trap::NVI), 1, 0xA2);
    m.step();
    CHECK(m.get(Register::PC) == handler(Trap::NVI) + 1);
    // One that goes away is forgotten.
    m.cpu.set_int(false);
    m.set(Register::PSR, psr::I);
    m.memory.poke(handler(Trap::NVI) + 1, 1, 0xA2);
    m.step();
    CHECK(m.get(Register::PC) == handler(Trap::NVI) + 2);
}

TEST_CASE("ns32016_interrupts: NMI needs no permission and is latched", "[interrupts]") {
    Interrupts m("nops");
    m.cpu.signal_nmi();
    CHECK(m.cpu.nmi_pending());
    m.step();
    CHECK(m.trapped() == Trap::NMI);
    CHECK_FALSE(m.cpu.nmi_pending());
    CHECK(m.cpu.in_nmi_handler());
    m.check_frame(kCodeAddress, 0);
    m.check_first_cycle(kAcknowledge, BusStatus::InterruptAcknowledge);
}

TEST_CASE("ns32016_interrupts: NMI goes before INT", "[interrupts]") {
    Interrupts m("nops");
    m.set(Register::PSR, psr::I);
    m.cpu.set_int(true);
    m.cpu.signal_nmi();
    m.step();
    CHECK(m.trapped() == Trap::NMI);
}

TEST_CASE("ns32016_interrupts: an NMI in the NMI handler nests, if the option says so", "[interrupts]") {
    const bool nests = GENERATE(true, false);
    Interrupts m("nops", CpuOptions{.nmi_nests = nests});
    m.cpu.signal_nmi();
    m.step();
    const uint32_t sp = m.get(Register::SP0);
    for (const Row& row : read_table("programs.tsv")) {
        if (row.at("name") == "rett") m.memory.load(handler(Trap::NMI), from_hex(row.at("hex")));
    }
    m.memory.poke(sp + 8, 4, 0);
    m.cpu.signal_nmi();
    m.step();
    if (nests) {
        CHECK(m.trapped() == Trap::NMI);
        CHECK(m.get(Register::SP0) == sp - 8);
    } else {
        CHECK(m.get(Register::PC) == kCodeAddress);             // RETT went back
        CHECK(m.get(Register::SP0) == sp + 12);                 // and dropped its four bytes
        CHECK_FALSE(m.cpu.in_nmi_handler());
        m.step();
        CHECK(m.trapped() == Trap::NMI);
    }
}

TEST_CASE("ns32016_interrupts: a vectored INT asks the controller", "[interrupts]") {
    Interrupts m("nops");
    m.set(Register::CFG, 1);
    m.set(Register::PSR, psr::I);
    m.cpu.set_int(true);
    m.memory.poke(kController, 1, 13);
    m.step();
    CHECK(m.get(Register::PC) == kHandlers + 16 * 13);
    m.check_first_cycle(kController, BusStatus::InterruptAcknowledge);
}

TEST_CASE("ns32016_interrupts: a vector below zero names a second controller", "[interrupts]") {
    Interrupts m("nops");
    m.set(Register::CFG, 1);
    m.set(Register::PSR, psr::I);
    m.cpu.set_int(true);
    m.memory.poke(kController, 1, 0xFE);
    m.memory.poke(kDispatchTable - 8, 4, 0x7000);
    m.memory.poke(0x7000, 1, 12);
    m.step();
    CHECK(m.get(Register::PC) == kHandlers + 16 * 12);
    REQUIRE(m.cycles.size() > 4);
    CHECK(m.cycles[3].bus.address == 0x7000);
    CHECK(m.cycles[3].bus.status == BusStatus::InterruptAcknowledgeCascaded);
}

TEST_CASE("ns32016_interrupts: RETI tells the controllers, and goes back", "[interrupts]") {
    const bool cascades = GENERATE(false, true);
    Interrupts m("reti");
    m.memory.poke(kController, 1, cascades ? 0xFE : 13);
    m.memory.poke(kDispatchTable - 8, 4, 0x7000);
    m.memory.poke(0x4000, 4, 0x00123456);
    m.memory.poke(0x4004, 2, 0x60);
    m.memory.poke(0x4006, 2, psr::I | psr::S | psr::C);
    m.memory.poke(0x60, 4, 0x8000);
    m.step();
    CHECK(m.get(Register::PC) == 0x123456);
    CHECK(m.get(Register::MOD) == 0x60);
    CHECK(m.get(Register::SB) == 0x8000);
    CHECK(m.get(Register::PSR) == (psr::I | psr::S | psr::C));
    CHECK(m.get(Register::SP0) == 0x4008);
    if (cascades) {
        CHECK(m.cycles[3].bus.address == 0x7000);
        CHECK(m.cycles[3].bus.status == BusStatus::EndOfInterruptCascaded);
    }
    m.check_first_cycle(kController, BusStatus::EndOfInterrupt);
}

TEST_CASE("ns32016_interrupts: a string is interrupted between elements and carries on", "[interrupts]") {
    Interrupts m("copy");
    for (uint32_t k = 0; k < 4; ++k) m.memory.poke(0x6000 + k, 1, 0x11 * (k + 1));
    m.set(Register::PSR, psr::I);
    m.set(Register::R0, 4);
    m.set(Register::R1, 0x6000);
    m.set(Register::R2, 0x7000);
    REQUIRE(m.cpu.step(kNoDeadline) == StepStatus::BetweenElements);
    REQUIRE(m.cpu.step(kNoDeadline) == StepStatus::BetweenElements);
    CHECK(m.get(Register::PC) == kCodeAddress);
    m.cpu.set_int(true);
    m.step();
    CHECK(m.trapped() == Trap::NVI);
    m.check_frame(kCodeAddress, psr::I);
    CHECK(m.get(Register::R0) == 2);
    CHECK(m.get(Register::R1) == 0x6002);
    CHECK(m.get(Register::R2) == 0x7002);
    m.cpu.set_int(false);
    for (const Row& row : read_table("programs.tsv")) {
        if (row.at("name") == "reti") m.memory.load(handler(Trap::NVI), from_hex(row.at("hex")));
    }
    m.step();
    CHECK(m.instruction() == StepStatus::Completed);
    CHECK(m.get(Register::PC) == kCodeAddress + 3);
    CHECK(m.get(Register::R0) == 0);
    CHECK(m.memory.peek(0x7000, 4) == 0x44332211);
}

TEST_CASE("ns32016_interrupts: WAIT waits", "[interrupts]") {
    const bool is_nmi = GENERATE(false, true);
    Interrupts m("wait");
    m.set(Register::PSR, psr::I);
    m.step();
    CHECK(m.cpu.is_waiting());
    const Clock clock = m.cpu.clock();
    CHECK(m.cpu.step(clock + 1000) == StepStatus::Waiting);
    CHECK(m.cpu.clock() == clock + 1000);
    if (!is_nmi) {                                              // one that is not allowed does not wake it
        m.set(Register::PSR, 0);
        m.cpu.set_int(true);
        CHECK(m.cpu.step(clock + 1010) == StepStatus::Waiting);
        m.set(Register::PSR, psr::I);
    } else {
        m.cpu.signal_nmi();
    }
    m.step();
    CHECK_FALSE(m.cpu.is_waiting());
    CHECK(m.trapped() == (is_nmi ? Trap::NMI : Trap::NVI));
    m.check_frame(kCodeAddress + 1, psr::I);
}

TEST_CASE("ns32016_interrupts: an interrupt goes before a trace trap, which follows its return", "[interrupts]") {
    Interrupts m("trace");
    m.step();
    m.step();                                                   // the first NOP, which is traced
    m.cpu.signal_nmi();
    m.step();
    CHECK(m.trapped() == Trap::NMI);
    const uint32_t sp = m.get(Register::SP0);
    const uint32_t next = static_cast<uint32_t>(m.memory.peek(sp, 4));
    m.check_frame(next, psr::T | psr::P);
    for (const Row& row : read_table("programs.tsv")) {
        if (row.at("name") == "reti") m.memory.load(handler(Trap::NMI), from_hex(row.at("hex")));
    }
    m.step();
    m.step();
    CHECK(m.trapped() == Trap::TRC);
    m.check_frame(next, psr::T);
    CHECK(m.get(Register::PSR) == 0);
}

TEST_CASE("ns32016_interrupts: SVC saves the P bit, so that it is traced when it returns", "[interrupts]") {
    Interrupts m("trace-svc");
    m.step();
    const uint32_t svc = m.get(Register::PC);
    m.step();
    CHECK(m.trapped() == Trap::SVC);
    m.check_frame(svc, psr::T | psr::P);
    CHECK(m.get(Register::PSR) == 0);
}

TEST_CASE("ns32016_interrupts: a string is traced once, when it ends", "[interrupts]") {
    Interrupts m("trace-copy");
    m.set(Register::R0, 3);
    m.set(Register::R1, 0x6000);
    m.set(Register::R2, 0x7000);
    m.step();
    const uint32_t string = m.get(Register::PC);
    const bool is_interrupted = GENERATE(false, true);
    REQUIRE(m.cpu.step(kNoDeadline) == StepStatus::BetweenElements);
    if (is_interrupted) {
        m.cpu.signal_nmi();
        m.step();
        m.check_frame(string, psr::T);                          // no trace trap before it is done
        return;
    }
    REQUIRE(m.instruction() == StepStatus::Completed);
    m.step();
    CHECK(m.trapped() == Trap::TRC);
    m.check_frame(string + 3, psr::T);
}

TEST_CASE("ns32016_interrupts: reset drops what was pending", "[interrupts]") {
    Interrupts m("deferred");
    m.memory.traits_hook = [](uint32_t, BusStatus, bool) { return CycleTraits{true, 0}; };
    m.set(Register::R0, 0x12345678);
    m.step();
    REQUIRE(m.cpu.step(m.cpu.clock()) == StepStatus::Deferred);
    const Clock clock = m.cpu.clock();
    m.cpu.signal_nmi();
    m.cpu.reset();
    CHECK_FALSE(m.cpu.mid_instruction());
    CHECK_FALSE(m.cpu.nmi_pending());
    CHECK(m.cpu.clock() == clock);
    for (const Register id : {Register::PC, Register::PSR, Register::CFG, Register::FSR}) CHECK(m.get(id) == 0);
    CHECK(m.get(Register::R0) == 0x12345678);
    CHECK(m.get(Register::INTBASE) == kDispatchTable);
}

TEST_CASE("ns32016_interrupts: what was never timed is named", "[interrupts]") {
    Interrupts m("setcfg");
    m.step();
    CHECK(m.get(Register::CFG) == 3);
    REQUIRE(m.cpu.unmeasured_paths().size() == 1);
    CHECK(m.cpu.unmeasured_paths()[0] == "SETCFG");
    m.step();
    m.cpu.signal_nmi();
    m.step();
    CHECK(m.cpu.unmeasured_paths().size() == 2);
    const auto all = Cpu::all_unmeasured_paths();
    for (const std::string_view name : m.cpu.unmeasured_paths()) {
        CAPTURE(name);
        CHECK(std::count(all.begin(), all.end(), name) == 1);
    }
    m.cpu.clear_unmeasured_paths();
    CHECK(m.cpu.unmeasured_paths().empty());
}
