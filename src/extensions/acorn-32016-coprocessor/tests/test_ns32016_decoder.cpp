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


// The decoder against panasm's instruction table, which the tests' generator used to take the same
// bytes apart. The decoder is written from the formats, so the two are independent.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <string>

#include "Data.hpp"
#include "Decoder.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

Instruction decode_bytes(const std::vector<uint8_t>& bytes) {
    std::array<uint8_t, kMaxInstructionBytes> padded{};
    std::copy_n(bytes.begin(), std::min(bytes.size(), padded.size()), padded.begin());
    return decode(padded);
}

std::string displaced(const GeneralOperand& operand, size_t which) {
    return std::to_string(operand.displacements[which]) + ":" + std::to_string(operand.displacement_sizes[which]);
}

std::string describe(const GeneralOperand& operand) {
    static constexpr const char* kBases[] = {"R0", "R1", "R2", "R3", "R4", "R5",
                                             "R6", "R7", "FP", "SP", "SB", "PC"};
    static constexpr const char* kAccesses[] = {"read", "write", "rmw", "addr", "regaddr"};
    const std::string base = kBases[static_cast<size_t>(operand.base)];
    std::string text;
    switch (operand.mode) {
        case Mode::Register: text = operand.is_float ? "F" + base.substr(1) : base; break;
        case Mode::IndexedRegister: text = base; break;
        case Mode::Immediate: {
            char digits[20];
            std::snprintf(digits, sizeof digits, "#%llX", static_cast<unsigned long long>(operand.constant));
            text = digits;
            break;
        }
        case Mode::Absolute: text = "@" + displaced(operand, 0); break;
        case Mode::Relative: text = base + "+" + displaced(operand, 0); break;
        case Mode::MemoryRelative:
            text = "(" + base + "+" + displaced(operand, 0) + ")+" + displaced(operand, 1);
            break;
        case Mode::External: text = "ext(" + displaced(operand, 0) + ")+" + displaced(operand, 1); break;
        case Mode::TopOfStack: text = "TOS"; break;
    }
    if (operand.scale) {
        text += "[R" + std::to_string(operand.index) + "*" + std::to_string(operand.scale) + "]";
    }
    return std::string(kAccesses[static_cast<size_t>(operand.access)]) + "." + std::to_string(operand.size) + "=" + text;
}

// The parts after the sizes, sorted: the generator writes them as the assembly language does, with the
// fields, constants and displacements among the operands.
std::string sorted_parts(std::vector<std::string> parts) {
    std::sort(parts.begin(), parts.end());
    std::string text;
    for (const auto& part : parts) text += part + " ";
    return text;
}

struct Description {
    std::string head, parts, operands;
};

Description describe(const Instruction& instruction, bool has_field, bool has_constant) {
    Description result;
    result.head = std::string(name(instruction.operation)) + " " + std::to_string(instruction.size) + " " +
                  std::to_string(instruction.float_size) + " " + std::to_string(instruction.basic) + " " +
                  std::to_string(instruction.length);
    std::vector<std::string> parts;
    for (size_t k = 0; k < instruction.operand_count; ++k) {
        parts.push_back(describe(instruction.operands[k]));
        result.operands += parts.back() + " ";
    }
    size_t implied = 0;
    if (has_constant) {
        parts.push_back("constant=" + std::to_string(instruction.constant));
        ++implied;
    }
    if (instruction.implied_count > implied) {
        parts.push_back("disp=" + std::to_string(instruction.displacement) + ":" +
                        std::to_string(instruction.implied_sizes[implied]));
    }
    if (has_field) parts.push_back("field=" + std::to_string(instruction.field));
    result.parts = sorted_parts(parts);
    return result;
}

// The integer size of an instruction that has none is ours to choose; the generator writes 0.
void check_vector(const Row& row) {
    const Instruction instruction = decode_bytes(from_hex(row.at("hex")));
    const std::string& wanted = row.at("decoded");
    if (wanted == "UND") {
        CHECK(instruction.operation == Operation::Undefined);
        return;
    }
    std::istringstream in(wanted);
    std::string family;
    int size, float_size, basic, length;
    in >> family >> size >> float_size >> basic >> length;
    std::vector<std::string> parts;
    std::string operands;
    bool has_field = false, has_constant = false;
    for (std::string part; in >> part;) {
        has_field |= part.starts_with("field=");
        has_constant |= part.starts_with("constant=");
        if (part.find('.') != std::string::npos) operands += part + " ";
        parts.push_back(part);
    }
    Instruction compared = instruction;
    if (size == 0) compared.size = 0;
    if (float_size == 0) compared.float_size = 0;
    const Description actual = describe(compared, has_field, has_constant);
    CHECK(actual.head == family + " " + std::to_string(size) + " " + std::to_string(float_size) + " " +
                             std::to_string(basic) + " " + std::to_string(length));
    CHECK(actual.parts == sorted_parts(parts));
    CHECK(actual.operands == operands);
}

