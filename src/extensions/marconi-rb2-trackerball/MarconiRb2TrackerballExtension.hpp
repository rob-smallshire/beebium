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

#ifndef BEEBIUM_EXT_MARCONI_RB2_TRACKERBALL_EXTENSION_HPP
#define BEEBIUM_EXT_MARCONI_RB2_TRACKERBALL_EXTENSION_HPP

#include <beebium/pointing/QuadraturePointerExtension.hpp>

namespace beebium {

// Also sold as the Acorn Tracker Ball. 200 counts are one turn of the ball.
inline constexpr QuadraturePointerModel MARCONI_RB2_TRACKERBALL{
    "Marconi RB2 Tracker Ball",
    RB2_POINTER_WIRING,
    {{{"left", "Left"}, {"middle", "Middle"}, {"right", "Right"}}},
};

// CLI: --marconi-rb2-trackerball (no parameters).
class MarconiRb2TrackerballExtension : public QuadraturePointerExtension {
public:
    // Its software takes the interrupt ahead of the MOS, and reads the
    // direction 180 us after the edge at the latest, where half a count allows
    // it 508. So it can be twice as fast as the AMX Mouse: 976 counts a second.
    static constexpr QuadratureConfig CONFIG{.ticks_per_count = 1024};

    explicit MarconiRb2TrackerballExtension(const QuadratureConfig& config = CONFIG)
        : QuadraturePointerExtension(MARCONI_RB2_TRACKERBALL, config) {}
};

}  // namespace beebium

#endif  // BEEBIUM_EXT_MARCONI_RB2_TRACKERBALL_EXTENSION_HPP
