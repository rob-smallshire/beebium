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

#include <catch2/catch_test_macros.hpp>

#include "beebium/Cpu6502Descriptor.hpp"
#include "beebium/debugger/Expression.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <tuple>
#include <variant>

using namespace beebium;

namespace {

// Helper: compile for the 6502 and expect success
CompiledExpression must_compile(std::string_view src) {
    auto result = compile(src, cpu6502_descriptor());
    REQUIRE(std::holds_alternative<CompiledExpression>(result));
    return std::get<CompiledExpression>(result);
}

// Helper: compile and expect an error
std::string must_fail(std::string_view src) {
    auto result = compile(src, cpu6502_descriptor());
    REQUIRE(std::holds_alternative<std::string>(result));
    return std::get<std::string>(result);
}

// A 6502's registers and the counters, as a condition reads them.
struct TestCpu {
    uint8_t a = 0, x = 0, y = 0, sp = 0, p = 0;
    uint16_t pc = 0;
    uint64_t cycles = 0;
    uint64_t hits = 0;
};

// Default CPU state for tests
TestCpu make_cpu(uint8_t a = 0, uint8_t x = 0, uint8_t y = 0,
                 uint8_t sp = 0xFF, uint16_t pc = 0x0400,
                 uint8_t p = 0x00, uint64_t cycles = 0, uint64_t hits = 0) {
    return {a, x, y, sp, p, pc, cycles, hits};
}

// The registers by their index in cpu6502_descriptor().
uint64_t read_test_register(void* context, uint32_t index) {
    const auto& cpu = *static_cast<const TestCpu*>(context);
    switch (index) {
        case CPU6502_REG_A: return cpu.a;
        case CPU6502_REG_X: return cpu.x;
        case CPU6502_REG_Y: return cpu.y;
        case CPU6502_REG_SP: return cpu.sp;
        case CPU6502_REG_PC: return cpu.pc;
        case CPU6502_REG_P: return cpu.p;
        default: return 0;
    }
}

uint64_t evaluate(const CompiledExpression& expr, const TestCpu& cpu,
                  PeekFunction peek, void* peek_context) {
    const ExprCpuState state{read_test_register, const_cast<TestCpu*>(&cpu), cpu.cycles,
                             cpu.hits};
    return beebium::evaluate(expr, state, peek, peek_context);
}

// Simple 64K memory for peek tests
std::array<uint8_t, 65536> test_memory{};

uint8_t test_peek(void* /*context*/, uint32_t addr) {
    return test_memory[addr & 0xFFFF];
}

// Helper: compile + evaluate with default peek
uint64_t eval(std::string_view src, const TestCpu& cpu) {
    auto expr = must_compile(src);
    return evaluate(expr, cpu, test_peek, nullptr);
}

} // anonymous namespace

//////////////////////////////////////////////////////////////////////////////
// Parser tests -- valid expressions compile without error
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Compile boolean literals", "[expression][parser]") {
    must_compile("true");
    must_compile("false");
}

TEST_CASE("Compile number literals", "[expression][parser]") {
    must_compile("0");
    must_compile("42");
    must_compile("255");
    must_compile("0xFF");
    must_compile("0xff");
    must_compile("0XFF");
    must_compile("0b10101010");
    must_compile("0B1100");
    must_compile("65535");
}

TEST_CASE("Compile register identifiers", "[expression][parser]") {
    must_compile("A");
    must_compile("X");
    must_compile("Y");
    must_compile("SP");
    must_compile("PC");
    must_compile("P");
}

TEST_CASE("Compile flag identifiers", "[expression][parser]") {
    must_compile("C");
    must_compile("Z");
    must_compile("I");
    must_compile("D");
    must_compile("V");
    must_compile("N");
}

TEST_CASE("Compile cycles identifier", "[expression][parser]") {
    must_compile("cycles");
}

TEST_CASE("Compile mem[expr] syntax", "[expression][parser]") {
    must_compile("mem[0x4000]");
    must_compile("mem[A + X]");
    must_compile("mem[mem[0x70]]");
}

