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

#include "Acorn32016Extension.hpp"

Options Acorn32016Extension::options_from_settings() const {
    return options_from_table(option_table(), [this](const std::string& key) -> std::optional<std::string> {
        const auto value = config_value(key);
        if (!value) return std::nullopt;
        return std::string(*value);
    });
}

Extension32016::BoardChoice Acorn32016Extension::board_from_settings() const {
    const Options options = options_from_settings();
    return {coprocessor_board(options), options.rom, options.clock_mhz, "Acorn 32016", NS32016_VERSION};
}
