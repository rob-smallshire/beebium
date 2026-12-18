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
#include <optional>
#include <string_view>

#include "Bus.hpp"

namespace ns32k {

// Every instruction family of the NS32016, NS32081 and NS32082, named as in the NS32000 Guide's
// instructions.tsv. A lower-case suffix stands for a length or condition chosen by the programmer.
enum class Operation : uint8_t {
    Undefined,
    ABSf, ABSi, ACBi, ADDCi, ADDf, ADDi, ADDPi, ADDQi, ADDR, ADJSPi, ANDi, ASHi, Bcond, BICi,
    BICPSRi, BISPSRi, BPT, BR, BSR, CASEi, CBITi, CBITIi, CHECKi, CMPf, CMPi, CMPMi, CMPQi, CMPSi,
    CMPST, COMi, CVTP, CXP, CXPD, DEIi, DIA, DIVf, DIVi, ENTER, EXIT, EXTi, EXTSi, FFSi, FLAG,
    FLOORfi, IBITi, INDEXi, INSi, INSSi, JSR, JUMP, LFSR, LMR, LPRi, LSHi, MEIi, MODi, MOVf, MOVFL,
    MOVi, MOVif, MOVLF, MOVMi, MOVQi, MOVSi, MOVST, MOVSUi, MOVUSi, MOVXBW, MOVXiD, MOVZBW, MOVZiD,
    MULf, MULi, NEGf, NEGi, NOP, NOTi, ORi, QUOi, RDVAL, REMi, RESTORE, RET, RETI, RETT, ROTi,
    ROUNDfi, RXP, SAVE, SBITi, SBITIi, Scondi, SETCFG, SFSR, SKPSi, SKPST, SMR, SPRi, SUBCi, SUBf,
    SUBi, SUBPi, SVC, TBITi, TRUNCfi, WAIT, WRVAL, XORi,
};

std::string_view name(Operation operation);

enum class Mode : uint8_t {
    Register, Immediate, Absolute,
    Relative,           // a register, FP, SP, SB or the PC, plus one displacement
    MemoryRelative, External, TopOfStack,
    IndexedRegister,    // a register as the base of an index, Rn[Rx:i]
};

enum class Access : uint8_t { Read, Write, ReadModifyWrite, Address, RegisterOrAddress };

// A vector of the dispatch table (DOC: ISR 6-2, 6-14).
enum class Trap : uint8_t {
    NVI = 0, NMI = 1, ABT = 2, FPU = 3, ILL = 4, SVC = 5, DVZ = 6, FLG = 7, BPT = 8, TRC = 9, UND = 10,
};

// A general operand, as it was found (events.py's Operand).
struct Operand {
    Mode mode = Mode::Register;
    Access access = Access::Read;
    uint8_t size = 0;                               // bytes
    uint8_t scale = 0;                              // the index's 1, 2, 4 or 8, or 0 if there is none
    uint8_t register_number = 0;                    // for Register: R or F, as the instruction says
    uint32_t address = 0;                           // meaningless for a register or a constant
    std::array<uint8_t, 2> displacement_sizes{};    // bytes, in the order fetched; 0 if there is none
    std::array<uint32_t, 2> pointers{};             // each double word read to find the operand
    uint8_t pointer_count = 0;

    bool in_memory() const { return mode != Mode::Register && mode != Mode::Immediate; }
};

// The operand values on which an instruction's time depends (events.py's facts). Which of them apply
// depends on the operation. Floating-point values are the operands' bits, 32 or 64 of them.
struct Facts {
    std::optional<Trap> trap;           // it trapped, before changing anything
    int64_t source = 0;                 // ABSi and MOVif; the divisor of a divide
    int64_t dest = 0;                   // the dividend of a divide
    uint64_t source_bits = 0;           // floating point; the addend of ADDPi and SUBPi
    uint64_t dest_bits = 0;             // floating point; the augend of ADDPi and SUBPi
    uint32_t address = 0;               // of the byte holding a bit or the start of a field
    int32_t offset = 0;                 // of a bit field
    int32_t count = 0;                  // of a shift, modulo 32 with its sign
    int32_t start = 0;                  // FFSi
    int32_t position = -1;              // FFSi: the bit found, or -1
    int32_t bound = 0;                  // CHECKi: -1 low, 0 inside, 1 high
    uint8_t processor_register = 0;     // LPRi and SPRi: its number
    uint8_t registers = 0;              // ENTER, EXIT, SAVE, RESTORE: how many
    uint32_t elements = 0;              // MOVMi, CMPMi and the strings: how many were handled
    uint32_t limit = 0;                 // the strings: R0 at the start
    uint32_t source_address = 0;        // the strings: R1 at the start
    uint32_t dest_address = 0;          // the strings: R2 at the start
    bool backward = false;              // the strings' B option
    bool match = false;                 // the strings' U or W option
    bool stopped = false;               // the string ended before its limit
    bool condition = false;             // Scondi: it was true
};

// A stack, link table, dispatch table or module table access.
struct ImpliedAccess {
    bool is_write = false;
    uint8_t size = 0;
    uint32_t address = 0;
};

// One executed instruction, or one interrupt entry: what the interpreter did, for the timing oracle
// and for tests. The core does not time itself from it.
struct Step {
    Operation operation = Operation::Undefined;
    uint32_t address = 0;
    uint8_t basic = 0;                  // bytes before the operands' extensions, index bytes included
    uint8_t size = 0;                   // the integer length in bytes
    uint8_t float_size = 0;             // 4, 8 or 0
    uint8_t operand_count = 0;
    std::array<Operand, 2> operands{};
    uint8_t implied_count = 0;
    std::array<uint8_t, 2> implied{};   // sizes of the displacements and constants after the operands' own
    bool taken = false;                 // the sequence was broken, to next_address
    uint32_t next_address = 0;
    uint8_t access_count = 0;
    std::array<ImpliedAccess, 12> accesses{};
    std::optional<Trap> interrupt;      // an interrupt entry, not an instruction: NVI or NMI
    Facts facts;
    Clock started = 0;
    Clock finished = 0;
};

}  // namespace ns32k