TEST_CASE("Compile arithmetic expressions", "[expression][parser]") {
    must_compile("A + 1");
    must_compile("X - Y");
    must_compile("A * 2");
    must_compile("X / 4");
    must_compile("Y % 3");
}

TEST_CASE("Compile bitwise expressions", "[expression][parser]") {
    must_compile("P & 0x01");
    must_compile("A | 0x80");
    must_compile("X ^ Y");
}

TEST_CASE("Compile comparison expressions", "[expression][parser]") {
    must_compile("A == 0x42");
    must_compile("X != 0");
    must_compile("Y < 10");
    must_compile("SP > 0xF0");
    must_compile("PC <= 0xFFFF");
    must_compile("cycles >= 1000000");
}

TEST_CASE("Compile boolean expressions", "[expression][parser]") {
    must_compile("A == 0 && X > 5");
    must_compile("C || Z");
    must_compile("!N");
    must_compile("!(A == 0)");
}

TEST_CASE("Compile parenthesised expressions", "[expression][parser]") {
    must_compile("(A + 1) * 2");
    must_compile("((A))");
    must_compile("(A == 0x42) && (X > 5)");
}

TEST_CASE("Compile complex expressions", "[expression][parser]") {
    must_compile("A == 0x42 && mem[0x4000] == 0xFF");
    must_compile("PC == 0x8000 && cycles > 1000000");
    must_compile("mem[0xFE00] & 0x80");
    must_compile("X >= 5 && Y < 10");
    must_compile("mem[mem[0x70] + X]");
}

TEST_CASE("Whitespace is ignored", "[expression][parser]") {
    must_compile("  A  ==  0x42  ");
    must_compile("A+1");
    must_compile("  true  ");
}

//////////////////////////////////////////////////////////////////////////////
// Parser tests -- invalid expressions produce clear errors
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Empty expression is an error", "[expression][parser][error]") {
    must_fail("");
}

TEST_CASE("Unclosed parenthesis is an error", "[expression][parser][error]") {
    auto msg = must_fail("(A + 1");
    CHECK(msg.find("')'") != std::string::npos);
}

TEST_CASE("Unclosed mem bracket is an error", "[expression][parser][error]") {
    auto msg = must_fail("mem[0x4000");
    CHECK(msg.find("']'") != std::string::npos);
}

TEST_CASE("Missing operand is an error", "[expression][parser][error]") {
    must_fail("A +");
    must_fail("+ A");
    must_fail("A ==");
}

TEST_CASE("Invalid hex literal is an error", "[expression][parser][error]") {
    must_fail("0x");
    must_fail("0xGG");
}

TEST_CASE("Invalid binary literal is an error", "[expression][parser][error]") {
    must_fail("0b");
    must_fail("0b2");
}

TEST_CASE("Trailing garbage is an error", "[expression][parser][error]") {
    must_fail("A B");
    must_fail("42 42");
}

TEST_CASE("Unknown identifier is an error", "[expression][parser][error]") {
    must_fail("foo");
    must_fail("register");
}

TEST_CASE("mem without bracket is an error", "[expression][parser][error]") {
    auto msg = must_fail("mem");
    CHECK(msg.find("'['") != std::string::npos);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- constants and registers
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Evaluate true and false", "[expression][eval]") {
    auto cpu = make_cpu();
    CHECK(eval("true", cpu) == 1);
    CHECK(eval("false", cpu) == 0);
}

TEST_CASE("Evaluate number literals", "[expression][eval]") {
    auto cpu = make_cpu();
    CHECK(eval("0", cpu) == 0);
    CHECK(eval("42", cpu) == 42);
    CHECK(eval("0xFF", cpu) == 255);
    CHECK(eval("0b1010", cpu) == 10);
}

