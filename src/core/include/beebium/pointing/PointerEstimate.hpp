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

#ifndef BEEBIUM_POINTING_POINTER_ESTIMATE_HPP
#define BEEBIUM_POINTING_POINTER_ESTIMATE_HPP

#include "../extension/PointingDevice.hpp"
#include "PointerSpace.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace beebium {

// Where the guest's pointer is thought to be, and the counts that take it to
// where the host's is. While nothing observes the guest, the two pointers are
// taken to coincide when the host's arrives over the display, and the estimate
// moves by the counts asked for since.
class PointerEstimate {
public:
    // Where the guest's pointer is thought to be; nothing before the first
    // position.
    const std::optional<GraphicsPoint>& position() const { return position_; }

    // The next position is a new arrival.
    void lose_contact() { in_contact_ = false; }

    // The guest's pointer has been seen here, moving by this many units a count.
    void place(GraphicsPoint position, double x_units_per_count, double y_units_per_count,
               bool in_contact) {
        position_ = position;
        x_units_per_count_ = x_units_per_count;
        y_units_per_count_ = y_units_per_count;
        in_contact_ = in_contact;
    }

    // The counts that take the guest's pointer to `target`, to the nearest
    // whole count short of it; the fraction is left in the estimate.
    // What a count moves the guest's pointer, in graphics units, when its
    // position is not yet known.
    void set_units_per_count(double x_units_per_count, double y_units_per_count) {
        if (x_units_per_count > 0) x_units_per_count_ = x_units_per_count;
        if (y_units_per_count > 0) y_units_per_count_ = y_units_per_count;
    }
    double x_units_per_count() const { return x_units_per_count_; }
    double y_units_per_count() const { return y_units_per_count_; }

    PointerCounts move_to(GraphicsPoint target) {
        if (!in_contact_) {
            position_ = target;
            in_contact_ = true;
            return {0, 0};
        }
        const PointerCounts counts{whole((target.x - position_->x) / x_units_per_count_),
                                   whole((target.y - position_->y) / y_units_per_count_)};
        advance(counts);
        return counts;
    }

    // The counts for a motion of this many graphics units, carrying the
    // fraction to the next.
    PointerCounts move_by(double dx, double dy) {
        carried_x_ += dx / x_units_per_count_;
        carried_y_ += dy / y_units_per_count_;
        const PointerCounts counts{whole(carried_x_), whole(carried_y_)};
        carried_x_ -= std::trunc(carried_x_);
        carried_y_ -= std::trunc(carried_y_);
        advance(counts);
        return counts;
    }

private:
    static int32_t whole(double counts) {
        return static_cast<int32_t>(std::clamp(counts, -1.0e6, 1.0e6));
    }

    // The guest's software keeps its pointer on the screen.
    void advance(PointerCounts counts) {
        if (!position_) return;
        position_ = clamp_to_graphics({position_->x + counts.x * x_units_per_count_,
                                       position_->y + counts.y * y_units_per_count_});
    }

    // The AMX ROM's default, *SENSITIVITY 2.
    double x_units_per_count_ = 4.0;
    double y_units_per_count_ = 4.0;
    std::optional<GraphicsPoint> position_;
    bool in_contact_ = false;
    double carried_x_ = 0.0;
    double carried_y_ = 0.0;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_ESTIMATE_HPP
