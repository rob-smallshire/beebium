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
#include <cstdint>
#include <string_view>

#include "Step.hpp"
#include "Timings.hpp"

namespace ns32k {

// The clocks that the chips spend inside an instruction, apart from finding, reading and writing its
// operands: the rules of ns32k_probe/timing/chip.py, over the table in Timings.hpp.

// Every rule that stands in where the probes measured nothing (the design's section 4.3).
inline constexpr std::string_view kUnmeasuredPaths[] = {
    "trace", "NMI", "INT", "inert", "DIA", "WAIT", "BICPSRi.4",
    "operation.form", "float.operation", "FPU.trap", "divide.trap", "trap",
    "MOVSi.stopped", "MOVSi.options.stopped", "MOVST.stopped", "CMPST.stopped", "SKPST.stopped",
};

// One of them, or none. A name that is not in the table does not compile, so the table is complete.
class UnmeasuredPath {
public:
    constexpr UnmeasuredPath() = default;
    consteval explicit UnmeasuredPath(const char* name) : name_(name) {
        for (const std::string_view known : kUnmeasuredPaths) {
            if (known == name_) return;
        }
        throw "not in kUnmeasuredPaths";
    }
    constexpr bool empty() const { return name_.empty(); }
    constexpr std::string_view name() const { return name_; }

private:
    std::string_view name_;
};

// An internal cost. `unmeasured` names the rule that stood in for a measurement; otherwise it is empty.
struct Cost {
    // Constructors, not an aggregate: MSVC 19.44 does not accept a consteval call among an
    // aggregate's initialisers.
    constexpr Cost() = default;
    constexpr Cost(int clock_count, UnmeasuredPath path = {}) : clocks(clock_count), unmeasured(path) {}

    int clocks = 0;
    UnmeasuredPath unmeasured{};
};

// Which operands are in memory: none, none but with a constant, the source alone, the destination
// alone, or both.
enum class Form : uint8_t { Register, Immediate, Load, Store, Memory };
Form form(const Step& step);

// The operations that take a clock more after a shorter one (clocks::long_after_short).
bool is_long(Operation operation);
bool is_shift(Operation operation);
bool is_divide(Operation operation);

// An integer instruction's own work, between its last operand and its store. Not for bits, fields,
// CHECKi, MOVSUi, blocks, strings, or anything that breaks the sequence.
Cost integer_cost(const clocks::Table& c, const Step& step);

// What the NS32081 takes over an operation, without the passing of operands.
Cost float_cost(const clocks::Table& c, const Step& step);

// RETI's work besides its bus cycles. The Python model leaves out what RETI reads of the interrupt
// controllers, so its RETI_before has those clocks as well. INFERRED: nothing answers on Acorn's board, and
// the vector is FF, which names a cascaded controller. So there are two end-of-interrupt cycles and a
// double word of the table: four bus cycles. What is left is four clocks more than RETT's, the difference in
// ISR Appendix B.
constexpr int reti_clocks(const clocks::Table& c) { return c.RETI_before - 4 * 4; }
static_assert(reti_clocks(clocks::kRevisionKD) == clocks::kRevisionKD.RETT_before + 4);
static_assert(reti_clocks(clocks::kRevisionRE) == clocks::kRevisionRE.RETT_before + 4);

// The trap that an instruction takes before it has changed anything, up to its first push.
Cost trap_cost(const clocks::Table& c, Operation operation);

// The costs of a string instruction. `next` follows each element but one that ends the string early.
struct StringCosts {
    int base;
    int element;
    int next;
    Cost stopped;
    int zero;           // in place of everything, when R0 is 0
};
StringCosts string_costs(const clocks::Table& c, Operation operation, bool has_options);

}  // namespace ns32k
