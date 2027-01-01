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


// The bus model and the clocks tables against ns32k-probe's timing oracles: 3,067 loops that ran on a
// real 6 MHz board with an NS32016 Rev K and an NS32081 Rev D, and 3,681 on a 10 MHz board with a Rev R
// and a Rev E and one wait state on the ROM, replayed here from the events that the probes' own programs
// gave. Then the same programs on the core itself.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Data.hpp"
#include "Machine.hpp"
#include "Replay.hpp"

using namespace ns32k;
using namespace ns32k::testing;

namespace {

template <typename T>
T lookup(const std::map<std::string, T>& table, const std::string& key) {
    const auto found = table.find(key);
    if (found == table.end()) throw std::runtime_error("unknown name: " + key);
    return found->second;
}

const std::map<std::string, Mode> kModes = {
    {"register", Mode::Register}, {"immediate", Mode::Immediate}, {"absolute", Mode::Absolute},
    {"relative", Mode::Relative}, {"memory_relative", Mode::MemoryRelative}, {"external", Mode::External},
    {"tos", Mode::TopOfStack}, {"indexed_register", Mode::IndexedRegister}};

const std::map<std::string, Access> kAccesses = {
    {"read", Access::Read}, {"write", Access::Write}, {"rmw", Access::ReadModifyWrite},
    {"addr", Access::Address}, {"regaddr", Access::RegisterOrAddress}};

void set_fact(Facts& facts, const std::string& key, const std::string& text) {
    // The bits of a double, and an unsigned dividend, need all 64 bits; the rest may be negative.
    const auto value = static_cast<int64_t>(text[0] == '-' ? static_cast<uint64_t>(std::stoll(text)) : std::stoull(text));
    const auto word = static_cast<uint32_t>(value);
    if (key == "trap") facts.trap = static_cast<Trap>(value);
    else if (key == "source") facts.source = value;
    else if (key == "dest") facts.dest = value;
    else if (key == "source_bits") facts.source_bits = static_cast<uint64_t>(value);
    else if (key == "dest_bits") facts.dest_bits = static_cast<uint64_t>(value);
    else if (key == "address") facts.address = word;
    else if (key == "offset") facts.offset = static_cast<int32_t>(value);
    else if (key == "count") facts.count = static_cast<int32_t>(value);
    else if (key == "start") facts.start = static_cast<int32_t>(value);
    else if (key == "position") facts.position = static_cast<int32_t>(value);
    else if (key == "bound") facts.bound = static_cast<int32_t>(value);
    else if (key == "processor_register") facts.processor_register = static_cast<uint8_t>(value);
    else if (key == "registers") facts.registers = static_cast<uint8_t>(value);
    else if (key == "elements") facts.elements = word;
    else if (key == "limit") facts.limit = word;
    else if (key == "source_address") facts.source_address = word;
    else if (key == "dest_address") facts.dest_address = word;
    else if (key == "backward") facts.backward = value != 0;
    else if (key == "match") facts.match = value != 0;
    else if (key == "stopped") facts.stopped = value != 0;
    else if (key == "condition") facts.condition = value != 0;
    else throw std::runtime_error("unknown fact: " + key);
}

// The format is described in tools/generate_timing_steps.py.
Step parse_step(std::istringstream& in) {
    const auto word = [&in] { std::string text; in >> text; return text; };
    const auto number = [&in] { int value = 0; in >> value; return static_cast<uint8_t>(value); };
    const auto address = [&word] { return static_cast<uint32_t>(std::stoull(word(), nullptr, 16)); };
    Step step;
    step.operation = operation_named(word());
    step.address = address();
    step.basic = number();
    step.size = number();
    step.float_size = number();
    step.taken = number() != 0;
    step.next_address = address();
    step.operand_count = number();
    for (size_t k = 0; k < step.operand_count; ++k) {
        Operand& operand = step.operands.at(k);
        operand.mode = lookup(kModes, word());
        operand.access = lookup(kAccesses, word());
        operand.size = number();
        operand.address = address();
        operand.scale = number();
        const size_t displacements = number();
        for (size_t j = 0; j < displacements; ++j) operand.displacement_sizes.at(j) = number();
        operand.pointer_count = number();
        for (size_t j = 0; j < operand.pointer_count; ++j) operand.pointers.at(j) = address();
    }
    step.implied_count = number();
    for (size_t k = 0; k < step.implied_count; ++k) step.implied.at(k) = number();
    step.access_count = number();
    for (size_t k = 0; k < step.access_count; ++k) {
        ImpliedAccess& access = step.accesses.at(k);
        access.is_write = number() != 0;
        access.address = address();
        access.size = number();
    }
    if (!in) throw std::runtime_error("a step is cut short");
    for (std::string text; in >> text;) {
        const size_t equals = text.find('=');
        set_fact(step.facts, text.substr(0, equals), text.substr(equals + 1));
    }
    return step;
}

struct Passes {
    int count = 0;
    Clock start = 0;
    Clock end = 0;

