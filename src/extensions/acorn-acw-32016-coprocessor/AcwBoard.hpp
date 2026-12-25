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

// The Cambridge Workstation's 32016 board: address decoding, the boot latch, the RAM banks, the
// configuration links and the Tube window, as an Ns32016Board, the interface the shared Tube side
// runs. docs/discussion/acw-32016-board.md is the specification, cited by section; the evidence
// labels are AcwOptions.hpp's.
//
// After booting [T; section a]:
//   000000-3FFFFF  RAM, A23 and A22 both low; eight 512 KB banks by A19 to A21, once, no repeats.
//                  A bank not fitted reads the pull-up packs' byte; a write to it is lost.
//   400000-EFFFFF  nothing: a write is lost, a read finds the bus undriven.
//   F00000-FFFFFF  A23 to A20 all high enable IC7, whose select inputs are A16 to A18; A19 is not
//                  decoded, so each device appears twice:
//                    000 ROM, F00000 and F80000 (the 32 KB image repeating in its 64 KB)
//                    001 configuration links, F10000 and F90000 (reads only)
//                    010 to 110 nothing
//                    111 Tube, F70000 and FF0000 (A1 to A3, sixteen bytes repeating)
// While booting the ROM answers at every address, repeating every 32 KB [T; section a].
//
// The Tube's decoding has no ST3 [T, high; section e], so the interrupt acknowledge cycle at FFFF00
// and RETI's end-of-interrupt cycle at FFFE00 select the Tube, and with A1 to A3 zero read register
// 1's status byte (register 0 here) instead of the undriven byte. The core takes the cascaded-vector
// path only for a byte from F0 to FF, which the status byte reaches only with its P bit set, so on
// this board RETI follows the shorter path from the data it reads [I, low to medium].

#pragma once

#include "AcwOptions.hpp"
#include "Ns32016Board.hpp"

#include <cstdint>
#include <memory>
#include <vector>

class AcwBoard : public Ns32016Board {
public:
    static constexpr uint32_t kRamLimit = 0x400000;  // A23 and A22 both low.

    enum class Device { Ram, EmptyBank, Rom, Config, Tube, None };
    // The device an address selects, and the byte offset within RAM or ROM or the Tube register (0
    // to 7). Meaningless for EmptyBank, Config and None.
    struct Decoded {
        Device device = Device::None;
        uint32_t offset = 0;
    };

    AcwBoard(const AcwOptions& options, TubePort& tube);

    // Ns32016Board.
    BoardProfile profile() const override;
    bool load_rom() override { return Ns32016Board::load_rom(opt_.rom); }
    using Ns32016Board::load_rom;
    void power_on() override;
    void reset() override;
    uint8_t peek(uint32_t address) const override;
    bool poke(uint32_t address, uint8_t value) override;
    bool booting() const override { return boot_latch_; }
    uint32_t ram_bytes() const override { return opt_.ram_bytes(); }
    uint8_t peek_ram(uint32_t offset) const override { return ram_[offset]; }
    void poke_ram(uint32_t offset, uint8_t value) override { ram_[offset] = value; }

    // The decoding, with no side effect, from the boot latch, the address and whether the cycle
    // writes (the links answer reads only). The status plays no part on this board. Public so the
    // board suite can table it.
    Decoded decode(uint32_t address, ns32k::BusStatus status, bool is_write) const;

    // ns32k::Memory.
    ns32k::CycleTraits traits(uint32_t address, ns32k::BusStatus status, bool is_write) const override;
    uint16_t read(const ns32k::BusCycle& cycle) override;
    void write(const ns32k::BusCycle& cycle, uint16_t value) override;
    void fetch(uint32_t address, std::span<uint8_t> bytes) const override;

    uint8_t config_byte() const { return opt_.links; }

private:
    static int tube_register(uint32_t address) { return (address >> 1) & 7; }
    // The byte a memory device gives at an address (RAM, an empty bank, the ROM, the links or
    // nothing); the Tube is never read through here, so this has no side effect.
    uint8_t memory_byte(const Decoded& d) const;
    uint16_t read_tube(const ns32k::BusCycle& cycle, int reg);

    const AcwOptions opt_;
    TubePort& tube_;
    std::vector<uint8_t> ram_;  // Sized to the fitted RAM.
    bool boot_latch_ = true;    // While set, the ROM answers at every address.
};

// Makes the Workstation's board for these switches, for Tube32016.
inline BoardFactory acw_board(const AcwOptions& options) {
    return [options](TubePort& tube) { return std::make_unique<AcwBoard>(options, tube); };
}
