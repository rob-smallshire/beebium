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


// What instructions do: the Guide's worked examples, the named cases of cases.txt, and the flags and
// traps of every family against the Guide's semantics.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <iterator>
#include <random>
#include <regex>
#include <set>

#include "Data.hpp"
#include "Decoder.hpp"
#include "Machine.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

// "NAME=VALUE; ..." with the number of digits kept, as it says how long a piece of memory is.
using State = std::vector<std::pair<std::string, std::string>>;

State parse_state(const std::string& text) {
    static const std::regex kItem(R"(\s*([^=;]+)=([^;]+)\s*)");
    State state;
    for (std::sregex_iterator at(text.begin(), text.end(), kItem), end; at != end; ++at) {
        state.emplace_back((*at)[1], std::regex_replace((*at)[2].str(), std::regex(R"(\s+$)"), ""));
    }
    return state;
}

uint64_t number(const std::string& digits) { return std::stoull(digits, nullptr, 16); }

// The address that "4(SB)", "4(-4(FP))", "byte at H'1000" or "B@1000" means.
std::optional<uint32_t> address_of(const Machine& machine, const std::string& name) {
    static const std::regex kPlain(R"((?:[BWD]@|(?:byte|word|double word) at H')([0-9A-F]+))");
    static const std::regex kRelative(R"((-?\d+)\((.+)\))");
    std::smatch match;
    if (std::regex_match(name, match, kPlain)) return static_cast<uint32_t>(number(match[1]));
    if (!std::regex_match(name, match, kRelative)) return std::nullopt;
    const auto offset = static_cast<uint32_t>(std::stoi(match[1]));
    if (const auto base = register_named(match[2])) return (machine.cpu.get(*base) + offset) & kAddressMask;
    const auto pointer = address_of(machine, match[2]);
    if (!pointer) return std::nullopt;
    return (static_cast<uint32_t>(machine.memory.peek(*pointer, 4)) + offset) & kAddressMask;
}

int size_of(const std::string& name, const std::string& digits) {
    if (name.starts_with("B@") || name.starts_with("byte")) return 1;
    if (name.starts_with("W@") || name.starts_with("word")) return 2;
    if (name.starts_with("D@") || name.starts_with("double")) return 4;
    return static_cast<int>(digits.size() / 2);
}

void set_item(Machine& machine, const std::string& name, const std::string& digits) {
    if (const auto id = register_named(name)) {
        const uint64_t value = number(digits);
        machine.cpu.set(*id, static_cast<uint32_t>(value));
        if (digits.size() == 16) {
            machine.cpu.set(static_cast<Register>(static_cast<int>(*id) + 1), static_cast<uint32_t>(value >> 32));
        }
    } else if (const uint32_t flag = flag_named(name)) {
        const uint32_t psr = machine.cpu.get(Register::PSR) & ~flag;
        machine.cpu.set(Register::PSR, number(digits) ? psr | flag : psr);
    } else {
        const auto address = address_of(machine, name);
        REQUIRE(address);
        machine.memory.poke(*address, size_of(name, digits), number(digits));
    }
}

void set_state(Machine& machine, const State& state) {
    // Registers first, as memory may be named by them; then a pointer that 4(-4(FP)) goes through.
    static constexpr uint32_t kPointedAt = 0x6000;
    const auto is_memory = [](const std::string& name) { return name.find_first_of("(@'") != std::string::npos; };
    for (const auto& [name, digits] : state) {
        if (!is_memory(name)) set_item(machine, name, digits);
    }
    for (const auto& [name, digits] : state) {
        if (!is_memory(name)) continue;
        std::smatch match;
        if (std::regex_match(name, match, std::regex(R"(-?\d+\((.+\))\))"))) {
            machine.memory.poke(*address_of(machine, match[1]), 4, kPointedAt);
        }
        set_item(machine, name, digits);
    }
}

void check_item(const Machine& machine, const std::string& name, const std::string& digits,
                const std::optional<uint32_t>& address) {
    INFO(name << " should be " << digits);
    if (const auto id = register_named(name)) {
        uint64_t value = machine.cpu.get(*id);
        if (digits.size() == 16) {
            value |= uint64_t{machine.cpu.get(static_cast<Register>(static_cast<int>(*id) + 1))} << 32;
        }
        INFO("and is " << std::hex << value);
        CHECK(value == number(digits));
    } else if (const uint32_t flag = flag_named(name)) {
        CHECK(((machine.cpu.get(Register::PSR) & flag) != 0) == (number(digits) != 0));
    } else {
        REQUIRE(address);
        const uint64_t value = machine.memory.peek(*address, size_of(name, digits));
        INFO("and is " << std::hex << value);
        CHECK(value == number(digits));
    }
}