    std::string mean() const {
        char text[32];
        std::snprintf(text, sizeof text, "%.2f", static_cast<double>(end - start) / count);
        return text;
    }
};

struct Loop {
    Passes acorn, ideal, waiting;
    std::vector<Step> steps;
};

using RowKey = std::pair<std::string, std::string>;     // probe and row

// One oracle and the files made from it, with the chips and the board it was measured on.
struct Oracle {
    const char* oracle_filename;
    const char* steps_filename;
    const char* programs_filename;
    const char* rows_filename;
    size_t loops;
    ChipRevision revision;
    BoardTiming board;
};

const Oracle kSixMhz{"timing-oracle.tsv", "timing-steps.txt", "timing-programs.tsv", "timing-rows.tsv",
                     3067, ChipRevision::KD, kAcorn32016Board};
// LK3 at PW1: one wait state on the ROM.
const Oracle kTenMhz{"timing-oracle-10mhz.tsv", "timing-steps-10mhz.txt", "timing-programs-10mhz.tsv",
                     "timing-rows-10mhz.tsv", 3681, ChipRevision::RE, BoardTiming{64, 0, 1}};

const std::map<RowKey, Loop>& loops(const Oracle& oracle) {
    static std::map<std::string, std::map<RowKey, Loop>> cache;
    const auto cached = cache.find(oracle.steps_filename);
    if (cached != cache.end()) return cached->second;
    auto table = [&] {
        std::map<RowKey, Loop> result;
        std::vector<Step> steps;
        auto stream = open_data(oracle.steps_filename);
        for (std::string line; std::getline(stream, line);) {
            std::istringstream in(line);
            std::string kind;
            in >> kind;
            if (kind == "s") {
                steps.push_back(parse_step(in));
                continue;
            }
            RowKey key;
            Loop row;
            in >> key.first >> key.second;
            for (Passes* passes : {&row.acorn, &row.ideal, &row.waiting}) in >> passes->count >> passes->start >> passes->end;
            for (size_t index; in >> index;) row.steps.push_back(steps.at(index));
            result.emplace(key, std::move(row));
        }
        return result;
    }();
    return cache.emplace(oracle.steps_filename, std::move(table)).first->second;
}

// Four passes to settle, then those that the Python timed, as its oracle.pass_clocks does.
Passes replay(const Loop& row, const BoardTiming& board, int passes, int& unmeasured,
              ChipRevision revision = ChipRevision::KD) {
    constexpr int kWarmUpPasses = 4;
    Replay chip(board, row.steps.front().address, chip_clocks(revision));
    const auto run = [&](int times) {
        for (int k = 0; k < times; ++k) {
            for (const Step& step : row.steps) chip.run(step);
        }
        return chip.time();
    };
    Passes result;
    result.count = passes;
    result.start = run(kWarmUpPasses);
    result.end = run(passes);
    unmeasured += chip.unmeasured();
    return result;
}

std::string describe(const Step& step) {
    // The Python gives 4 where the mnemonic has no length to choose, and no time depends on it.
    const auto has = [&](char letter) { return name(step.operation).find(letter) != std::string_view::npos; };
    std::ostringstream out;
    out << name(step.operation) << std::hex << " at " << step.address << " basic " << int{step.basic} << " size "
        << (has('i') ? int{step.size} : 0) << " float " << (has('f') ? int{step.float_size} : 0) << " taken " << step.taken << " next "
        << step.next_address;
    for (size_t k = 0; k < step.operand_count; ++k) {
        const Operand& operand = step.operands[k];
        out << "; " << static_cast<int>(operand.mode) << "/" << static_cast<int>(operand.access) << " size "
            << int{operand.size} << " scale " << int{operand.scale};
        if (operand.in_memory()) out << " at " << (operand.address & kAddressMask);
        for (const uint8_t size : operand.displacement_sizes) out << " +" << int{size};
        for (size_t j = 0; j < operand.pointer_count; ++j) out << " @" << operand.pointers[j];
    }
    for (size_t k = 0; k < step.implied_count; ++k) out << "; implied " << int{step.implied[k]};
    for (size_t k = 0; k < step.access_count; ++k) {
        const ImpliedAccess& access = step.accesses[k];
        out << (access.is_write ? "; write " : "; read ") << access.address << "/" << int{access.size};
    }
    return out.str();
}

void compare(const Oracle& oracle, const BoardTiming& board, Passes Loop::* expected, const char* column) {
    int unmeasured = 0;
    size_t compared = 0;
    for (const Row& entry : read_table(oracle.oracle_filename)) {
        INFO("PROBE" << entry.at("probe") << " row " << entry.at("row") << ": " << entry.at("body"));
        const auto found = loops(oracle).find({entry.at("probe"), entry.at("row")});
        REQUIRE(found != loops(oracle).end());
        const Passes& wanted = found->second.*expected;
        const Passes actual = replay(found->second, board, wanted.count, unmeasured, oracle.revision);
        CHECK(actual.start == wanted.start);
        CHECK(actual.end == wanted.end);
        if (column) CHECK(actual.mean() == entry.at(column));
        ++compared;
    }
    CHECK(compared == oracle.loops);
    CHECK(unmeasured == 0);
}

}  // namespace

