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

#ifndef BEEBIUM_POINTING_POINTER_FOLLOWER_HPP
#define BEEBIUM_POINTING_POINTER_FOLLOWER_HPP

#include "../extension/PointingDevice.hpp"
#include "GuestRam.hpp"
#include "PointerEstimate.hpp"
#include "PointerSpace.hpp"
#include "PointerVariableSearch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

namespace beebium {

// The variables holding a guest's pointer, the ones followed first.
struct PointerVariables {
    std::vector<PointerVariable> x;
    std::vector<PointerVariable> y;
};

// Keeps the guest's pointer under the host's, by moving a pointing device.
//
// It works as a mouse does. Each movement of the host's pointer becomes
// counts by the guest's gain, the fraction carried to the next movement, so
// that however slowly the hand goes, its own path is what the guest's pointer
// draws; a count is asked for only once the fraction passes half a count and
// the unit a still hand is reported to wander. Once the guest's coordinates
// have been found in its RAM, where its pointer is seen to be adds a bias to
// that motion: a share of the error beyond what a count and that unit allow,
// and only on an axis the hand moved in the frame, so that a still hand moves
// nothing, ever. The bias slows the pointer by no more than a quarter of the
// hand's motion, so that it always goes with the hand, and hastens it by as
// much again while the error is beyond two character cells, so that a pointer
// arriving over the display is soon under the host's. Counts the guest loses,
// reads the wrong way, or keeps from going past an edge become an error the
// next movement closes; nothing is banked, the device never being left owing
// more than two frames of counts. This replaced a position servo, which
// steered at the error itself: every threshold it needed misbehaved where the
// error hovers about a count, which is slow, careful drawing. Until the
// coordinates are found there is no bias.
//
// Not thread safe.
class PointerFollower {
public:
    explicit PointerFollower(PointingDevice& device) : device_(device) {}

    // Where the guest's software is documented to keep its pointer.
    void know(const PointerVariables& variables) {
        x_.search.know(variables.x);
        y_.search.know(variables.y);
    }

    // Where an earlier search found it.
    void remember(const PointerVariables& variables) {
        for (const auto& v : variables.x) x_.search.remember(v);
        for (const auto& v : variables.y) y_.search.remember(v);
    }

    // The host's pointer is here.
    void point_at(GraphicsPoint target) {
        target_ = target;
        if (last_report_) {
            move(target.x - last_report_->x, target.y - last_report_->y);
        } else if (!observed_) {
            estimate_.arrive(target);
        }
        last_report_ = target;
    }

    // The host's pointer moved by this many graphics units.
    void move_by(double dx, double dy) {
        target_.reset();
        last_report_.reset();
        move(dx, dy);
    }

    // The host's pointer is not over the display.
    void leave() {
        target_.reset();
        last_report_.reset();
        estimate_.lose_contact();
        for (Axis* axis : {&x_, &y_}) {
            axis->carried = 0.0;
            axis->moved = 0.0;
            axis->held = false;
            axis->last_position.reset();
        }
    }

    // Once a frame of emulated time, on the emulation thread.
    void frame(const GuestRam& ram) {
        const auto owed = device_.owed();
        const int64_t x_emitted = x_.requested - owed.x;
        const int64_t y_emitted = y_.requested - owed.y;
        x_.search.frame(ram, x_.requested, x_emitted, y_emitted);
        y_.search.frame(ram, y_.requested, y_emitted, x_emitted);

        const auto x = x_.search.found();
        const auto y = y_.search.found();
        observed_ = x && y;
        bool converged = false;
        bool constrained = false;
        if (observed_) {
            estimate_.place({x->position, y->position}, x->units_per_count,
                            y->units_per_count, estimate_.in_contact());
            x_.watch(*x, x_emitted);
            y_.watch(*y, y_emitted);
            if (target_) {
                request({x_.bias(*x, target_->x, owed.x), y_.bias(*y, target_->y, owed.y)});
                converged = x_.within_cell && y_.within_cell;
                constrained = (x_.held && !x_.within_cell) || (y_.held && !y_.within_cell);
            }
        }
        x_.moved = 0.0;
        y_.moved = 0.0;
        converged_.update(converged);
        constrained_.update(constrained);
        if (!observed_) converged_ = constrained_ = {};
    }

    // Whether the guest's own coordinates are being read.
    bool observed() const { return observed_; }
    // Where the guest's pointer is: read, or estimated; nothing before the
    // first position.
    const std::optional<GraphicsPoint>& position() const { return estimate_.position(); }
    // The guest's pointer is within a character cell of the host's.
    bool converged() const { return converged_.value; }
    // The guest is keeping its pointer from where the host's is.
    bool constrained() const { return constrained_.value; }

