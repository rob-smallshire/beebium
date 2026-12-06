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

// Where each set of ROMs was found to keep its pointer, per user, so the next
// machine with those ROMs follows the mouse at once (#211).

#pragma once

#include "beebium/PlatformUtils.hpp"
#include "beebium/Sha1.hpp"
#include "beebium/pointing/PointerFollower.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace beebium::server {

class PointerVariableCache {
public:
    // For a machine fitted with the ROMs of these SHA-1s.
    explicit PointerVariableCache(
        const std::set<std::string>& rom_sha1s,
        std::filesystem::path filepath = beebium::platform::user_state_base_dirpath() /
                                         "pointer-variables.json")
        : filepath_(std::move(filepath)) {
        std::string all;
        for (const auto& sha1 : rom_sha1s) all += sha1;
        key_ = beebium::sha1_hex({reinterpret_cast<const uint8_t*>(all.data()), all.size()});
    }

    // Nothing if there is none, or the file cannot be read.
    PointerVariables load() const {
        try {
            const auto cache = read();
            if (!cache.contains(key_)) return {};
            return {variables(cache.at(key_).at("x")), variables(cache.at(key_).at("y"))};
        } catch (const nlohmann::json::exception&) {
            return {};
        }
    }

    // A failure to write costs a search next time, and nothing else.
    void save(const PointerVariables& found) const {
        if (found.x.empty() || found.y.empty()) return;
        auto cache = read();
        if (!cache.is_object()) cache = nlohmann::json::object();
        const nlohmann::json entry{{"x", json(found.x)}, {"y", json(found.y)}};
        if (cache.contains(key_) && cache[key_] == entry) return;
        cache[key_] = entry;

        std::error_code ec;
        std::filesystem::create_directories(filepath_.parent_path(), ec);
        auto new_filepath = filepath_;
        new_filepath += ".new";
        {
            std::ofstream file(new_filepath);
            file << cache.dump(2) << "\n";
            if (!file) return;
        }
        std::filesystem::rename(new_filepath, filepath_, ec);
    }

private:
    nlohmann::json read() const {
        std::ifstream file(filepath_);
        if (!file) return nlohmann::json::object();
        return nlohmann::json::parse(file, nullptr, /*allow_exceptions=*/false);
    }

    static nlohmann::json json(const std::vector<PointerVariable>& variables) {
        auto list = nlohmann::json::array();
        for (const auto& v : variables) {
            list.push_back({{"region", v.region},
                            {"address", v.address},
                            {"units_per_count", v.units_per_count},
                            {"lowest", v.lowest},
                            {"highest", v.highest},
                            {"scale", v.scale},
                            {"origin", v.origin},
                            {"mapped", v.mapped}});
        }
        return list;
    }

    static std::vector<PointerVariable> variables(const nlohmann::json& list) {
        std::vector<PointerVariable> variables;
        for (const auto& v : list) {
            PointerVariable variable{v.at("region").get<std::string>(),
                                     v.at("address").get<uint32_t>(),
                                     v.at("units_per_count").get<int>(), v.at("lowest").get<int>(),
                                     v.at("highest").get<int>()};
            // Before a search placed words in other units, every word it
            // found was in graphics units.
            variable.scale = v.value("scale", 1.0);
            variable.origin = v.value("origin", 0.0);
            variable.mapped = v.value("mapped", true);
            variables.push_back(std::move(variable));
        }
        return variables;
    }

    std::filesystem::path filepath_;
    std::string key_;
};

}  // namespace beebium::server