void check_example(const Row& row, int count, bool flags_are_complete) {
    Machine machine;
    const State before = parse_state(row.at("before")), after = parse_state(row.at("after"));
    set_state(machine, before);
    const auto code = from_hex(row.at("hex"));
    const uint32_t start = machine.cpu.get(Register::PC);
    machine.memory.load(start, code);
    // The operands are named by the registers as they are before: a destination may be one of them.
    std::vector<std::optional<uint32_t>> addresses;
    for (const auto& [name, digits] : after) addresses.push_back(address_of(machine, name));
    std::array<uint32_t, 8> general{};
    for (size_t n = 0; n < 8; ++n) general[n] = machine.cpu.get(static_cast<Register>(n));
    const uint32_t flags = machine.cpu.get(Register::PSR);

    uint32_t last = start;
    for (int k = 0; k < count; ++k) {
        last = machine.cpu.get(Register::PC);
        REQUIRE(machine.instruction() == StepStatus::Completed);
    }

    std::string trap;
    std::set<std::string> named;
    for (size_t k = 0; k < after.size(); ++k) {
        const auto& [name, digits] = after[k];
        named.insert(name);
        if (name == "trap") {
            trap = digits;
        } else {
            check_item(machine, name, digits, addresses[k]);
        }
    }
    const bool is_trap_expected = named.contains("trap");
    if (is_trap_expected) {
        CHECK(trap_name(machine.trapped()) == trap);
        // The frame is on the interrupt stack: the return address is the last instruction's.
        CHECK(machine.memory.peek(machine.cpu.get(Register::SP0), 4) == last);
    } else if (!named.contains("PC")) {
        CHECK(trap_name(machine.trapped()) == "");
    }
    for (size_t n = 0; n < 8; ++n) {
        const std::string name = "R" + std::to_string(n);
        if (!named.contains(name)) CHECK(machine.cpu.get(static_cast<Register>(n)) == general[n]);
    }
    if (!flags_are_complete || named.contains("PSR") || is_trap_expected) return;
    for (const std::string name : {"C", "T", "L", "F", "Z", "N"}) {
        INFO("flag " << name);
        if (!named.contains(name)) {
            CHECK((machine.cpu.get(Register::PSR) & flag_named(name)) == (flags & flag_named(name)));
        }
    }
}

bool needs_fpu(const std::vector<uint8_t>& code) {
    return code.at(0) == 0xBE || code.at(0) == 0x3E;     // formats 9 and 11
}

void check_examples(bool with_fpu) {
    int checked = 0;
    for (const Row& row : read_table("examples.tsv")) {
        if (needs_fpu(from_hex(row.at("hex"))) != with_fpu) continue;
        if (row.at("source").starts_with("SMR")) continue;          // there is no MMU
        INFO(row.at("page") << ": " << row.at("source"));
        check_example(row, 1, false);
        ++checked;
    }
    CHECK(checked == (with_fpu ? 15 : 100));
}

void check_cases(bool with_fpu) {
    for (const Row& row : read_table("cases.tsv")) {
        if (row.at("name").starts_with("fpu:") != with_fpu) continue;
        DYNAMIC_SECTION(row.at("name")) {
            INFO(row.at("source") << " [" << row.at("evidence") << "]");
            check_example(row, std::stoi(row.at("count")), true);
        }
    }
}

// --- flags and traps ----------------------------------------------------------------------------

struct Seen {
    uint32_t changed = 0;
    std::set<std::string> traps;
};

bool is_string(Operation operation) {
    switch (operation) {
        case Operation::MOVSi: case Operation::MOVST: case Operation::CMPSi: case Operation::CMPST:
        case Operation::SKPSi: case Operation::SKPST: return true;
        default: return false;
    }
}