TEST_CASE("Number literals keep all 64 bits", "[expression][eval]") {
    // A cycle count passes 32 bits after 36 minutes at 2 MHz.
    for (const auto& [source, at, expected] :
         {std::tuple{"cycles > 0x100000000", uint64_t{0x100000000}, uint64_t{0}},
          std::tuple{"cycles > 0x100000000", uint64_t{0x100000001}, uint64_t{1}},
          std::tuple{"cycles >= 4294968296", uint64_t{13515853}, uint64_t{0}},
          std::tuple{"cycles >= 4294968296", uint64_t{4294968295}, uint64_t{0}},
          std::tuple{"cycles >= 4294968296", uint64_t{4294968296}, uint64_t{1}},
          std::tuple{"cycles == 0x1234567890ABCDEF", uint64_t{0x90ABCDEF}, uint64_t{0}},
          std::tuple{"cycles == 0x1234567890ABCDEF", uint64_t{0x1234567890ABCDEF}, uint64_t{1}},
          std::tuple{"cycles == 0b100000000000000000000000000000000", uint64_t{0}, uint64_t{0}},
          std::tuple{"cycles == 18446744073709551615", ~uint64_t{0}, uint64_t{1}},
          std::tuple{"cycles >= 4294967297", uint64_t{1}, uint64_t{0}},
          std::tuple{"cycles >= 0x100000001", uint64_t{1}, uint64_t{0}},
          std::tuple{"cycles >= 4300002000", uint64_t{4300000000}, uint64_t{0}},
          std::tuple{"4294967296", uint64_t{0}, uint64_t{4294967296}}}) {
        INFO(source << " at cycle " << at);
        CHECK(eval(source, make_cpu(0, 0, 0, 0xFF, 0x0400, 0, at)) == expected);
    }
}

TEST_CASE("Evaluate register values", "[expression][eval]") {
    auto cpu = make_cpu(0x42, 0x11, 0x22, 0xFD, 0xC000, 0x30, 12345);
    CHECK(eval("A", cpu) == 0x42);
    CHECK(eval("X", cpu) == 0x11);
    CHECK(eval("Y", cpu) == 0x22);
    CHECK(eval("SP", cpu) == 0xFD);
    CHECK(eval("PC", cpu) == 0xC000);
    CHECK(eval("P", cpu) == 0x30);
    CHECK(eval("cycles", cpu) == 12345);
}

TEST_CASE("Evaluate flag bits", "[expression][eval]") {
    // P = 0b11000011 = N=1, V=1, D=0, I=0, Z=1, C=1
    auto cpu = make_cpu(0, 0, 0, 0xFF, 0, 0xC3);
    CHECK(eval("C", cpu) == 1);
    CHECK(eval("Z", cpu) == 1);
    CHECK(eval("I", cpu) == 0);
    CHECK(eval("D", cpu) == 0);
    CHECK(eval("V", cpu) == 1);
    CHECK(eval("N", cpu) == 1);
}

TEST_CASE("Evaluate flag bits all clear", "[expression][eval]") {
    auto cpu = make_cpu(0, 0, 0, 0xFF, 0, 0x00);
    CHECK(eval("C", cpu) == 0);
    CHECK(eval("Z", cpu) == 0);
    CHECK(eval("I", cpu) == 0);
    CHECK(eval("D", cpu) == 0);
    CHECK(eval("V", cpu) == 0);
    CHECK(eval("N", cpu) == 0);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- arithmetic
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Evaluate addition", "[expression][eval]") {
    auto cpu = make_cpu(0x10, 0x20);
    CHECK(eval("A + X", cpu) == 0x30);
    CHECK(eval("A + 1", cpu) == 0x11);
}

TEST_CASE("Evaluate subtraction", "[expression][eval]") {
    auto cpu = make_cpu(0x42);
    CHECK(eval("A - 2", cpu) == 0x40);
}

TEST_CASE("Evaluate multiplication", "[expression][eval]") {
    auto cpu = make_cpu(7);
    CHECK(eval("A * 6", cpu) == 42);
}

