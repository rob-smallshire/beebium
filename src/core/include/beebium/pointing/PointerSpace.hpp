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

#ifndef BEEBIUM_POINTING_POINTER_SPACE_HPP
#define BEEBIUM_POINTING_POINTER_SPACE_HPP

#include "../FrameBuffer.hpp"

#include <algorithm>

namespace beebium {

// A position in frame pixels: the origin is the top left of the displayed
// area, as for the screen text APIs.
struct FramePoint {
    double x;
    double y;
};

// A position in graphics units, the space the AMX ROM keeps its pointer in and
// OSWORD 64 reports: 0 to 1279 from the left and 0 to 1023 from the bottom.
struct GraphicsPoint {
    double x;
    double y;
};

inline constexpr double GRAPHICS_WIDTH = 1280.0;
inline constexpr double GRAPHICS_HEIGHT = 1024.0;

inline GraphicsPoint clamp_to_graphics(GraphicsPoint point) {
    return {std::clamp(point.x, 0.0, GRAPHICS_WIDTH - 1.0),
            std::clamp(point.y, 0.0, GRAPHICS_HEIGHT - 1.0)};
}

// The width in frame pixels of the scanline `y` is on. Split screens have
// bands of different widths, each stretched over the whole picture.
inline double frame_width_at(const FrameMetadata& frame, double y) {
    for (const auto& region : frame.regions) {
        if (y < region.end_line && region.pixel_width > 0) return region.pixel_width;
    }
    return std::max<double>(frame.width, 1.0);
}

// A position off the displayed area is taken to its edge.
inline GraphicsPoint to_graphics(const FrameMetadata& frame, FramePoint point) {
    const double height = std::max<double>(frame.height, 1.0);
    const double y = std::clamp(point.y, 0.0, height - 1.0);
    return clamp_to_graphics({point.x * GRAPHICS_WIDTH / frame_width_at(frame, y),
                              GRAPHICS_HEIGHT - 1.0 - y * GRAPHICS_HEIGHT / height});
}

inline FramePoint to_frame(const FrameMetadata& frame, GraphicsPoint point) {
    const double height = std::max<double>(frame.height, 1.0);
    const double y = (GRAPHICS_HEIGHT - 1.0 - point.y) * height / GRAPHICS_HEIGHT;
    return {point.x * frame_width_at(frame, y) / GRAPHICS_WIDTH, y};
}

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_SPACE_HPP
