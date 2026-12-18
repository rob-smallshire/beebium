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


// The bus model and the clocks table against ns32k-probe's timing oracle: 2,837 loops that ran on a
// real NS32016 with an NS32081, replayed here from the events that the probes' own programs gave.

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Replay.hpp"

using namespace ns32k;
using ns32k::testing::Replay;

namespace {

const std::string kDataDirpath = NS32016_TEST_DATA_DIRPATH;

std::ifstream open(const std::string& filename) {
    std::ifstream stream(kDataDirpath + "/" + filename);
    if (!stream) throw std::runtime_error("cannot open " + filename);
    return stream;
}

template <typename T>
T lookup(const std::map<std::string, T>& table, const std::string& key) {
    const auto found = table.find(key);
    if (found == table.end()) throw std::runtime_error("unknown name: " + key);
    return found->second;
}

const std::map<std::string, Operation>& operations() {
    static const auto table = [] {
        std::map<std::string, Operation> result;
        for (int k = 0; k <= static_cast<int>(Operation::XORi); ++k) {
            const auto operation = static_cast<Operation>(k);
            result.emplace(name(operation), operation);
        }
        return result;
    }();
    return table;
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
    step.operation = lookup(operations(), word());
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

struct Row {
    Passes acorn, ideal, waiting;
    std::vector<Step> steps;
};

using RowKey = std::pair<std::string, std::string>;     // probe and row

const std::map<RowKey, Row>& rows() {
    static const auto table = [] {
        std::map<RowKey, Row> result;
        std::vector<Step> steps;
        auto stream = open("timing-steps.txt");
        for (std::string line; std::getline(stream, line);) {
            std::istringstream in(line);
            std::string kind;
            in >> kind;
            if (kind == "s") {
                steps.push_back(parse_step(in));
                continue;
            }
            RowKey key;
            Row row;
            in >> key.first >> key.second;
            for (Passes* passes : {&row.acorn, &row.ideal, &row.waiting}) in >> passes->count >> passes->start >> passes->end;
            for (size_t index; in >> index;) row.steps.push_back(steps.at(index));
            result.emplace(key, std::move(row));
        }
        return result;
    }();
    return table;
}

struct OracleRow {
    RowKey key;
    std::string body, model, model_no_refresh;
};

std::vector<OracleRow> oracle() {
    std::vector<OracleRow> result;
    std::vector<std::string> header;
    auto stream = open("timing-oracle.tsv");
    for (std::string line; std::getline(stream, line);) {
        std::vector<std::string> cells;
        std::istringstream in(line);
        for (std::string cell; std::getline(in, cell, '\t');) cells.push_back(cell);
        if (header.empty()) {
            header = cells;
            continue;
        }
        const auto cell = [&](const std::string& column) -> std::string {
            for (size_t k = 0; k < header.size(); ++k) {
                if (header[k] == column) return k < cells.size() ? cells[k] : "";
            }
            throw std::runtime_error("no column " + column);
        };
        result.push_back({{cell("probe"), cell("row")}, cell("body"), cell("model"), cell("model_no_refresh")});
    }
    return result;
}

// Four passes to settle, then those that the Python timed, as its oracle.pass_clocks does.
Passes replay(const Row& row, const BoardTiming& board, int passes, int& unmeasured) {
    constexpr int kWarmUpPasses = 4;
    Replay chip(board, row.steps.front().address);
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

void compare(const BoardTiming& board, Passes Row::* expected, std::string OracleRow::* column) {
    int unmeasured = 0;
    size_t compared = 0;
    for (const OracleRow& entry : oracle()) {
        INFO("PROBE" << entry.key.first << " row " << entry.key.second << ": " << entry.body);
        const auto found = rows().find(entry.key);
        REQUIRE(found != rows().end());
        const Passes& wanted = found->second.*expected;
        const Passes actual = replay(found->second, board, wanted.count, unmeasured);
        CHECK(actual.start == wanted.start);
        CHECK(actual.end == wanted.end);
        if (column) CHECK(actual.mean() == entry.*column);
        ++compared;
    }
    CHECK(compared == 2837);
    CHECK(unmeasured == 0);
}

}  // namespace

TEST_CASE("ns32016_timing: every oracle loop replays to the clock on Acorn's board", "[timing]") {
    compare(kAcorn32016Board, &Row::acorn, &OracleRow::model);
}

TEST_CASE("ns32016_timing: every oracle loop replays to the clock without refresh", "[timing]") {
    compare(kIdealBoard, &Row::ideal, &OracleRow::model_no_refresh);
}

// No such board was measured, and the published table has no column for one: this is the Python's word.
TEST_CASE("ns32016_timing: every oracle loop replays to the clock with a wait state", "[timing]") {
    compare(BoardTiming{64, 1}, &Row::waiting, nullptr);
}