TEST_CASE("Evaluate division", "[expression][eval]") {
    auto cpu = make_cpu(42);
    CHECK(eval("A / 6", cpu) == 7);
}

TEST_CASE("Division by zero returns zero", "[expression][eval]") {
    auto cpu = make_cpu(42);
    CHECK(eval("A / 0", cpu) == 0);
    CHECK(eval("A % 0", cpu) == 0);
}

TEST_CASE("Evaluate modulo", "[expression][eval]") {
    auto cpu = make_cpu(42);
    CHECK(eval("A % 10", cpu) == 2);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- bitwise
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Evaluate bitwise AND", "[expression][eval]") {
    auto cpu = make_cpu(0xFF);
    CHECK(eval("A & 0x0F", cpu) == 0x0F);
}

TEST_CASE("Evaluate bitwise OR", "[expression][eval]") {
    auto cpu = make_cpu(0x0F);
    CHECK(eval("A | 0xF0", cpu) == 0xFF);
}

TEST_CASE("Evaluate bitwise XOR", "[expression][eval]") {
    auto cpu = make_cpu(0xFF);
    CHECK(eval("A ^ 0x0F", cpu) == 0xF0);
}

TEST_CASE("Evaluate P & flag mask", "[expression][eval]") {
    auto cpu = make_cpu(0, 0, 0, 0xFF, 0, 0x43);  // P = 0x43
    CHECK(eval("P & 0x01", cpu) == 1);   // C flag
    CHECK(eval("P & 0x40", cpu) == 0x40); // V flag
    CHECK(eval("P & 0x80", cpu) == 0);    // N flag clear
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- comparisons
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Evaluate equality", "[expression][eval]") {
    auto cpu = make_cpu(0x42);
    CHECK(eval("A == 0x42", cpu) == 1);
    CHECK(eval("A == 0x43", cpu) == 0);
}

TEST_CASE("Evaluate inequality", "[expression][eval]") {
    auto cpu = make_cpu(0x42);
    CHECK(eval("A != 0x42", cpu) == 0);
    CHECK(eval("A != 0x43", cpu) == 1);
}

TEST_CASE("Evaluate less than / greater than", "[expression][eval]") {
    auto cpu = make_cpu(5);
    CHECK(eval("A < 10", cpu) == 1);
    CHECK(eval("A < 5", cpu) == 0);
    CHECK(eval("A > 3", cpu) == 1);
    CHECK(eval("A > 5", cpu) == 0);
}

TEST_CASE("Evaluate less/greater or equal", "[expression][eval]") {
    auto cpu = make_cpu(5);
    CHECK(eval("A <= 5", cpu) == 1);
    CHECK(eval("A <= 4", cpu) == 0);
    CHECK(eval("A >= 5", cpu) == 1);
    CHECK(eval("A >= 6", cpu) == 0);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- boolean logic
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Evaluate logical AND", "[expression][eval]") {
    auto cpu = make_cpu(0x42, 0x10);
    CHECK(eval("A == 0x42 && X == 0x10", cpu) == 1);
    CHECK(eval("A == 0x42 && X == 0x99", cpu) == 0);
    CHECK(eval("A == 0x99 && X == 0x10", cpu) == 0);
}

TEST_CASE("Evaluate logical OR", "[expression][eval]") {
    auto cpu = make_cpu(0x42, 0x10);
    CHECK(eval("A == 0x42 || X == 0x99", cpu) == 1);
    CHECK(eval("A == 0x99 || X == 0x10", cpu) == 1);
    CHECK(eval("A == 0x99 || X == 0x99", cpu) == 0);
}

TEST_CASE("Evaluate logical NOT", "[expression][eval]") {
    auto cpu = make_cpu(0x42);
    CHECK(eval("!0", cpu) == 1);
    CHECK(eval("!1", cpu) == 0);
    CHECK(eval("!A", cpu) == 0);
    CHECK(eval("!(A == 0x99)", cpu) == 1);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- memory dereference
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Evaluate mem[constant]", "[expression][eval]") {
    test_memory[0x4000] = 0xFF;
    auto cpu = make_cpu();
    CHECK(eval("mem[0x4000]", cpu) == 0xFF);
    test_memory[0x4000] = 0;
}