TEST_CASE("ns32016_timing: every oracle loop replays to the clock on Acorn's board", "[timing]") {
    compare(kSixMhz, kAcorn32016Board, &Loop::acorn, "model");
}

TEST_CASE("ns32016_timing: every oracle loop replays to the clock without refresh", "[timing]") {
    compare(kSixMhz, kIdealBoard, &Loop::ideal, "model_no_refresh");
}

// No such board was measured, and the published table has no column for one: this is the Python's word.
TEST_CASE("ns32016_timing: every oracle loop replays to the clock with a wait state", "[timing]") {
    compare(kSixMhz, BoardTiming{64, 1}, &Loop::waiting, nullptr);
}

TEST_CASE("ns32016_timing: every 10 MHz oracle loop replays to the clock on that board", "[timing]") {
    compare(kTenMhz, kTenMhz.board, &Loop::acorn, "model");
}

TEST_CASE("ns32016_timing: every 10 MHz oracle loop replays to the clock without refresh", "[timing]") {
    compare(kTenMhz, BoardTiming{0, 0, 1}, &Loop::ideal, "model_no_refresh");
}

// No such board was measured: this is the Python's word, for two wait states on the ROM.
TEST_CASE("ns32016_timing: every 10 MHz oracle loop replays to the clock with two ROM waits", "[timing]") {
    compare(kTenMhz, BoardTiming{64, 0, 2}, &Loop::waiting, nullptr);
}

// TBIT, SBIT and CBIT, and IBIT each have a time of their own. The bit's number is in a register.
TEST_CASE("ns32016_timing: bits in memory take the board's time", "[timing]") {
    int compared = 0, unmeasured = 0;
    for (const Row& entry : read_table("timing-oracle.tsv")) {
        const std::string& body = entry.at("body");
        if (body.find("BIT") != 1 || !body.ends_with(" R1, 0(R3)")) continue;
        const Loop& row = loops(kSixMhz).at({entry.at("probe"), entry.at("row")});
        const Passes actual = replay(row, kAcorn32016Board, row.acorn.count, unmeasured);
        const double model = std::stod(actual.mean()), board = std::stod(entry.at("measured"));
        INFO(body << " takes " << model << " clocks, and " << board << " on the board");
        CHECK(std::abs(model / board - 1) < 0.015);
        ++compared;
    }
    CHECK(compared == 46);
}

