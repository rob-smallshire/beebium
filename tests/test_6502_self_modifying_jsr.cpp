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

// BigEd's self-modifying JSR, on each CPU configuration Beebium ships.
//
// With S = &21, a JSR &4340 at &011F pushes its return address onto its own
// operand: PCH (&01) to &0121, then PCL (&21) to &0120. A 6502 or 65C02
// fetches the operand's high byte only after those pushes, from &0121, which
// by then holds &01, so the JSR lands at &0140. An emulator that fetches both
// operand bytes first lands at &4340.
//
// The cycle order, from Visual 6502 (Rich Talbot-Watkins):
//   T0 opcode; T1 operand low byte; T2 stack read, discarded;
//   T3 write PCH; T4 write PCL; T5 operand high byte.
//
// References:
//   BigEd, "Tripping up emulators with a special JSR", Stardot, 2023-07-01,
//   https://stardot.org.uk/forums/viewtopic.php?p=397046#p397046
//   BigEd, "A truly self-modifying JSR", 6502.org forum.

#include <catch2/catch_test_macros.hpp>
#include <6502/6502.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

struct CycleRecord {
    uint16_t abus;
    uint8_t dbus;  // the value written, for a write
    uint8_t read;  // M6502ReadType value; 0 = write
};

// One CPU on 64K of RAM, which records every bus cycle of an instruction
// (as tests/test_6502_dead_cycles.cpp does).
class TestCpu {
public:
    explicit TestCpu(const M6502Config* config) {
        ram_.fill(0);
        M6502_Init(&cpu_, config);
    }

    ~TestCpu() { M6502_Destroy(&cpu_); }

    TestCpu(const TestCpu&) = delete;
    TestCpu& operator=(const TestCpu&) = delete;

    void plant(uint16_t addr, std::initializer_list<uint8_t> bytes) {
        for (uint8_t byte : bytes) ram_[addr++] = byte;
    }

    void set_pc(uint16_t pc) {
        cpu_.tfn = &M6502_NextInstruction;
        cpu_.pc.w = pc;
        // Enter the opcode fetch state; run_instruction records it as cycle 1.
        (*cpu_.tfn)(&cpu_);
    }

    void set_s(uint8_t s) { cpu_.s.b.l = s; }

    // Run one instruction from the opcode fetch set up, recording each cycle,
    // and stop with the next opcode fetch set up (its address is next_pc()).
    void run_instruction() {
        cycles_.clear();
        record_and_service();
        for (int safety = 0; safety < 20; ++safety) {
            (*cpu_.tfn)(&cpu_);
            if (M6502_IsAboutToExecute(&cpu_)) return;
            record_and_service();
        }
        FAIL("the instruction did not finish within 20 cycles");
    }

    const std::vector<CycleRecord>& cycles() const { return cycles_; }
    uint16_t next_pc() const { return cpu_.abus.w; }
    uint8_t s() const { return cpu_.s.b.l; }
    uint8_t ram(uint16_t addr) const { return ram_[addr]; }

private:
    void record_and_service() {
        cycles_.push_back({cpu_.abus.w, cpu_.dbus, cpu_.read});
        if (cpu_.read) {
            cpu_.dbus = ram_[cpu_.abus.w];
        } else {
            ram_[cpu_.abus.w] = cpu_.dbus;
        }
    }

    M6502 cpu_{};
    std::array<uint8_t, 65536> ram_{};
    std::vector<CycleRecord> cycles_;
};

struct Configuration {
    const char* name;
    const M6502Config* config;
};

// Every configuration a Beebium CPU policy names (CpuPolicy.hpp): the NMOS
// 6502 of the Model B and B+, the CMOS 65C02 of the Master's 65SC12 and the
// 65C02 coprocessors, and the Rockwell 65C02.
const Configuration CONFIGURATIONS[] = {
    {"NMOS 6502", &M6502_nmos6502_config},
    {"CMOS 65C02", &M6502_cmos6502_config},
    {"Rockwell 65C02", &M6502_rockwell65c02_config},
};

constexpr uint8_t JSR = 0x20;
constexpr uint8_t NOP = 0xEA;
constexpr uint8_t RTS = 0x60;
constexpr uint8_t WRITE = 0;

}  // namespace

TEST_CASE("BigEd's self-modifying JSR pushes onto its own operand before fetching its high byte",
          "[6502][jsr]") {
    for (const auto& configuration : CONFIGURATIONS) {
        DYNAMIC_SECTION(configuration.name) {
            TestCpu cpu(configuration.config);
            cpu.plant(0x011F, {JSR, 0x40, 0x43, NOP});  // JSR &4340: NOP
            cpu.plant(0x0140, {RTS});
            cpu.set_s(0x21);
            cpu.set_pc(0x011F);

            cpu.run_instruction();

            // It lands where the overwritten high byte sends it, not at &4340.
            CHECK(cpu.next_pc() == 0x0140);
            CHECK(cpu.s() == 0x1F);
            // The return address, &0121, is pushed over the operand.
            CHECK(cpu.ram(0x0121) == 0x01);
            CHECK(cpu.ram(0x0120) == 0x21);

            const auto& cycles = cpu.cycles();
            REQUIRE(cycles.size() == 6);
            CHECK(cycles[0].abus == 0x011F);  // T0: the opcode
            CHECK(cycles[0].read != WRITE);
            CHECK(cycles[1].abus == 0x0120);  // T1: the operand's low byte
            CHECK(cycles[1].read != WRITE);
            CHECK(cycles[2].abus == 0x0121);  // T2: the stack, read and discarded
            CHECK(cycles[2].read != WRITE);
            CHECK(cycles[3].abus == 0x0121);  // T3: PCH pushed
            CHECK(cycles[3].read == WRITE);
            CHECK(cycles[3].dbus == 0x01);
            CHECK(cycles[4].abus == 0x0120);  // T4: PCL pushed
            CHECK(cycles[4].read == WRITE);
            CHECK(cycles[4].dbus == 0x21);
            CHECK(cycles[5].abus == 0x0121);  // T5: the high byte, now &01
            CHECK(cycles[5].read != WRITE);

            // An RTS from there returns past the JSR, to the NOP at &0122.
            cpu.run_instruction();
            CHECK(cpu.next_pc() == 0x0122);
            CHECK(cpu.s() == 0x21);
        }
    }
}