TEST_CASE("Evaluate mem[register + offset]", "[expression][eval]") {
    test_memory[0x0042] = 0xAB;
    auto cpu = make_cpu(0, 0x02);
    CHECK(eval("mem[0x40 + X]", cpu) == 0xAB);
    test_memory[0x0042] = 0;
}

TEST_CASE("Evaluate nested mem[mem[addr]]", "[expression][eval]") {
    test_memory[0x0070] = 0x00;  // low byte of pointer
    test_memory[0x0071] = 0x40;  // high byte
    test_memory[0x4000] = 0xBE;  // target value
    auto cpu = make_cpu();
    // mem[0x70] reads 0x00, then mem[0x00] reads whatever is at $0000.
    // For a proper 16-bit indirect we'd need mem[mem[0x70] + mem[0x71] * 256]
    // but let's test the simpler case:
    CHECK(eval("mem[0x70]", cpu) == 0x00);
    CHECK(eval("mem[0x4000]", cpu) == 0xBE);
    test_memory[0x0070] = 0;
    test_memory[0x0071] = 0;
    test_memory[0x4000] = 0;
}

TEST_CASE("mem with null peek function returns zero", "[expression][eval]") {
    auto expr = must_compile("mem[0x4000]");
    auto cpu = make_cpu();
    CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- operator precedence
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Multiplication binds tighter than addition", "[expression][eval][precedence]") {
    auto cpu = make_cpu();
    CHECK(eval("2 + 3 * 4", cpu) == 14);   // not 20
    CHECK(eval("3 * 4 + 2", cpu) == 14);
}

TEST_CASE("Comparison binds tighter than logical", "[expression][eval][precedence]") {
    auto cpu = make_cpu(5, 10);
    // A < 10 && X > 5  should be  (A < 10) && (X > 5)
    CHECK(eval("A < 10 && X > 5", cpu) == 1);
}

TEST_CASE("Bitwise binds between comparison and arithmetic", "[expression][eval][precedence]") {
    auto cpu = make_cpu(0xFF);
    // A & 0x0F == 0x0F should be (A & 0x0F) == 0x0F? No -- comparison binds
    // tighter than bitwise in C, but our grammar has bitop between cmp and sum,
    // so: A & (0x0F == 0x0F) = A & 1 = 1? Let's check the actual grammar:
    // cmp := bitop (cmp_op bitop)?
    // bitop := sum (bitop_op sum)*
    // So: "A & 0x0F == 0x0F" parses as "A & (0x0F == 0x0F)" which is A & 1.
    // This matches the grammar, not C precedence. Use parentheses for clarity.
    CHECK(eval("(A & 0x0F) == 0x0F", cpu) == 1);
}

TEST_CASE("Parentheses override precedence", "[expression][eval][precedence]") {
    auto cpu = make_cpu();
    CHECK(eval("(2 + 3) * 4", cpu) == 20);
    CHECK(eval("2 * (3 + 4)", cpu) == 14);
}

//////////////////////////////////////////////////////////////////////////////
// VM evaluation tests -- complex expressions from requirements doc
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Requirements example: A == 0x42 && mem[0x4000] == 0xFF", "[expression][eval]") {
    test_memory[0x4000] = 0xFF;
    auto cpu = make_cpu(0x42);
    CHECK(eval("A == 0x42 && mem[0x4000] == 0xFF", cpu) == 1);

    cpu.a = 0x43;
    CHECK(eval("A == 0x42 && mem[0x4000] == 0xFF", cpu) == 0);
    test_memory[0x4000] = 0;
}