void check_vectors(bool random) {
    size_t checked = 0;
    for (const Row& row : read_table("decoder-vectors.tsv")) {
        if ((row.at("origin") == "random") != random) continue;
        INFO(row.at("origin") << ": " << row.at("source") << ": " << row.at("hex"));
        check_vector(row);
        ++checked;
    }
    CHECK(checked == (random ? 3708 : 380));
}

struct Encoding {
    uint32_t mask, value;
    std::string family;
    int size, float_size;
};

std::vector<Encoding> encodings() {
    std::vector<Encoding> result;
    for (const Row& row : read_table("encodings.tsv")) {
        result.push_back({static_cast<uint32_t>(std::stoul(row.at("mask"), nullptr, 16)),
                          static_cast<uint32_t>(std::stoul(row.at("value"), nullptr, 16)), row.at("family"),
                          std::stoi(row.at("size")), std::stoi(row.at("float_size"))});
    }
    return result;
}

const Encoding* find(const std::vector<Encoding>& table, uint32_t word) {
    const Encoding* best = nullptr;
    for (const Encoding& encoding : table) {
        if ((word & encoding.mask) == encoding.value &&
            (!best || std::popcount(encoding.mask) > std::popcount(best->mask))) {
            best = &encoding;
        }
    }
    return best;
}

// Undefined by the manuals, but carried out by the NS32016 Rev. K (MEASURED: PROBE and PROBE6).
bool is_undefined_but_works(uint32_t word) {
    const uint32_t first = word & 0xFF, i = word >> 8 & 3, op = word >> 10 & 15;
    if ((first & 0b111100) == 0b100100 && (first & 3) < 2) return true;              // ADDRB and ADDRW
    if ((word & 0b1111'01111111) == 0b0001'01111111 || (word & 0b111'11111111) == 0b001'01111111 ||
        (word & 0b111'11111111) == 0b011'01111111) {
        return true;                                                                 // BICPSRD and BISPSRD
    }
    return (first == 0x4E && i == 2 && op != 0b0100 && op != 0b1010) ||              // format 6, i = 10
           (first == 0xCE && i == 2 && op != 0b1010 && (op < 4 || op > 7));          // format 7, i = 10
}

}  // namespace

TEST_CASE("ns32016_decoder: the examples that the manuals and the Guide print", "[decoder]") {
    check_vectors(false);
}

TEST_CASE("ns32016_decoder: every instruction with random operands", "[decoder]") { check_vectors(true); }

TEST_CASE("ns32016_decoder: every pair of first bytes decodes or is refused", "[decoder]") {
    const auto table = encodings();
    REQUIRE(table.size() == 309);
    // The third byte holds the rest of the fixed bits of formats 5 and 9, so a few are tried.
    for (const uint32_t third : {0x00u, 0x01u, 0x07u, 0x08u, 0x3Fu, 0xFFu}) {
        for (uint32_t pair = 0; pair < 0x10000; ++pair) {
            const uint32_t word = third << 16 | pair;
            const Instruction instruction = decode_bytes({static_cast<uint8_t>(word), static_cast<uint8_t>(word >> 8),
                                                          static_cast<uint8_t>(word >> 16)});
            const Encoding* wanted = find(table, word);
            const std::string actual{name(instruction.operation)};
            const bool works = !wanted && is_undefined_but_works(word);
            if (actual == (wanted ? wanted->family : "UND") || (works && actual != "UND")) continue;
            INFO("bytes " << std::hex << (word & 0xFF) << " " << (word >> 8 & 0xFF) << " " << third);
            CHECK(actual == (wanted ? wanted->family : "UND"));
        }
    }
}

TEST_CASE("ns32016_decoder: the codes that the FPU refuses are marked", "[decoder]") {
    for (uint8_t op = 0; op < 16; ++op) {
        const Instruction instruction = decode_bytes({0xBE, static_cast<uint8_t>(op << 2 | 1), 0});
        INFO("format 11, op " << int{op});
        CHECK(instruction.refused_by_fpu == (op == 0b0011 || op == 0b1001));
    }
}

TEST_CASE("ns32016_decoder: an index on an index passes over the inner one", "[decoder]") {
    // MOVD 0(R3)[R5:B][R4:B], R1 (MEASURED: PROBE6 operand.index-index)
    const Instruction instruction = decode_bytes({0x57, 0xE0, 0xE4, 0x5D, 0x00, 0xA2});
    CHECK(describe(instruction.operands[0]) == "read.4=R3+0:1[R4*1]");
    CHECK(instruction.length == 5);
}

TEST_CASE("ns32016_decoder: mode 10011 is memory relative to PC", "[decoder]") {
    const Instruction instruction = decode_bytes({0x57, 0x98, 0x04, 0x06});     // PROBE6 operand.mode-10011
    CHECK(describe(instruction.operands[0]) == "read.4=(PC+4:1)+6:1");
}
