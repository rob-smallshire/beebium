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

// When the Master 128 takes an IRQ, against the Model B (#303). The bus
// trial disc's test 4 (tools/hardware-trials/master-bus, results from a real
// Master on 2026-11-30) found that a VIA's interrupt reaches the Master's
// CPU one 2 MHz cycle later than Beebium had it, with entry itself taking
// seven cycles. The test runs one program on both machines: User VIA timer
// 1 interrupts a NOP sled, entered after a pad of 2 or 3 cycles so that the
// two pads put the interrupt on opposite cycles of a NOP. One cycle late, the
// Master runs one NOP more than the Model B for one pad and the same number
// for the other. A whole extra cycle of entry would make no difference to
// the count; a two-cycle delay would add a NOP for both pads.

#include <beebium/Machines.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace beebium;

namespace {

constexpr uint16_t CODE = 0x0400;
constexpr uint16_t SLED = 0x0440;
constexpr uint16_t SLED_END = 0x04C0;
constexpr uint16_t HANDLER = 0x0500;

// The program: every interrupt source off but User VIA timer 1, one-shot,
// started with `latch`, then a pad (a NOP or a BIT zp), CLI and a NOP sled.
std::vector<uint8_t> program(uint8_t latch, bool three_cycle_pad) {
    std::vector<uint8_t> p = {
        0x78,                    // SEI
        0xA9, 0x7F,              // LDA #&7F
        0x8D, 0x4E, 0xFE,        // STA &FE4E: System VIA interrupts off
        0x8D, 0x6E, 0xFE,        // STA &FE6E: User VIA interrupts off
        0xA9, 0xC0,              // LDA #&C0
        0x8D, 0x6E, 0xFE,        // STA &FE6E: User VIA T1 on
        0xA9, 0x00,              // LDA #0
        0x8D, 0x6B, 0xFE,        // STA &FE6B: T1 one-shot
        0xA9, latch,             // LDA #latch
        0x8D, 0x64, 0xFE,        // STA &FE64
        0xA9, 0x00,              // LDA #0
        0x8D, 0x65, 0xFE,        // STA &FE65: start T1
    };
    // The pad comes after the write that starts the timer: that write waits
    // for the 1 MHz clock, which lines the CPU up with the timer again.
    if (three_cycle_pad) {
        p.insert(p.end(), {0x24, 0x70});  // BIT &70
    } else {
        p.push_back(0xEA);                // NOP
    }
    p.insert(p.end(), {
        0x58,                    // CLI
        0x4C, SLED & 0xFF, SLED >> 8,  // JMP SLED
    });
    return p;
}

// Plant the program in RAM and an all-NOP MOS whose IRQ vector is HANDLER,
// run to the handler, and count the sled's NOPs on the way.
template <typename MachineType>
int nops_before_irq(MachineType& machine, uint8_t latch, bool three_cycle_pad) {
    std::vector<uint8_t> mos(0x4000, 0xEA);
    mos[0x3FFC] = CODE & 0xFF;
    mos[0x3FFD] = CODE >> 8;
    mos[0x3FFE] = HANDLER & 0xFF;
    mos[0x3FFF] = HANDLER >> 8;
    machine.memory().load_mos(mos.data(), mos.size());
    machine.reset();
    const auto code = program(latch, three_cycle_pad);
    for (size_t i = 0; i < code.size(); ++i) {
        machine.write(static_cast<uint16_t>(CODE + i), code[i]);
    }
    for (uint16_t addr = SLED; addr < SLED_END; ++addr) machine.write(addr, 0xEA);
    machine.write(HANDLER, 0x40);  // RTI

    int nops = 0;
    for (int steps = 0; steps < 1000; ++steps) {
        machine.step_instruction();
        const uint16_t pc = machine.pc();
        if (pc == HANDLER) return nops;
        if (pc >= SLED && pc < SLED_END) ++nops;
    }
    FAIL("no IRQ");
    return -1;
}

}  // namespace

TEST_CASE("Master 128 takes a VIA's IRQ one 2 MHz cycle later than the Model B",
          "[master128][irq][timing]") {
    for (uint8_t latch : {uint8_t{10}, uint8_t{11}, uint8_t{20}}) {
        int extra[2] = {};
        for (int pad = 0; pad < 2; ++pad) {
            ModelB model_b;
            Master128 master;
            const int b = nops_before_irq(model_b, latch, pad == 1);
            const int m = nops_before_irq(master, latch, pad == 1);
            INFO("latch " << int{latch} << ", pad " << (pad + 2) << " cycles: Model B " << b
                          << " NOPs, Master " << m);
            CHECK(b > 0);
            extra[pad] = m - b;
        }
        INFO("latch " << int{latch});
        CHECK(extra[0] + extra[1] == 1);
        CHECK((extra[0] == 0 || extra[0] == 1));
    }
}