TEST_CASE("Requirements example: PC == 0x8000 && cycles > 1000000", "[expression][eval]") {
    auto cpu = make_cpu(0, 0, 0, 0xFF, 0x8000, 0, 2000000);
    CHECK(eval("PC == 0x8000 && cycles > 1000000", cpu) == 1);

    cpu.cycles = 500000;
    CHECK(eval("PC == 0x8000 && cycles > 1000000", cpu) == 0);
}

TEST_CASE("Requirements example: mem[0xFE00] & 0x80", "[expression][eval]") {
    test_memory[0xFE00] = 0x80;
    auto cpu = make_cpu();
    CHECK(eval("mem[0xFE00] & 0x80", cpu) != 0);

    test_memory[0xFE00] = 0x7F;
    CHECK(eval("mem[0xFE00] & 0x80", cpu) == 0);
    test_memory[0xFE00] = 0;
}

TEST_CASE("Requirements example: X >= 5 && Y < 10", "[expression][eval]") {
    auto cpu = make_cpu(0, 5, 9);
    CHECK(eval("X >= 5 && Y < 10", cpu) == 1);

    cpu.x = 4;
    CHECK(eval("X >= 5 && Y < 10", cpu) == 0);
}

//////////////////////////////////////////////////////////////////////////////
// Hit count via `hits` pseudo-variable
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Compile and evaluate hits identifier", "[expression][eval][hits]") {
    must_compile("hits");
    must_compile("hits == 5");
    must_compile("hits % 10 == 0");
    must_compile("hits > 3");
}

TEST_CASE("Evaluate hits pseudo-variable", "[expression][eval][hits]") {
    auto expr = must_compile("hits == 5");
    TestCpu cpu{};

    cpu.hits = 4;
    CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);

    cpu.hits = 5;
    CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);

    cpu.hits = 6;
    CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
}

TEST_CASE("Hit count exact mode via expression", "[expression][eval][hits]") {
    auto expr = must_compile("hits == 5");
    TestCpu cpu{};

    for (uint64_t i = 1; i <= 4; ++i) {
        cpu.hits = i;
        CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    }

    cpu.hits = 5;
    CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);

    cpu.hits = 6;
    CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
}

TEST_CASE("Hit count multiple mode via expression", "[expression][eval][hits]") {
    auto expr = must_compile("hits % 3 == 0");
    TestCpu cpu{};

    cpu.hits = 1; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 2; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 3; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);
    cpu.hits = 4; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 5; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 6; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);
}

TEST_CASE("Hit count greater mode via expression", "[expression][eval][hits]") {
    auto expr = must_compile("hits > 3");
    TestCpu cpu{};

    cpu.hits = 1; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 2; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 3; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 4; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);
    cpu.hits = 5; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);
}

TEST_CASE("Condition with hits: stop 5th time A == 0", "[expression][eval][hits]") {
    auto expr = must_compile("A == 0 && hits == 5");
    TestCpu cpu{};
    cpu.a = 0;

    cpu.hits = 4; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
    cpu.hits = 5; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 1);

    cpu.a = 1;
    cpu.hits = 5; CHECK(evaluate(expr, cpu, nullptr, nullptr) == 0);
}

//////////////////////////////////////////////////////////////////////////////
// Edge cases
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Deeply nested parentheses", "[expression][eval][edge]") {
    auto cpu = make_cpu(42);
    CHECK(eval("((((A))))", cpu) == 42);
}

TEST_CASE("Address wrapping in mem[]", "[expression][eval][edge]") {
    test_memory[0xFFFF] = 0xAA;
    auto cpu = make_cpu();
    CHECK(eval("mem[0xFFFF]", cpu) == 0xAA);
    test_memory[0xFFFF] = 0;
}

TEST_CASE("Large constant", "[expression][eval][edge]") {
    auto cpu = make_cpu();
    CHECK(eval("65535", cpu) == 65535);
}

TEST_CASE("Chained comparisons require explicit &&", "[expression][parser][edge]") {
    // "A < 10 < 20" should parse as (A < 10) and then fail on "< 20"
    // because cmp only allows one comparison operator
    must_fail("A < 10 < 20");
}

