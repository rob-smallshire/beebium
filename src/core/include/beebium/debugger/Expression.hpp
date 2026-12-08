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

#include "beebium/extension/CpuDescriptor.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace beebium {

// Bytecode opcodes for the expression VM.
enum class ExprOp : uint8_t {
    // Push a 32-bit constant onto the stack
    PushConst,

    // Push a CPU register: the next constant is its index in the compiling
    // CPU's descriptor.
    PushRegister,

    // Push one bit of a register, 0 or 1: the next two constants are the
    // register's index and the bit.
    PushFlag,

    // Push the cycle counter
    PushCycles,

    // Push the hit counter (number of times this breakpoint/watchpoint has matched)
    PushHits,

    // Memory dereference: pop address, push peek(address)
    MemPeek,

    // Arithmetic (pop two, push result)
    Add, Sub, Mul, Div, Mod,

    // Bitwise (pop two, push result)
    BitAnd, BitOr, BitXor,

    // Comparison (pop two, push 0 or 1)
    Eq, Ne, Lt, Gt, Le, Ge,

    // Logical (pop two, push 0 or 1)
    LogAnd, LogOr,

    // Unary (pop one, push result)
    LogNot,

    // Push a variable the compiling scope named: the next constant is its
    // slot, which the evaluator's VariableReader resolves.
    PushVar,
};

// Compiled expression bytecode.
struct CompiledExpression {
    std::vector<ExprOp> ops;
    std::vector<uint64_t> constants;  // indexed by position in ops stream

    // Source text (for display/debugging)
    std::string source;

    // The addresses mem[] reaches: the compiling CPU's address_bits.
    uint32_t address_mask = 0xFFFFFFFFu;

    bool empty() const { return ops.empty(); }
};

// Function type reading a register by its index in the CPU's descriptor.
using RegisterReader = uint64_t(*)(void* context, uint32_t index);

// What an expression reads of the CPU when it is evaluated: its registers,
// through `read_register`, and the counters.
struct ExprCpuState {
    RegisterReader read_register = nullptr;
    void* register_context = nullptr;
    uint64_t cycles = 0;
    uint64_t hits = 0;  // hit counter for the current breakpoint/watchpoint
};

// Function type for side-effect-free memory read, at an address already
// masked to the CPU's address_bits.
using PeekFunction = uint8_t(*)(void* context, uint32_t addr);

// Function type reading the variable in a slot a scope assigned.
using VariableReader = uint64_t(*)(void* context, uint32_t slot);

// The names a condition may use beyond the built-ins (the CPU's registers and
// flags, cycles, hits, mem[], true and false), each with the slot the
// evaluator reads it from, and what to say about a name that is not one of
// them.
struct ExprScope {
    std::vector<std::pair<std::string, uint32_t>> variables;
    std::function<std::string(std::string_view name)> unknown_name;
};

// Evaluate a compiled expression against CPU state, reading any variables
// through `read_variable`.
// Returns the top-of-stack value (truthy if non-zero).
uint64_t evaluate(const CompiledExpression& expr,
                  const ExprCpuState& cpu,
                  PeekFunction peek, void* peek_context,
                  VariableReader read_variable = nullptr, void* variable_context = nullptr);

// A name every condition on a CPU can use, whatever the machine: the CPU's
// registers and flags, as its descriptor names them, then cycles and hits.
struct ExprBuiltIn {
    std::string name;
    std::string description;  // one line
};

// The built-in names on `cpu`, in display order (mem[], true and false
// aside): each register in descriptor order, then each named bit of the
// registers that have flag_names, bit 0 first, then cycles and hits. A name
// given twice is listed once, where it first resolves.
std::vector<ExprBuiltIn> expression_built_ins(const cpu::CpuDescriptor& cpu);

// Parse and compile an expression string for `cpu`: its register and flag
// names resolve to the register reads the evaluator makes, mem[] reaches its
// address_bits, and names beyond the built-ins resolve against `scope`.
// Returns the compiled expression on success, or a string error message.
std::variant<CompiledExpression, std::string> compile(std::string_view source,
                                                      const cpu::CpuDescriptor& cpu,
                                                      const ExprScope& scope = {});


} // namespace beebium
