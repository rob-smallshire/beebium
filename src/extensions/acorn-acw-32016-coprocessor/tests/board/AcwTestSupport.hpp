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

// Shared support for the Workstation board suite: a stand-in Tube chip that records which registers
// were strobed, and the bus cycles the board is asked about.

#pragma once

#include "AcwBoard.hpp"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

class FakeTube : public TubePort {
public:
    std::array<uint8_t, 8> value{};  // What each register returns on a read.
    std::vector<int> reads;
    std::vector<std::pair<int, uint8_t>> writes;

    uint8_t read(int reg) override {
        reads.push_back(reg);
        return value[static_cast<size_t>(reg)];
    }
    void write(int reg, uint8_t v) override { writes.push_back({reg, v}); }
    uint8_t peek(int reg) const override { return value[static_cast<size_t>(reg)]; }
};

inline ns32k::BusCycle read_cycle(uint32_t address, uint8_t size = 1,
                                  ns32k::BusStatus status = ns32k::BusStatus::Data) {
    return ns32k::BusCycle{address, size, false, status, 0};
}
inline ns32k::BusCycle write_cycle(uint32_t address, uint8_t size = 1,
                                   ns32k::BusStatus status = ns32k::BusStatus::Data) {
    return ns32k::BusCycle{address, size, true, status, 0};
}

// Pandora's first write, to the links, clears the boot latch.
inline void clear_boot_latch(AcwBoard& board) { board.write(write_cycle(0xF90000), 0); }