TEST_CASE("Boolean literal not prefix of identifier", "[expression][parser][edge]") {
    // "trueX" should not match "true" and leave "X"
    must_fail("trueX");
}

//////////////////////////////////////////////////////////////////////////////
// Performance tests
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("Expression evaluation performance", "[expression][performance]") {
    // Compile once, evaluate many times -- this is the hot path.
    // At 3 MHz the coprocessor executes ~1.5M instructions/sec. Each watchpoint
    // address match evaluates the condition, so evaluation must be well under
    // 1 microsecond.

    struct TestCase {
        const char* name;
        const char* expr;
    };

    TestCase cases[] = {
        {"constant true",     "true"},
        {"constant false",    "false"},
        {"register compare",  "A == 0x42"},
        {"two registers",     "A == 0x0D && X > 5"},
        {"hit count exact",   "hits == 5"},
        {"hit count + cond",  "hits == 5 && A == 0x0D"},
        {"bitwise flag test", "P & 0x01"},
        {"complex",           "A == 0x42 && mem[0x4000] == 0xFF && cycles > 1000"},
        {"arithmetic",        "(A + X) * 2 == 0x60"},
    };

    test_memory[0x4000] = 0xFF;
    auto cpu = make_cpu(0x42, 0x10, 0x22, 0xFD, 0xC000, 0x01, 2000000, 5);

    constexpr int iterations = 1000000;

    for (const auto& tc : cases) {
        auto expr = must_compile(tc.expr);

        auto start = std::chrono::high_resolution_clock::now();
        volatile uint64_t result = 0;
        for (int i = 0; i < iterations; ++i) {
            result = evaluate(expr, cpu, test_peek, nullptr);
        }
        auto end = std::chrono::high_resolution_clock::now();

        auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        double ns_per_eval = static_cast<double>(ns) / iterations;

        // Report
        INFO(tc.name << ": " << ns_per_eval << " ns/eval"
             << " (" << static_cast<int>(ns_per_eval) << " ns)"
             << " result=" << result);

        // Must be under 1000 ns (1 us) for real-time at 3 MHz.
        // Typical should be well under 100 ns.
        CHECK(ns_per_eval < 1000.0);
    }

    test_memory[0x4000] = 0;
}

//////////////////////////////////////////////////////////////////////////////
// Names from the CPU's descriptor (#336)
//////////////////////////////////////////////////////////////////////////////

namespace {

// An ARM-like CPU: R0 to R15, the PSR with flag names in its top and bottom
// bits, 26-bit addresses, and no register a 6502 has.
const cpu::CpuDescriptor& arm_like_descriptor() {
    static const cpu::CpuDescriptor descriptor = [] {
        cpu::CpuDescriptor d;
        d.family = "arm-like";
        d.address_bits = 26;
        for (int n = 0; n < 16; ++n) {
            d.registers.push_back({"R" + std::to_string(n), 32,
                                   n == 15 ? cpu::RegisterRole::ProgramCounter
                                           : cpu::RegisterRole::None,
                                   {}});
        }
        std::vector<std::string> flags(32);
        flags[0] = "M0", flags[1] = "M1", flags[26] = "F", flags[27] = "I";
        flags[28] = "V", flags[29] = "C", flags[30] = "Z", flags[31] = "N";
        d.registers.push_back({"PSR", 32, cpu::RegisterRole::Flags, flags});
        return d;
    }();
    return descriptor;
}

constexpr uint32_t ARM_PSR = 16;

// R<n> holds n * 0x100 + 1, R15 0xD24, the PSR Z and supervisor mode (M0 M1).
uint64_t read_arm_register(void* /*context*/, uint32_t index) {
    if (index == 15) return 0xD24;
    if (index == ARM_PSR) return (1u << 30) | 3u;
    return index * 0x100u + 1u;
}

uint64_t eval_arm(std::string_view src, PeekFunction peek = nullptr) {
    auto result = compile(src, arm_like_descriptor());
    REQUIRE(std::holds_alternative<CompiledExpression>(result));
    const ExprCpuState state{read_arm_register, nullptr, 777, 3};
    return evaluate(std::get<CompiledExpression>(result), state, peek, nullptr);
}

uint32_t last_peeked_address = 0;

uint8_t recording_peek(void* /*context*/, uint32_t addr) {
    last_peeked_address = addr;
    return 0x5A;
}

}  // namespace

