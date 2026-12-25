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

// The Acorn 32016 Co-Processor's board: address decoding, the boot latch, the ROM and RAM repeats,
// the configuration links and the Tube window, as ns32k::Memory, the interface the NS32016 core
// calls for every bus cycle. docs/discussion/ns32016-coprocessor-design.md section 3.3 and
// the timing research behind ns32k-probe (its analysis of the board, section 2) are the specification;
// each behaviour below names its source with that project's evidence labels ([M] measured,
// [R] from the ROM, [T] traced on the circuit diagram, [D] documented, [I] inferred, [G] a guess).
//
// Board bridges the chips (ns32k/, which know nothing of Beebium) and the Tube (Beebium's TubeUla,
// reached through the TubePort interface of Ns32016Board.hpp, so the board itself needs nothing
// from Beebium and the tests can put a stand-in here). The refresh counter and the bus timing belong to the core's
// ns32k::Bus, not here; the board only decides what each address selects and what it reads or
// writes, and how many extra clocks a Tube cycle costs.

#pragma once

#include "Ns32016Board.hpp"
#include "Options.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The board. It implements ns32k::Memory, so the core drives it one bus cycle at a time, and
// Ns32016Board, so the shared Tube side and debugger run it.
class Board : public Ns32016Board {
public:

    // Which device an address selects.
    enum class Device { Ram, Rom, Config, Tube, None };
    // The result of decoding one address: the device, and the byte offset within RAM or ROM, or the
    // Tube register number (0 to 7). Meaningless for Config and None.
    struct Decoded {
        Device device = Device::None;
        uint32_t offset = 0;
    };

    // Memory for the switches in `options`, reaching the Tube chip through `tube`. It starts as a
    // reset leaves it: the boot latch set, RAM zero.
    Board(const Options& options, TubePort& tube);

    // Ns32016Board: the clock, the bus timing and the chips' switches; the ROM from the rom
    // setting; power-on and reset.
    BoardProfile profile() const override;
    bool load_rom() override { return Ns32016Board::load_rom(opt_.rom); }
    using Ns32016Board::load_rom;
    void power_on() override;
    void reset() override;

    // The address decode, with no side effect: the equations of design 3.3, using the current boot
    // latch, the cycle's status (for ST3 and the acknowledge rule) and whether it is a write (the
    // links answer reads only). Public so the board suite can table it.
    Decoded decode(uint32_t address, ns32k::BusStatus status, bool is_write) const;

    // ns32k::Memory.
    ns32k::CycleTraits traits(uint32_t address, ns32k::BusStatus status, bool is_write) const override;
    uint16_t read(const ns32k::BusCycle& cycle) override;
    void write(const ns32k::BusCycle& cycle, uint16_t value) override;
    void fetch(uint32_t address, std::span<uint8_t> bytes) const override;

    // The debugger's side-effect-free read of one byte (Debug32016 uses it; ns32k::Memory has no
    // peek by design). The Tube window is read through TubePort::peek.
    uint8_t peek(uint32_t address) const override;
    // The debugger's write of one byte at a CPU address, with no timing and no boot-latch effect:
    // it lands only where the CPU could store it, which on this board is RAM; false otherwise (the
    // ROM, the links, the Tube and undriven space), so the debugger reports a refused write.
    bool poke(uint32_t address, uint8_t value) override;

    // State the tests and the debugger read. The data watch (Ns32016Board::set_data_watch) is told
    // of data cycles only: instruction fetches are not, and neither are the interrupt acknowledge
    // cycles, which select no device on this board.
    bool booting() const override { return boot_latch_; }
    uint32_t ram_bytes() const override { return fitted_bytes_; }
    uint8_t peek_ram(uint32_t offset) const override { return ram_[offset]; }
    void poke_ram(uint32_t offset, uint8_t value) override { ram_[offset] = value; }
    // The configuration links' byte, F90000: links H (FPU) and G (MMU) as drawn, spare bits
    // undriven [T, G].
    uint8_t config_byte() const;

private:
    // Where an address lands in RAM (A20 to A22 ignored, then wrapped to the fitted size) and the
    // Tube register it selects (A1 to A3 only, so the 16 bytes repeat).
    uint32_t ram_offset(uint32_t address) const { return address & (fitted_bytes_ - 1); }
    static int tube_register(uint32_t address) { return (address >> 1) & 7; }
    // The byte an instruction fetch sees, boot overlay included; no side effect.
    uint8_t fetch_byte(uint32_t address) const;
    // What the selected device gives for a read, its side effects included.
    uint16_t read_device(const ns32k::BusCycle& cycle);
    // One read or write of the Tube window, with the lane rules of design 3.3.
    uint16_t read_tube(const ns32k::BusCycle& cycle, int reg);
    void write_tube(const ns32k::BusCycle& cycle, int reg, uint16_t value);
    // A word of undriven lanes, for anything no device answers.
    uint16_t undriven_word(uint8_t size) const;

    const Options opt_;
    TubePort& tube_;
    std::vector<uint8_t> ram_;  // Sized to the fitted RAM.
    uint32_t fitted_bytes_;
    bool boot_latch_ = true;    // While set, RAM is off and the ROM answers wherever A19 is low.

    // The links as the board was drawn: link H made (FPU present), link G open (no MMU) [T]. Named
    // here so a future board with other links changes one line; Pandora V2.00 never reads them [R].
    static constexpr bool kLinkFpu = true;
    static constexpr bool kLinkMmu = false;
};

// Makes the co-processor's board for these switches, for Tube32016 (which passes itself as the
// Tube port).
inline BoardFactory coprocessor_board(const Options& options) {
    return [options](TubePort& tube) { return std::make_unique<Board>(options, tube); };
}