// What PROBE9 timed for the first time, or timed better, against the board itself and not the model. Each
// kind's tolerance is how far the model is from the board there.
TEST_CASE("ns32016_timing: traps, returns, SETCFG, CHECK and conversions take the board's time", "[timing]") {
    struct Kind {
        const char* name;
        int loops;
        double tolerance;
        bool (*matches)(const std::string& body, const std::string& note);
    };
    static const Kind kKinds[] = {
        {"SVC", 2, 0.01, [](const std::string& body, const std::string&) { return body.starts_with("SVC"); }},
        {"BPT", 2, 0.01, [](const std::string& body, const std::string&) { return body.starts_with("BPT"); }},
        {"RETT", 1, 0.025, [](const std::string& body, const std::string&) { return body.ends_with("RETT 0; {k}n: LPRD SP, R6"); }},
        {"RETI", 1, 0.01, [](const std::string& body, const std::string&) { return body.ends_with("RETI; {k}n: LPRD SP, R6"); }},
        {"SETCFG", 1, 0.01, [](const std::string& body, const std::string&) { return body.starts_with("SETCFG"); }},
        {"CHECK above", 12, 0.035,
         [](const std::string& body, const std::string& note) { return body.starts_with("CHECK") && note == "above"; }},
        {"conversion of zero", 18, 0.005,
         [](const std::string& body, const std::string& note) {
             return (body.starts_with("ROUND") || body.starts_with("TRUNC") || body.starts_with("FLOOR")) &&
                    (note == "of 0.0" || note == "of -0.0");
         }},
    };
    const auto rows = read_table("timing-oracle.tsv");
    for (const Kind& kind : kKinds) {
        INFO(kind.name);
        int compared = 0, unmeasured = 0;
        for (const Row& entry : rows) {
            if (entry.at("probe") != "9" || !kind.matches(entry.at("body"), entry.at("note"))) continue;
            const Loop& row = loops(kSixMhz).at({entry.at("probe"), entry.at("row")});
            const double ours = std::stod(replay(row, kAcorn32016Board, row.acorn.count, unmeasured).mean());
            const double board = std::stod(entry.at("measured"));
            INFO(entry.at("body") << " takes " << ours << " clocks, and " << board << " on the board");
            CHECK(std::abs(ours / board - 1) < kind.tolerance);
            ++compared;
        }
        CHECK(compared == kind.loops);
        CHECK(unmeasured == 0);
    }
}