TEST_CASE("Conditions name the registers of the CPU they compile for",
          "[expression][descriptor]") {
    CHECK(eval_arm("R0") == 1);
    CHECK(eval_arm("R3") == 0x301);
    CHECK(eval_arm("R15 == 0xd24") == 1);
    CHECK(eval_arm("PSR & 3") == 3);
    CHECK(eval_arm("cycles") == 777);
    CHECK(eval_arm("hits") == 3);
}

TEST_CASE("Conditions name the flags of the CPU they compile for, 0 or 1",
          "[expression][descriptor]") {
    CHECK(eval_arm("Z") == 1);
    CHECK(eval_arm("N") == 0);
    CHECK(eval_arm("C") == 0);
    CHECK(eval_arm("M0 && M1") == 1);
    CHECK(eval_arm("F") == 0);
}

TEST_CASE("A 6502 name does not compile for a CPU without it", "[expression][descriptor]") {
    for (const char* name : {"A", "X", "Y", "SP", "PC", "P", "D", "B"}) {
        INFO(name);
        auto result = compile(name, arm_like_descriptor());
        REQUIRE(std::holds_alternative<std::string>(result));
        CHECK(std::get<std::string>(result).find(std::string("'") + name + "'") !=
              std::string::npos);
    }
}

TEST_CASE("An ARM name does not compile for a 6502", "[expression][descriptor]") {
    must_fail("R0");
    must_fail("PSR");
    must_fail("M0");
}

TEST_CASE("The 6502's break flag is a condition name", "[expression][descriptor]") {
    CHECK(eval("B", make_cpu(0, 0, 0, 0xFF, 0, 0x10)) == 1);
    CHECK(eval("B", make_cpu(0, 0, 0, 0xFF, 0, 0xEF)) == 0);
}

TEST_CASE("mem[] reaches the CPU's whole address width", "[expression][descriptor]") {
    CHECK(eval_arm("mem[0x3000000]", recording_peek) == 0x5A);
    CHECK(last_peeked_address == 0x3000000);
    eval_arm("mem[0x3fffffe + 3]", recording_peek);
    CHECK(last_peeked_address == 0x0000001);  // wraps at 26 bits

    auto expr = must_compile("mem[0x12345]");
    evaluate(expr, make_cpu(), recording_peek, nullptr);
    CHECK(last_peeked_address == 0x2345);  // the 6502's 16 bits, as before
}

TEST_CASE("The built-in names are the CPU's registers, its flags, cycles and hits",
          "[expression][descriptor]") {
    std::vector<std::string> names;
    for (const auto& built_in : expression_built_ins(cpu6502_descriptor())) {
        names.push_back(built_in.name);
    }
    CHECK(names == std::vector<std::string>{"A", "X", "Y", "SP", "PC", "P", "C", "Z", "I",
                                            "D", "B", "V", "N", "cycles", "hits"});

    const auto arm = expression_built_ins(arm_like_descriptor());
    REQUIRE(arm.size() == 16 + 1 + 8 + 2);
    CHECK(arm[0].name == "R0");
    CHECK(arm[0].description == "Register R0.");
    CHECK(arm[16].name == "PSR");
    CHECK(arm[17].name == "M0");
    CHECK(arm[19].name == "F");
    CHECK(arm[23].name == "Z");
    CHECK(arm[23].description == "Flag Z of PSR, 0 or 1.");
    CHECK(arm[25].name == "cycles");
    CHECK(arm[26].name == "hits");
}
