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

// The Model B's VIA interrupt timing against measurements from real
// machines, and the hardware facts Kevin Edwards's Nightshade loader depends
// on (#327). The measurements are from the Stardot thread "Nightshade
// protection [technical]", https://stardot.org.uk/forums/viewtopic.php?t=696
// (posts by id, viewtopic.php?p=NNNN):
// - Tom Walker's timer test (p4855), run on a real Model B by BeebInC
//   (p4857, p4860);
// - BeebInC's 256-interrupt trace of both VIAs set up as Nightshade sets
//   them (p4832): his harness and the memory it left on a real Model B are
//   tests/assets/via/beebinc-p4832-program.hex and -real-dump.hex.
// The facts:
// - only pages &FC-&FE are on the 1 MHz bus (Advanced User Guide 28.5);
// - a VIA's interrupt reaches the 6502 one 2 MHz cycle late
//   (Machine::IRQ_INPUT_DELAY_CYCLES);
// - a VIA acts on an access at the end of its 1 MHz cycle, so a time-out
//   that an RMW's dummy write clears is still taken (p4947).

#include <catch2/catch_test_macros.hpp>

#include <beebium/Machines.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace beebium;

namespace {

std::vector<uint8_t> load_file(const std::filesystem::path& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A hex file of "AAAA: bb bb ..." lines, with '#' comments.
std::map<uint16_t, uint8_t> load_hex(const std::filesystem::path& filepath) {
    std::ifstream file(filepath);
    REQUIRE(file);
    std::map<uint16_t, uint8_t> bytes;
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::string address;
        in >> address;
        auto at = static_cast<uint16_t>(std::stoul(address, nullptr, 16));
        std::string byte;
        while (in >> byte) bytes[at++] = static_cast<uint8_t>(std::stoul(byte, nullptr, 16));
    }
    return bytes;
}

// A Model B with MOS 1.20 and BASIC, run until the MOS has settled.
void boot(ModelB& machine) {
    const std::filesystem::path rom_dirpath(BEEBIUM_ROM_DIR);
    auto mos = load_file(rom_dirpath / "acorn-mos_1_20.rom");
    auto basic = load_file(rom_dirpath / "bbc-basic_2.rom");
    REQUIRE(mos.size() == 16384);
    REQUIRE(basic.size() == 16384);
    machine.memory().load_mos(mos.data(), mos.size());
    machine.memory().load_sideways_rom(15, basic.data(), basic.size());
    machine.reset();
    for (int i = 0; i < 4'000'000; ++i) machine.step();
}

// Continue at `pc` from the next instruction boundary.
void jump_to(ModelB& machine, uint16_t pc) {
    while (!M6502_IsAboutToExecute(&machine.cpu())) machine.step();
    machine.cpu().tfn = &M6502_NextInstruction;
    machine.cpu().pc.w = pc;
}

// Run until an instruction at `pc` is about to execute, or `max_cycles`.
bool run_to(ModelB& machine, uint16_t pc, uint64_t max_cycles) {
    for (uint64_t i = 0; i < max_cycles; ++i) {
        machine.step();
        if (M6502_IsAboutToExecute(&machine.cpu()) && machine.cpu().abus.w == pc) return true;
    }
    return false;
}

}  // namespace

// The frame every machine shares (CpuBinding's is_1mhz_access_for): the
// MOS ROM's top page is read at 2 MHz, though its low address bits match
// SHEILA's 1 MHz registers, on the Model B family and on the Master alike.
TEST_CASE("Only pages FC to FE can wait for the 1 MHz clock, on the Model B and the Master",
          "[bus][stretch]") {
    const auto model_b = std::make_unique<ModelBHardware>();
    const auto master = std::make_unique<Master128Hardware>();
    for (uint16_t addr : {0xFC00, 0xFDFF, 0xFE00, 0xFE40, 0xFE7F}) {
        INFO("address &" << std::hex << addr);
        CHECK(is_1mhz_access_for(*model_b, addr));
        CHECK(is_1mhz_access_for(*master, addr));
    }
    for (uint16_t addr : {0x0000, 0xC000, 0xFBFF, 0xFF00, 0xFF1F, 0xFF40, 0xFF7F, 0xFFC0, 0xFFDF,
                          0xFFFF}) {
        INFO("address &" << std::hex << addr);
        CHECK_FALSE(is_1mhz_access_for(*model_b, addr));
        CHECK_FALSE(is_1mhz_access_for(*master, addr));
    }
}

