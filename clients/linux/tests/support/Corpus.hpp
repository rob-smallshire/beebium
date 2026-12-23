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

// Access to the keyboard mapping conformance corpus
// (tests/assets/keyboard-mappings, docs/keyboard-mapping-files.md 6).

#ifndef BEEBIUM_LINUX_TESTS_CORPUS_HPP
#define BEEBIUM_LINUX_TESTS_CORPUS_HPP

#include "keyboard/BbcKeyTable.hpp"
#include "keyboard/MappingFile.hpp"

#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace beebium::linux_client::testing {

inline std::string corpus_text(const std::string& filename) {
    std::ifstream file(std::string(BEEBIUM_KEYBOARD_CORPUS_DIRPATH) + "/" + filename);
    REQUIRE(file.good());
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

inline MappingFile corpus_mapping(const std::string& filename,
                                  const KeyboardClasses& keyboards = {"standard"}) {
    auto result = parse_mapping_file(corpus_text(filename), keyboards);
    if (auto* error = std::get_if<MappingFileError>(&result)) {
        FAIL(filename << ": " << error->reason);
    }
    return std::get<MappingFile>(std::move(result));
}

inline std::vector<BbcKeyEntry> rows_of(const Json& rows) {
    std::vector<BbcKeyEntry> entries;
    for (const auto& row : rows) {
        entries.push_back({row["character"].get<std::string>(),
                           static_cast<std::uint8_t>(row["ik"].get<int>()),
                           row["needsShift"].get<bool>(), row["name"].get<std::string>()});
    }
    return entries;
}

// The machines' catalogues a case may be resolved under: the top-level
// slice, a Model B's, under the empty name, and each of `catalogues` by its
// name, that slice with its `adds` rows as well (3.6).
inline std::map<std::string, BbcKeyTable> catalogues_of(const Json& corpus) {
    const std::vector<BbcKeyEntry> base = rows_of(corpus["catalogue"]["entries"]);
    std::map<std::string, BbcKeyTable> tables{{"", BbcKeyTable(base)}};
    const Json catalogues = corpus.value("catalogues", Json::object());
    for (const auto& [name, slice] : catalogues.items()) {
        std::vector<BbcKeyEntry> entries = base;
        for (const BbcKeyEntry& row : rows_of(slice.value("adds", Json::array()))) {
            entries.push_back(row);
        }
        tables.emplace(name, BbcKeyTable(entries));
    }
    return tables;
}

}  // namespace beebium::linux_client::testing

#endif  // BEEBIUM_LINUX_TESTS_CORPUS_HPP
