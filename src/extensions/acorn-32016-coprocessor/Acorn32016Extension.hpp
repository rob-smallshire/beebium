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

// The Acorn 32016 Co-Processor's plugin: the shared Extension32016 over this board (Board.hpp),
// its settings read through the co-processor's table of switches (Options.hpp).

#pragma once

#include "Board.hpp"
#include "Options.hpp"
#include "beebium/Extension.hpp"

class Acorn32016Extension : public Extension32016 {
public:
    Acorn32016Extension() : Extension32016(Options{}.clock_mhz) {}

    // The board's switches from the plugin's settings; throws, naming a setting it refuses.
    Options options_from_settings() const;

protected:
    BoardChoice board_from_settings() const override;
};