// Tom Walker's test, as posted: System VIA T1 at &0040, continuous, interrupts
// a loop that reads T1C-L (acknowledging T1) and stores it. The handler,
// reached through the MOS and IRQ1V, notes X at the first interrupt in &4004
// and stops at the next one taken, noting X in &4005. On a real Model B the
// first and third interrupts are taken and the second, which times out during
// the read that acknowledges it, is skipped: &07 and &14 (p4857, p4860).
TEST_CASE("Tom Walker's T1 test takes the first and third interrupts, as a real Model B does",
          "[via][irq][timing]") {
    ModelB machine;
    boot(machine);
    const uint8_t program[] = {
        0x78,              // &3000 SEI
        0xA9, 0x7F,        //       LDA #&7F
        0x8D, 0x6D, 0xFE,  //       STA &FE6D
        0x8D, 0x4D, 0xFE,  //       STA &FE4D
        0xA9, 0x30,        //       LDA #>IRQROUT
        0x8D, 0x05, 0x02,  //       STA &205
        0xA9, 0x36,        //       LDA #<IRQROUT
        0x8D, 0x04, 0x02,  //       STA &204
        0xA9, 0x40,        //       LDA #&40
        0x8D, 0x44, 0xFE,  //       STA &FE44
        0xA9, 0x00,        //       LDA #0
        0x8D, 0x45, 0xFE,  //       STA &FE45
        0xA9, 0x01,        //       LDA #1
        0x8D, 0x00, 0x40,  //       STA &4000
        0xA9, 0xC0,        //       LDA #&C0
        0x8D, 0x4D, 0xFE,  //       STA &FE4D
        0xA2, 0x00,        //       LDX #0
        0x58,              //       CLI
        0xAD, 0x44, 0xFE,  // &302A .LOOP LDA &FE44
        0x9D, 0x00, 0x41,  //       STA &4100,X
        0xE8,              //       INX
        0xD0, 0xF7,        //       BNE LOOP
        0x4C, 0x33, 0x30,  // &3033 .INF JMP INF
        0xAD, 0x44, 0xFE,  // &3036 .IRQROUT LDA &FE44
        0xCE, 0x00, 0x40,  //       DEC &4000
        0xF0, 0x06,        //       BEQ FIRST
        0x8E, 0x05, 0x40,  //       STX &4005
        0x4C, 0x41, 0x30,  // &3041 .INF2 JMP INF2
        0x8E, 0x04, 0x40,  // &3044 .FIRST STX &4004
        0x40,              //       RTI
    };
    for (size_t i = 0; i < sizeof program; ++i) {
        machine.write(static_cast<uint16_t>(0x3000 + i), program[i]);
    }
    jump_to(machine, 0x3000);
    REQUIRE(run_to(machine, 0x3041, 200'000));
    CHECK(machine.read(0x4004) == 0x07);
    CHECK(machine.read(0x4005) == 0x14);
}

namespace {

struct RorOnT2Result {
    int interrupts;     // taken
    uint8_t ifr;        // IFR as the handler found it
    uint8_t stacked_pc_low;
};

// Nightshade's &0D1B-&0D20, CPX &FE48 : ROR &FE49, after CLI : NOP : NOP,
// with System T2 started at `t2_latch` (one-shot, its only interrupt). The
// IRQ vector goes straight to a handler that notes IFR and the stacked PC.
RorOnT2Result ror_on_t2(uint8_t t2_latch) {
    constexpr uint16_t CODE = 0x0400;
    constexpr uint16_t HANDLER = 0x0500;
    ModelB machine;
    std::vector<uint8_t> mos(0x4000, 0xEA);
    mos[0x3FFC] = CODE & 0xFF;
    mos[0x3FFD] = CODE >> 8;
    mos[0x3FFE] = HANDLER & 0xFF;
    mos[0x3FFF] = HANDLER >> 8;
    machine.memory().load_mos(mos.data(), mos.size());
    machine.reset();
    const std::vector<uint8_t> program = {
        0x78,              // SEI
        0xA9, 0x7F,        // LDA #&7F
        0x8D, 0x4E, 0xFE,  // STA &FE4E: System VIA interrupts off
        0x8D, 0x6E, 0xFE,  // STA &FE6E: User VIA interrupts off
        0xA9, 0xA0,        // LDA #&A0
        0x8D, 0x4E, 0xFE,  // STA &FE4E: System T2 on
        0xA9, 0x00,        // LDA #0
        0x8D, 0x4B, 0xFE,  // STA &FE4B: T2 one-shot
        0xA9, t2_latch,    // LDA #t2_latch
        0x8D, 0x48, 0xFE,  // STA &FE48
        0xA9, 0x00,        // LDA #0
        0x8D, 0x49, 0xFE,  // STA &FE49: start T2
        0x58,              // CLI
        0xEA, 0xEA,        // NOP : NOP
        0xEC, 0x48, 0xFE,  // CPX &FE48
        0x6E, 0x49, 0xFE,  // ROR &FE49
        0x4C, 0x26, 0x04,  // &0426 JMP &0426
    };
    for (size_t i = 0; i < program.size(); ++i) {
        machine.write(static_cast<uint16_t>(CODE + i), program[i]);
    }
    const uint8_t handler[] = {
        0xAD, 0x4D, 0xFE,  // LDA &FE4D
        0x85, 0x80,        // STA &80: IFR on entry
        0xBA,              // TSX
        0xBD, 0x02, 0x01,  // LDA &0102,X
        0x85, 0x83,        // STA &83: the stacked PC's low byte
        0xE6, 0x82,        // INC &82: interrupts taken
        0x4C, 0x0D, 0x05,  // JMP &050D
    };
    for (size_t i = 0; i < sizeof handler; ++i) {
        machine.write(static_cast<uint16_t>(HANDLER + i), handler[i]);
    }
    machine.write(0x82, 0);
    for (int i = 0; i < 400; ++i) machine.step_instruction();
    return {machine.read(0x82), machine.read(0x80), machine.read(0x83)};
}

}  // namespace

// T2 at &0007 times out during the ROR's read. The ROR writes T2C-H twice,
// and the first write (the unmodified value) clears T2's flag, but the 6522
// acts on it only at the end of its 1 MHz cycle: IRQ is still asserted when
// the 6502 samples it before the final write, so the interrupt is taken, and
// the handler finds IFR without the flag. Tom Walker: "a timer 2 interrupt
// occurs just as the 6502 writes to the timer high register - the IFR is
// cleared, but the interrupt is taken anyway!" (p4947). jsbeeb takes it the
// same way.
TEST_CASE("A T2 time-out during ROR on T2C-H is taken although the write clears IFR",
          "[via][irq][timing]") {
    const auto result = ror_on_t2(0x07);
    REQUIRE(result.interrupts == 1);          // taken
    CHECK(result.stacked_pc_low == 0x26);     // straight after the ROR
    CHECK((result.ifr & 0xA0) == 0);          // with no flag to say why
}

// T2 at &0008 times out a tick later, on the ROR's first write. A write to
// T2C-H on the tick T2 times out does not clear its flag (jsbeeb's justhit,
// Via6522's t2_timeout), so the flag survives that write and the final write,
// a tick later, clears it; the interrupt, seen before the final write, is
// still taken. There is no hardware data for this case; Beebium does what
// jsbeeb does, case for case, over T2 latches 2-23 and pads of 0-2 NOPs.
TEST_CASE("A T2 time-out on ROR's first write to T2C-H is taken and the final write clears IFR",
          "[via][irq][timing]") {
    const auto result = ror_on_t2(0x08);
    REQUIRE(result.interrupts == 1);
    CHECK(result.stacked_pc_low == 0x26);
    CHECK((result.ifr & 0xA0) == 0);
}

// BeebInC's harness (p4832) sets both VIAs up as Nightshade's loader does,
// loops CLI : SEI : INC &7C00, and for 256 interrupts logs the stacked PC and
// all four counters from its handler. On a real Model B, the same over five
// runs, every interrupt is taken after the SEI (&4070) and the counters are
// as recorded in tests/assets/via.
TEST_CASE("BeebInC's 256-interrupt VIA trace matches a real Model B's",
          "[via][irq][timing]") {
    const std::filesystem::path assets_dirpath =
        std::filesystem::path(BEEBIUM_TEST_ASSETS_DIR) / "via";
    const auto program = load_hex(assets_dirpath / "beebinc-p4832-program.hex");
    const auto real = load_hex(assets_dirpath / "beebinc-p4832-real-dump.hex");
    REQUIRE(program.size() == 0x132);
    REQUIRE(real.size() == 0xA00);

    ModelB machine;
    boot(machine);
    for (const auto& [address, value] : program) machine.write(address, value);
    const uint8_t caller[] = {0x20, 0x00, 0x40, 0x4C, 0x03, 0x3F};  // JSR &4000 : JMP &3F03
    for (size_t i = 0; i < sizeof caller; ++i) {
        machine.write(static_cast<uint16_t>(0x3F00 + i), caller[i]);
    }
    jump_to(machine, 0x3F00);
    REQUIRE(run_to(machine, 0x3F03, 40'000'000));

    int mismatches = 0;
    for (const auto& [address, value] : real) {
        if (machine.read(address) != value) {
            if (++mismatches <= 8) {
                UNSCOPED_INFO("&" << std::hex << address << ": real &" << int{value}
                                  << ", Beebium &" << int{machine.read(address)});
            }
        }
    }
    CHECK(mismatches == 0);
}