// The programs on the core, as ns32k_probe.timing.kernels runs them on its interpreter: every loop in
// order, since they share two buffers, for four passes. At each instruction the core's clock must be that
// of the Replay of what it did, for either revision of the chips. What it did on the third pass must be
// what the oracle was made from, and, with the revision the oracle was measured on, take as long.
static void run_on_core(const Oracle& oracle, const BoardTiming& board, ChipRevision revision) {
    constexpr int kPasses = 4;
    const auto hex = [](const Row& row, const std::string& column) {
        return static_cast<uint32_t>(std::stoul(row.at(column), nullptr, 16));
    };
    INFO("refresh " << board.refresh_count << ", wait states " << board.bus_extra << ", ROM waits "
                    << board.rom_wait << ", revision " << (revision == ChipRevision::KD ? "K/D" : "R/E"));
    CpuOptions options;
    options.revision = revision;
    const auto rows = read_table(oracle.rows_filename);
    std::map<RowKey, std::string> bodies;
    for (const Row& row : read_table(oracle.oracle_filename)) bodies[{row.at("probe"), row.at("row")}] = row.at("body");
    int compared = 0, unmeasured = 0;
    for (const Row& program : read_table(oracle.programs_filename)) {
        const std::string& probe = program.at("probe");
        TestMemory memory;
        memory.poke(0xFFFE00, 1, 0xFF);                     // no interrupt controller: nothing drives the bus
        memory.load(hex(program, "origin"), read_bytes("timing" + probe + ".bin"));
        for (const Row& row : rows) {
            if (row.at("probe") != probe) continue;
            INFO("PROBE" << probe << " row " << row.at("row"));
            const std::string& body = bodies.at({probe, row.at("row")});
            Cpu cpu(memory, board, options);
            Step step;
            cpu.record_to(&step);
            cpu.set(Register::CFG, 2);
            // The interpreter has one stack pointer, and PROBE9's frames are popped with S set.
            for (const Register id : {Register::SP0, Register::SP1}) cpu.set(id, hex(program, "stack"));
            for (size_t n = 0; n < 7; ++n) {
                cpu.set(static_cast<Register>(n), hex(row, "r" + std::to_string(n)));
            }
            for (size_t n = 0; n < 8; ++n) {
                cpu.set(static_cast<Register>(static_cast<size_t>(Register::F0) + n), hex(row, "f" + std::to_string(n)));
            }
            cpu.set(Register::PSR, hex(row, "psr"));
            memory.poke(hex(program, "counter"), 4, kPasses);
            cpu.set(Register::PC, hex(row, "start"));
            Replay chip(board, hex(row, "start"), chip_clocks(revision));
            int pass = 0;
            Loop actual, with_cycles;
            for (int steps = 0; cpu.get(Register::PC) != hex(program, "end"); ++steps) {
                REQUIRE(steps < 10000);
                if (cpu.get(Register::PC) == hex(row, "loop")) ++pass;
                StepStatus status;
                do status = cpu.step(kNoDeadline);
                while (status == StepStatus::BetweenElements);
                REQUIRE(status == StepStatus::Completed);
                chip.run(step);
                INFO(describe(step));
                REQUIRE(cpu.clock() == chip.time());
                if (pass == kPasses / 2 + 1) with_cycles.steps.push_back(step);
                if (step.operation == Operation::RETI) {
                    // The interpreter leaves out the end-of-interrupt cycles and the table's entry between
                    // them, so they are left out of what is compared.
                    REQUIRE(step.access_count == Replay::kRetiAccesses + 3);
                    std::rotate(step.accesses.begin(), step.accesses.begin() + 3, step.accesses.end());
                    step.access_count = Replay::kRetiAccesses;
                }
                if (pass == kPasses / 2 + 1) actual.steps.push_back(step);
            }
            // The results too are the interpreter's, which is not our code. It leaves out some flags, so those
            // are not compared, nor the F registers of a loop without floating point. For these it is wrong:
            // it keeps no carry for SUBC, does not know that EXT stops at 32 bits (MEASURED: PROBE6), and
            // always rounds to nearest. The named cases cover all three; PROBEB's are the same cases.
            static const std::set<RowKey> kInterpreterIsWrong{
                {"7", "43"},   {"7", "44"},   {"3", "736"},  {"3", "885"},  {"3", "888"},  {"3", "890"},
                {"B", "2480"}, {"B", "2481"}, {"B", "2062"}, {"B", "2211"}, {"B", "2214"}, {"B", "2216"}};
            const bool is_result_known = !kInterpreterIsWrong.contains({probe, row.at("row")});
            const auto after = [&](Register id, const std::string& column) {
                INFO(column << ": " << body);
                CHECK((!is_result_known || cpu.get(id) == hex(row, column + "_after")));
            };
            for (size_t n = 0; n < 8; ++n) after(static_cast<Register>(n), "r" + std::to_string(n));
            for (size_t n = 0; n < 8 && row.at("fpu") == "1"; ++n) {
                after(static_cast<Register>(static_cast<size_t>(Register::F0) + n), "f" + std::to_string(n));
            }
            after(cpu.get(Register::PSR) & psr::S ? Register::SP1 : Register::SP0, "sp");
            uint32_t hash = 0x811C9DC5;                 // FNV-1a
            for (uint32_t k = 0; k < 512; ++k) hash = (hash ^ memory.at(hex(program, "buffers") + k)) * 0x01000193;
            INFO("buffers: " << body);
            CHECK(hash == hex(row, "buffers_after"));
            const Loop& wanted = loops(oracle).at({probe, row.at("row")});
            REQUIRE(actual.steps.size() == wanted.steps.size());
            for (size_t k = 0; k < wanted.steps.size(); ++k) {
                REQUIRE(describe(actual.steps[k]) == describe(wanted.steps[k]));
            }
            CHECK(cpu.unmeasured_paths().empty());
            ++compared;
            if (revision != oracle.revision || board.refresh_count != oracle.board.refresh_count ||
                board.bus_extra != oracle.board.bus_extra || board.rom_wait != oracle.board.rom_wait) {
                continue;
            }
            const Passes time = replay(actual, oracle.board, wanted.acorn.count, unmeasured, revision);
            CHECK(time.start == wanted.acorn.start);
            CHECK(time.end == wanted.acorn.end);
            if (body.find("RETI") != std::string::npos) {
                // On the board that was timed, they make no difference to the total.
                CHECK(replay(with_cycles, oracle.board, wanted.acorn.count, unmeasured, revision).mean() ==
                      time.mean());
            }
        }
    }
    CHECK(static_cast<size_t>(compared) == oracle.loops);
    CHECK(unmeasured == 0);
}

TEST_CASE("ns32016_core_timing: the probes' loops, run by the core", "[timing]") {
    const BoardTiming board = GENERATE(kAcorn32016Board, kIdealBoard, BoardTiming{64, 1});
    const ChipRevision revision = GENERATE(ChipRevision::KD, ChipRevision::RE);
    run_on_core(kSixMhz, board, revision);
}

TEST_CASE("ns32016_core_timing: the 10 MHz board's loops, run by the core", "[timing]") {
    const BoardTiming board = GENERATE(BoardTiming{64, 0, 1}, BoardTiming{0, 0, 1}, BoardTiming{64, 0, 2});
    run_on_core(kTenMhz, board, ChipRevision::RE);
}
