// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#pragma once

#include <array>
#include "Bus.hpp"
#include "Step.hpp"
#include "Timing.hpp"

namespace ns32k::testing {

// Times instructions from Step records alone: the whole of ns32k_probe/timing/chip.py's Chip, over
// the same Bus and the same costs as the core. It shows that those are right without the core, and
// afterwards that the core drives them in the right order.
class Replay {
public:
    // RETI's accesses in the Python model: the three that it pops, and the module's SB.
    static constexpr int kRetiAccesses = 4;

    // `table` is the chips' clocks: kRevisionKD, or another revision's.
    explicit Replay(const BoardTiming& board, uint32_t start_address = 0,
                    const clocks::Table& table = clocks::kRevisionKD)
        : bus_(board, start_address), clocks_(&table) {}

    void run(const Step& step);
    Clock time() const { return bus_.time(); }
    // How many costs stood in for one that was never measured.
    int unmeasured() const { return unmeasured_; }

private:
    void wait(int clocks) { bus_.wait(clocks); }
    void wait(const Cost& cost);
    Clock data(uint32_t address, int size, bool is_write);
    void read(uint32_t address, int size);
    void write(uint32_t address, int size);
    void displacement(int length);
    void address(const Operand& operand);
    void operands(const Step& step);
    void store(const Step& step);
    void implied(const Step& step);
    void accesses(const Step& step);
    void control(const Step& step);
    void trap(const Step& step);
    void registers(const Step& step);
    void integer(const Step& step);
    void bits(const Step& step);
    void block(const Step& step);
    void string(const Step& step);
    void floating(const Step& step);

    Bus bus_;
    const clocks::Table* clocks_;
    bool was_long_ = false;
    int unmeasured_ = 0;
};

}  // namespace ns32k::testing
