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

// A 32016 board as the shared layers see it: the Tube side (Tube32016), the debugger (Debug32016)
// and the extension (Extension32016) run any board through this interface, so two boards share
// them. Acorn made two: the 32016 Co-Processor (Board.hpp, this plugin) and the Cambridge
// Workstation's larger board (the acorn-acw-32016-coprocessor plugin). What differs between them is
// the address decoding, which a board implements as ns32k::Memory, and a short list of facts, its
// BoardProfile.

#pragma once

#include "ns32k/Bus.hpp"
#include "ns32k/Cpu.hpp"

#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

// The Tube chip as a board sees it: eight registers, numbered 0 to 7 as the chip numbers them.
// An interface, so a board needs nothing from Beebium: Tube32016 implements it over Beebium's own
// TubeUla, and the tests put a stand-in here.
class TubePort {
public:
    virtual ~TubePort() = default;
    // A read or write of one register, with the chip's side effects (a read takes the byte, so it
    // can move a FIFO and change PIRQ/PNMI).
    virtual uint8_t read(int reg) = 0;
    virtual void write(int reg, uint8_t value) = 0;
    // The debugger's look at a register, which must change nothing. A stand-in that cannot look
    // shows the undriven byte.
    virtual uint8_t peek(int reg) const {
        (void)reg;
        return 0xFF;
    }
};

// Told of each data cycle as a board performs it, for the debugger's watchpoints. An interface, so
// that a board needs nothing from the debugger: Debug32016 implements it.
class DataWatch {
public:
    virtual ~DataWatch() = default;
    // `value` is what was read or written, right-justified as ns32k::Memory has it.
    virtual void data_cycle(const ns32k::BusCycle& cycle, uint16_t value) = 0;
};

// The facts about a board that the shared layers need beyond its decoding.
struct BoardProfile {
    // The CPU clock in MHz. The crystal is twice it, and Tube32016 counts the crystal's ticks
    // against the 2 MHz host: 6 MHz is three CPU clocks a host cycle, 10 MHz five.
    int clock_mhz = 6;
    // The refresh interval and the wait states on every bus cycle, in CPU clocks, for the core's Bus.
    ns32k::BoardTiming timing = ns32k::kAcorn32016Board;
    // The chips' behaviour switches, the FPU's presence among them.
    ns32k::CpuOptions cpu;
};

// A board: the memory the core drives one bus cycle at a time, the ROM, RAM and boot latch, and
// the debugger's side-effect-free access.
class Ns32016Board : public ns32k::Memory {
public:
    // The ROM image's size: Pandora, two 27128 EPROMs side by side, 32 KB, on both boards.
    static constexpr uint32_t kRomBytes = 0x8000;

    virtual BoardProfile profile() const = 0;

    // The ROM image (32 KB), from the file the rom setting names, or from `path`; false if the file
    // is missing or not 32 KB. set_rom gives an image directly, for tests.
    virtual bool load_rom() = 0;
    bool load_rom(const std::string& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return false;
        std::vector<uint8_t> image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (image.size() != kRomBytes) return false;
        rom_ = std::move(image);
        return true;
    }
    void set_rom(std::vector<uint8_t> image) { rom_ = std::move(image); }

    // Power-on fills RAM with zeros (the real contents are indeterminate [I]) and resets. reset sets
    // the boot latch again; DRAM keeps its contents.
    virtual void power_on() = 0;
    virtual void reset() = 0;

    // The debugger's side-effect-free read of one byte at a CPU address, and its write of one byte,
    // which lands only where the CPU could store it (RAM) and is false otherwise.
    virtual uint8_t peek(uint32_t address) const = 0;
    virtual bool poke(uint32_t address, uint8_t value) = 0;

    // State the debugger and the tests read.
    virtual bool booting() const = 0;
    virtual uint32_t ram_bytes() const = 0;
    virtual uint8_t peek_ram(uint32_t offset) const = 0;
    virtual void poke_ram(uint32_t offset, uint8_t value) = 0;

    // The board calls this, if set, just after a Tube register is read or written, with the cycle's
    // clock, so that Tube32016 can resample PIRQ and PNMI and tell the core. Empty in the board
    // suites.
    void on_tube_access(std::function<void(ns32k::Clock)> observer) { tube_observer_ = std::move(observer); }
    // Who is told of data cycles; null, as it starts, for nobody.
    void set_data_watch(DataWatch* watch) { data_watch_ = watch; }

protected:
    void tube_accessed(ns32k::Clock clock) {
        if (tube_observer_) tube_observer_(clock);
    }
    DataWatch* data_watch() const { return data_watch_; }
    const std::vector<uint8_t>& rom() const { return rom_; }

private:
    std::vector<uint8_t> rom_;  // 32 KB when loaded.
    std::function<void(ns32k::Clock)> tube_observer_;
    DataWatch* data_watch_ = nullptr;
};

// Makes a board that reaches the Tube chip through the given port. Tube32016 calls it once, with
// itself as the port.
using BoardFactory = std::function<std::unique_ptr<Ns32016Board>(TubePort&)>;