    PointerVariables variables(const GuestRam& ram) const {
        return {x_.search.variables(ram), y_.search.variables(ram)};
    }

private:
    // Counts the guest may ignore before it is taken to be holding its pointer.
    // A program polling OSWORD 64 without pause loses runs of them.
    static constexpr int64_t COUNTS_TO_BLOCK = 48;
    // A MODE 4 character cell. The guest is a frame behind a moving hand, so
    // anything much closer would be reached only when the hand stopped.
    static constexpr double CELL_UNITS = 32.0;
    // A tenth of a second.
    static constexpr int FRAMES_TO_SETTLE = 5;
    // How often frame() is called.
    static constexpr double FRAMES_PER_SECOND = 50.0;
    // The share of the error, in counts, added to a frame's motion.
    static constexpr double BIAS_GAIN = 0.3;
    // The most that share may be, as a part of the hand's motion in the
    // frame: a quarter, unseen in the drawing. While the error is beyond two
    // character cells it may hasten the guest's pointer by the whole of the
    // motion, so that a pointer arriving over the display is soon under the
    // host's; it never slows it by more than the quarter, or a pointer kept
    // at an edge would not move when the hand came back.
    static constexpr double BIAS_SHARE = 0.25;
    static constexpr double BIAS_SHARE_FAR = 1.0;
    static constexpr double FAR_UNITS = 2 * CELL_UNITS;
    // How far a hand at rest is reported to wander either way, in graphics
    // units.
    static constexpr double WANDER_UNITS = 1.0;
    // The frames of counts the device may be left owing.
    static constexpr double FRAMES_OWED = 2.0;

    struct Axis {
        PointerVariableSearch search;
        int64_t requested = 0;
        double carried = 0.0;  // the fraction of a count, of motion and bias, not yet asked for
        double moved = 0.0;    // the hand's motion this frame, in counts
        std::optional<double> last_position{};
        int64_t emitted_at_last_move = 0;
        bool held = false;  // counts passed without the pointer moving
        bool within_cell = false;

        // The hand moved by this many counts: the whole counts of it, and of
        // any fraction carried.
        int32_t motion(double counts, double units_per_count) {
            moved += counts;
            return carry(counts, units_per_count);
        }

        // The whole counts of what is carried, with this added. A count is
        // asked for only once the fraction passes half a count and the unit
        // a still hand is reported to wander, so that such a hand moves
        // nothing; going back, the hand goes that unit either way, twice,
        // before the pointer follows.
        int32_t carry(double counts, double units_per_count) {
            carried += counts;
            const double past = 0.5 + WANDER_UNITS / units_per_count;
            double whole = 0.0;
            if (carried > past) whole = std::ceil(carried - past);
            if (carried < -past) whole = -std::ceil(-carried - past);
            carried -= whole;
            return static_cast<int32_t>(whole);
        }

        // Whether the guest is holding its pointer, as a status only.
        void watch(const PointerVariableSearch::Found& found, int64_t emitted) {
            if (found.position != last_position) {
                last_position = found.position;
                emitted_at_last_move = emitted;
                held = false;
            } else if (std::llabs(emitted - emitted_at_last_move) >= COUNTS_TO_BLOCK) {
                held = true;
            }
        }

        // The counts of bias to add to this frame's motion: a share of how
        // far the guest's pointer will be from the hand once the counts owed
        // have arrived, beyond the half count it can be no nearer than and
        // the unit a still hand is reported to wander; no more than a part of
        // the hand's motion this frame; and none on an axis the hand did not
        // move. Without the half count and the unit, a hand still between
        // two counts would have the pointer go from one to the other and back.
        int32_t bias(const PointerVariableSearch::Found& found, double target, int32_t owed) {
            within_cell = std::abs(target - found.position) <= CELL_UNITS;
            if (moved == 0.0) return 0;
            const double off = target - found.position - owed * found.units_per_count;
            const double near = found.units_per_count / 2 + WANDER_UNITS;
            const double error =
                std::copysign(std::max(std::abs(off) - near, 0.0), off) / found.units_per_count;
            const bool far = std::abs(target - found.position) > FAR_UNITS;
            const double hastening = (far ? BIAS_SHARE_FAR : BIAS_SHARE) * std::abs(moved);
            const double slowing = BIAS_SHARE * std::abs(moved);
            return carry(moved > 0 ? std::clamp(BIAS_GAIN * error, -slowing, hastening)
                                   : std::clamp(BIAS_GAIN * error, -hastening, slowing),
                         found.units_per_count);
        }
    };

    // A condition that changes only after holding for a while.
    struct Settled {
        bool value = false;
        int frames = 0;
        void update(bool now) {
            frames = now == value ? 0 : frames + 1;
            if (frames >= FRAMES_TO_SETTLE) {
                value = now;
                frames = 0;
            }
        }
    };

    void move(double dx, double dy) {
        const double x_units = estimate_.x_units_per_count();
        const double y_units = estimate_.y_units_per_count();
        request({x_.motion(dx / x_units, x_units), y_.motion(dy / y_units, y_units)});
    }

    // No more than the device can pass in a couple of frames is left owing;
    // the rest is dropped.
    void request(PointerCounts counts) {
        const auto owed = device_.owed();
        const auto most =
            static_cast<int32_t>(FRAMES_OWED * device_.counts_per_second() / FRAMES_PER_SECOND);
        counts.x = std::clamp(owed.x + counts.x, -most, most) - owed.x;
        counts.y = std::clamp(owed.y + counts.y, -most, most) - owed.y;
        if (counts.x == 0 && counts.y == 0) return;
        x_.requested += counts.x;
        y_.requested += counts.y;
        estimate_.advance(counts);
        device_.move(counts.x, counts.y);
    }

    PointingDevice& device_;
    PointerEstimate estimate_;
    std::optional<GraphicsPoint> target_;
    std::optional<GraphicsPoint> last_report_;
    Axis x_{PointerVariableSearch(static_cast<int>(GRAPHICS_WIDTH))};
    Axis y_{PointerVariableSearch(static_cast<int>(GRAPHICS_HEIGHT))};
    bool observed_ = false;
    Settled converged_;
    Settled constrained_;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_FOLLOWER_HPP
