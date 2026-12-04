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

#ifndef BEEBIUM_POINTING_POINTER_WIRING_HPP
#define BEEBIUM_POINTING_POINTER_WIRING_HPP

#include "QuadratureEngine.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace beebium {

// How a pointing device's axes and buttons reach the User Port's pins. In
// every wiring the X axis's pulse wave is on CB1 and the Y axis's on CB2; the
// other wave of each axis, and the buttons, are on port B.
struct PointerWiring {
    // The levels of an axis's two waves in one phase.
    struct Levels {
        uint8_t pulse;  // on CB1 or CB2
        uint8_t level;  // on port B
    };

    struct Axis {
        std::array<Levels, 4> phases;  // a Gray sequence, the pulse wave high at rest
        uint8_t level_mask;
    };

    Axis x;
    Axis y;
    std::array<uint8_t, 3> button_masks;  // active low

    uint8_t cb1(const QuadratureEngine& engine) const {
        return x.phases[engine.x().phase()].pulse;
    }
    uint8_t cb2(const QuadratureEngine& engine) const {
        return y.phases[engine.y().phase()].pulse;
    }

    // The port B pins as the device drives them. Unused pins read 1.
    uint8_t port_b(const QuadratureEngine& engine) const {
        unsigned pins = 0xFF;
        if (!x.phases[engine.x().phase()].level) pins &= ~unsigned{x.level_mask};
        if (!y.phases[engine.y().phase()].level) pins &= ~unsigned{y.level_mask};
        for (size_t i = 0; i < button_masks.size(); ++i) {
            if (engine.button(i)) pins &= ~unsigned{button_masks[i]};
        }
        return static_cast<uint8_t>(pins);
    }
};

// The levels that make a positive count's falling pulse edge find the level
// wave high. An axis wired the other way round has the level inverted.
inline constexpr std::array<PointerWiring::Levels, 4> LEVEL_HIGH_FOR_POSITIVE{
    {{1, 0}, {1, 1}, {0, 1}, {0, 0}}};

// The AMX mouse: X1 on CB1, X2 on PB0, Y1 on CB2, Y2 on PB2, and the Execute,
// Move and Cancel buttons on PB5, PB6 and PB7. The AMX ROM leaves the PCR as
// the MOS does, so it is interrupted by falling edges, and it adds to a
// coordinate when it then reads the level high.
inline constexpr PointerWiring AMX_POINTER_WIRING{
    {LEVEL_HIGH_FOR_POSITIVE, 0x01},
    {LEVEL_HIGH_FOR_POSITIVE, 0x04},
    {0x20, 0x40, 0x80},
};

// The Marconi RB2 tracker ball: X1 on CB1, X2 on PB3, Y2 on CB2, Y1 on PB4, and
// the left, middle and right buttons on PB0, PB1 and PB2. Its software too
// counts right or up when a falling edge finds the level high.
inline constexpr PointerWiring RB2_POINTER_WIRING{
    {LEVEL_HIGH_FOR_POSITIVE, 0x08},
    {LEVEL_HIGH_FOR_POSITIVE, 0x10},
    {0x01, 0x02, 0x04},
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_WIRING_HPP
