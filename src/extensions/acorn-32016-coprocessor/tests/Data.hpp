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
#include <cstdint>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Step.hpp"

namespace ns32k::testing {

inline std::ifstream open_data(const std::string& filename, std::ios::openmode mode = std::ios::in) {
    std::ifstream stream(std::string(NS32016_TEST_DATA_DIRPATH) + "/" + filename, mode);
    if (!stream) throw std::runtime_error("cannot open " + filename);
    return stream;
}

inline std::vector<uint8_t> read_bytes(const std::string& filename) {
    auto stream = open_data(filename, std::ios::in | std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// A row of a tab-separated file, whose first line names the columns.
using Row = std::map<std::string, std::string>;

inline std::vector<Row> read_table(const std::string& filename) {
    const auto split = [](const std::string& line) {
        std::vector<std::string> cells;
        std::istringstream in(line);
        for (std::string cell; std::getline(in, cell, '\t');) cells.push_back(cell);
        return cells;
    };
    auto stream = open_data(filename);
    std::string line;
    std::getline(stream, line);
    const auto columns = split(line);
    std::vector<Row> rows;
    while (std::getline(stream, line)) {
        const auto cells = split(line);
        Row& row = rows.emplace_back();
        for (size_t k = 0; k < columns.size(); ++k) row[columns[k]] = k < cells.size() ? cells[k] : "";
    }
    return rows;
}

inline std::vector<uint8_t> from_hex(const std::string& text) {
    std::vector<uint8_t> bytes;
    for (size_t k = 0; k + 1 < text.size(); k += 2) {
        bytes.push_back(static_cast<uint8_t>(std::stoul(text.substr(k, 2), nullptr, 16)));
    }
    return bytes;
}

inline Operation operation_named(const std::string& wanted) {
    static const auto table = [] {
        std::map<std::string, Operation> result;
        for (int k = 0; k <= static_cast<int>(Operation::XORi); ++k) {
            const auto operation = static_cast<Operation>(k);
            result.emplace(name(operation), operation);
        }
        return result;
    }();
    return table.at(wanted);
}

}  // namespace ns32k::testing
