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

#include <cstdint>

#include "Cpu.hpp"
#include "Step.hpp"

namespace ns32k {

// TT, the FSR's lowest field: what the last instruction found (DOC: ISR 2-14).
enum class FloatException : uint8_t {
    None, Underflow, Overflow, DivideByZero, IllegalInstruction, InvalidOperation, Inexact,
};

// What the NS32081 makes of an instruction.
struct FloatResult {
    uint64_t value = 0;         // the result's bits: a float, or an integer cut to its length
    uint32_t fsr = 0;           // afterwards, whether it traps or not
    bool traps = false;         // then nothing but the FSR changes
    int order = 0;              // CMPf: -1, 0 or 1 as the first is less, equal or greater
};

// An instruction to run. Sizes are in bytes. `source` and `dest` are the operands' bits; the source of
// MOVif is sign-extended. For CMPf, `dest` is the second operand. LFSR and SFSR do not come here.
struct FloatInstruction {
    Operation operation;
    uint8_t source_size = 4;
    uint8_t dest_size = 4;
    uint64_t source = 0;
    uint64_t dest = 0;
};

FloatResult run_float(const FloatInstruction& instruction, uint32_t fsr, const CpuOptions& options);

// Infinities, NaNs and denormals, which every instruction but MOVf refuses (DOC: ISR 3-13).
bool is_reserved_operand(uint64_t bits, int size);

}  // namespace ns32k
