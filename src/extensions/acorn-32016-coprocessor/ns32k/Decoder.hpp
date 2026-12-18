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

#pragma once

#include <array>
#include <array>
#include <cstdint>
#include <span>

#include "Step.hpp"

namespace ns32k {

// What a displacement is added to. 0 to 7 are the general registers.
enum class Base : uint8_t { R0, R1, R2, R3, R4, R5, R6, R7, FP, SP, SB, PC };

// A general operand as it is encoded, before any register is read.
struct GeneralOperand {
    Mode mode = Mode::Register;
    Access access = Access::Read;
    uint8_t size = 0;               // bytes
    bool is_float = false;          // a register is F, not R
    Base base = Base::R0;           // the register; or what Relative and MemoryRelative start from
    uint8_t scale = 0;              // 1, 2, 4 or 8, or 0 if it has no index
    uint8_t index = 0;              // the index register
    std::array<int32_t, 2> displacements{};
    std::array<uint8_t, 2> displacement_sizes{};
    uint64_t constant = 0;          // for Immediate
};

// The longest is 3 bytes of basic instruction, 2 of index, two operands of 8, then a byte and a
// displacement.
inline constexpr size_t kMaxInstructionBytes = 32;

struct Instruction {
    Operation operation = Operation::Undefined;
    // For Undefined: a code of format 11 that reaches the FPU, which refuses it (MEASURED: PROBE6).
    bool refused_by_fpu = false;
    // The undefined length 10 in format 7: the operands are found, but nothing changes.
    bool is_inert = false;
    uint8_t basic = 1;              // bytes of the basic instruction and the index bytes
    uint8_t length = 1;             // bytes altogether
    uint8_t size = 0;               // the integer length, in bytes
    uint8_t float_size = 0;         // 4, 8 or 0
    uint8_t operand_count = 0;
    std::array<GeneralOperand, 2> operands{};       // in the order encoded, which is that written
    // The field of the basic instruction that holds no general operand: a quick constant, a
    // condition, a processor or general register, string options or a configuration list.
    uint8_t field = 0;
    uint8_t implied_count = 0;
    std::array<uint8_t, 2> implied_sizes{};         // the constant, if any, then the displacement
    uint8_t constant = 0;           // a register list, or an offset and length
    int32_t displacement = 0;

    int quick() const { return (field ^ 8) - 8; }   // the field as a signed constant
};

// Decodes the instruction at the start of `bytes`, which must hold kMaxInstructionBytes. Anything
// that the processor refuses is Undefined, whatever CFG says of the coprocessors.
Instruction decode(std::span<const uint8_t, kMaxInstructionBytes> bytes);

}  // namespace ns32k