// Runs an instruction with random registers, memory and flags.
void try_instruction(const std::vector<uint8_t>& code, std::mt19937& random, Seen& seen) {
    static constexpr uint32_t kInteresting[] = {0, 1, 0x7F, 0x80, 0x7FFF, 0x8000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF};
    Machine machine;
    const uint32_t salt = static_cast<uint32_t>(random());
    const bool sparse = random() % 4 == 0;                  // mostly zeros, so that some divisors are
    machine.memory.background = [salt, sparse](uint32_t address) {
        uint32_t mixed = (address ^ salt) * 0x9E3779B1u;
        mixed ^= mixed >> 15;
        return static_cast<uint8_t>(sparse ? 0 : mixed >> 8);
    };
    const bool strings = is_string(decode([&] {
        std::array<uint8_t, kMaxInstructionBytes> bytes{};
        std::copy(code.begin(), code.end(), bytes.begin());
        return bytes;
    }()).operation);
    for (int n = 0; n < 8; ++n) {
        const uint32_t value = random() % 3 ? static_cast<uint32_t>(random()) : kInteresting[random() % 9];
        machine.cpu.set(static_cast<Register>(n), strings && n == 0 ? value % 8 : value);
    }
    for (const Register id : {Register::FP, Register::SB, Register::SP0, Register::SP1}) {
        machine.cpu.set(id, 0x100000 + static_cast<uint32_t>(random()) % 0x100000);
    }
    machine.cpu.set(Register::PC, 0x300000);
    machine.memory.load(0x300000, code);
    if (random() % 8 == 0) machine.cpu.set(Register::CFG, 0);
    machine.cpu.set(Register::FSR, static_cast<uint32_t>(random()) & 0x1FF);
    const uint32_t flags = random() % 0x100 & (psr::C | psr::L | psr::F | psr::Z | psr::N);
    machine.cpu.set(Register::PSR, flags | (random() % 4 ? 0 : psr::U | psr::S));
    StepStatus status;
    do status = machine.cpu.step(1000);
    while (status == StepStatus::BetweenElements);
    if (const auto trap = machine.trapped()) {
        seen.traps.insert(trap_name(trap));
        // The saved PSR is the one from before the instruction.
        const uint32_t saved = static_cast<uint32_t>(machine.memory.peek(machine.cpu.get(Register::SP0) + 6, 2));
        seen.changed |= (saved ^ flags) & 0xFF;
    } else {
        seen.changed |= (machine.cpu.get(Register::PSR) ^ flags) & 0xFF;
    }
}

bool is_float_family(const std::string& family, const std::string& traps) {
    return traps.find("FPU") != std::string::npos || family == "MOVf" || family == "LFSR" || family == "SFSR";
}

void check_flags_and_traps(bool with_fpu) {
    std::map<std::string, std::vector<std::vector<uint8_t>>> encodings;
    for (const Row& row : read_table("decoder-vectors.tsv")) {
        if (row.at("origin") != "random") continue;
        const std::string& decoded = row.at("decoded");
        encodings[decoded.substr(0, decoded.find(' '))].push_back(from_hex(row.at("hex")));
    }
    std::mt19937 random(32016);
    for (const Row& row : read_table("semantics.tsv")) {
        const std::string& family = row.at("family");
        if (is_float_family(family, row.at("traps")) != with_fpu) continue;
        DYNAMIC_SECTION(family) {
            Seen seen;
            const auto& codes = encodings.at(family);
            for (int trial = 0; trial < 3000; ++trial) {
                try_instruction(codes[static_cast<size_t>(trial) % codes.size()], random, seen);
            }
            const bool is_mmu = family == "LMR" || family == "SMR" || family == "RDVAL" || family == "WRVAL";
            // There is no MMU: Trap (UND), but for a user program, which gets Trap (ILL).
            std::istringstream in(is_mmu ? "UND ILL" : row.at("traps"));
            std::set<std::string> wanted{std::istream_iterator<std::string>(in), {}};
            // The table has only the families that are privileged whatever their operands.
            if (family == "LPRi" || family == "SPRi") wanted.insert("ILL");
            CHECK(seen.traps == wanted);
            for (const std::string name : {"C", "T", "L", "F", "Z", "N"}) {
                INFO("flag " << name);
                const bool listed = row.at("flags").find(name) != std::string::npos;
                if (row.at("flags") == "*" || is_mmu) continue;
                CHECK(((seen.changed & flag_named(name)) != 0) == listed);
            }
        }
    }
}

}  // namespace

TEST_CASE("ns32016_examples: the Guide's worked examples, integer", "[instructions]") { check_examples(false); }
TEST_CASE("ns32016_cases: the checklist and the address registers", "[instructions]") { check_cases(false); }
TEST_CASE("ns32016_semantics: the flags and traps of every family, integer", "[instructions]") {
    check_flags_and_traps(false);
}
TEST_CASE("ns32016_examples: the Guide's worked examples, floating point", "[instructions]") {
    check_examples(true);
}
TEST_CASE("ns32016_cases: the checklist, floating point", "[instructions]") { check_cases(true); }
TEST_CASE("ns32016_semantics: the flags and traps of every family, floating point", "[instructions]") {
    check_flags_and_traps(true);
}
