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

// What a follower saw and did in one frame, for a trace (#211).
struct PointerFollowerFrame {
    std::optional<GraphicsPoint> target;    // the host's pointer
    bool observed = false;                  // the guest's coordinates are read
    std::optional<GraphicsPoint> position;  // the guest's pointer, as read
    GraphicsPoint carried{0, 0};            // counts not yet asked for
    GraphicsPoint error{0, 0};              // the target less the position, in units
    const char* state = "unobserved";       // near, far, far-held; the servo's own
    PointerCounts asked{0, 0};              // since the frame before, of every kind
    PointerCounts owed{0, 0};               // at the start of the frame
    bool converged = false;
    bool constrained = false;
    const char* x_stage = "idle";  // each axis's search
    const char* y_stage = "idle";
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
// nothing, ever. The bias is no more than a quarter of the hand's motion, so
// that the pointer always goes with the hand. Counts the guest loses, reads
// the wrong way, or keeps from going past an edge become an error the next
// movement closes; nothing is banked, the device never being left owing more
// than two frames of counts. This replaced a position servo, which
// steered at the error itself: every threshold it needed misbehaved where the
// error hovers about a count, which is slow, careful drawing. Until the
// coordinates are found there is no bias.
//
// All that is the law while the pointers are near. When they are more than
// two character cells apart, as when the host's pointer arrives over the
// display, the host's cursor is shown, and the guest's pointer is brought to
// it at a frame of counts a frame, both axes together, whether or not the
// hand moves, until within a count; an axis the pointer will not come along,
// at an edge or in a program not reading the mouse, is tried again every
// half second while the hand is still on it, so that nothing is pushed into
// a clamp. A drawing hand never gets so far from the pointer.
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
        far_ = false;
        estimate_.lose_contact();
        for (Axis* axis : {&x_, &y_}) {
            axis->carried = 0.0;
            axis->moved = 0.0;
            axis->held = false;
            axis->last_position.reset();
            axis->unblock();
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
                const double x_off = std::abs(target_->x - x->position);
                const double y_off = std::abs(target_->y - y->position);
                x_.within_cell = x_off <= CELL_UNITS;
                y_.within_cell = y_off <= CELL_UNITS;
                if (!far_ && (x_off > FAR_UNITS || y_off > FAR_UNITS)) {
                    far_ = true;
                    for (Axis* axis : {&x_, &y_}) axis->unblock();
                }
                if (far_) {
                    approach(*x, *y, owed);
                } else {
                    request({x_.bias(*x, target_->x, owed.x), y_.bias(*y, target_->y, owed.y)});
                }
                converged = x_.within_cell && y_.within_cell;
                constrained = (x_.held && !x_.within_cell) || (y_.held && !y_.within_cell);
            }
        }
        x_.moved = 0.0;
        y_.moved = 0.0;
        converged_.update(converged);
        constrained_.update(constrained);
        if (!observed_) converged_ = constrained_ = {};

        last_frame_ = {};
        last_frame_.target = target_;
        last_frame_.observed = observed_;
        if (observed_) {
            last_frame_.position = GraphicsPoint{x->position, y->position};
            if (target_) {
                last_frame_.error = {target_->x - x->position, target_->y - y->position};
            }
            last_frame_.state = !far_ ? "near" : x_.blocked || y_.blocked ? "far-held" : "far";
        }
        last_frame_.carried = {x_.carried, y_.carried};
        last_frame_.asked = asked_;
        last_frame_.owed = owed;
        last_frame_.converged = converged_.value;
        last_frame_.constrained = constrained_.value;
        last_frame_.x_stage = x_.search.stage();
        last_frame_.y_stage = y_.search.stage();
        asked_ = {0, 0};
    }

    // What the last frame saw and did.
    const PointerFollowerFrame& last_frame() const { return last_frame_; }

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
    // frame: a quarter, unseen in the drawing.
    static constexpr double BIAS_SHARE = 0.25;
    // Further apart than this, the guest's pointer is brought to the host's.
    static constexpr double FAR_UNITS = 2 * CELL_UNITS;
    // How long a pointer that would not come is left before it is tried
    // again: half a second.
    static constexpr int FRAMES_TO_RETRY = 25;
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
        bool blocked = false;  // the pointer would not come, so it is not sent
        int frames_blocked = 0;
        std::optional<double> tried_from{};  // where it was when last tried

        void unblock() {
            blocked = false;
            frames_blocked = 0;
            tried_from.reset();
        }

        // The whole counts that would bring the pointer to the hand on this
        // axis, once the counts owed have arrived; none while it is blocked,
        // but for a try every half second while the hand is still on it.
        double wanted(const PointerVariableSearch::Found& found, double target, int32_t owed) {
            const double error = target - found.position;
            if (tried_from) {
                if ((found.position - *tried_from) * error > 0) unblock();
                tried_from.reset();
            }
            if (!blocked && held) {
                blocked = true;
                frames_blocked = 0;
            }
            if (blocked) {
                ++frames_blocked;
                if (moved != 0.0 || frames_blocked % FRAMES_TO_RETRY != 0) return 0.0;
                tried_from = found.position;
            }
            return std::trunc(error / found.units_per_count - owed);
        }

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
            if (moved == 0.0) return 0;
            const double off = target - found.position - owed * found.units_per_count;
            const double near = found.units_per_count / 2 + WANDER_UNITS;
            const double error =
                std::copysign(std::max(std::abs(off) - near, 0.0), off) / found.units_per_count;
            const double most = BIAS_SHARE * std::abs(moved);
            return carry(std::clamp(BIAS_GAIN * error, -most, most), found.units_per_count);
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

    // The pointer is brought straight to the host's, both axes arriving
    // together, at a frame of counts a frame, whether or not the hand moves.
    // Arrived within a count, the bias takes over again.
    void approach(const PointerVariableSearch::Found& x, const PointerVariableSearch::Found& y,
                  PointerCounts owed) {
        double x_counts = x_.wanted(x, target_->x, owed.x);
        double y_counts = y_.wanted(y, target_->y, owed.y);
        const double most = std::max(std::abs(x_counts), std::abs(y_counts));
        const double reach = std::floor(device_.counts_per_second() / FRAMES_PER_SECOND);
        if (most > reach) {
            x_counts = std::trunc(x_counts * reach / most);
            y_counts = std::trunc(y_counts * reach / most);
        }
        if (most == 0.0 && !x_.blocked && !y_.blocked) {
            far_ = false;
            return;
        }
        request({static_cast<int32_t>(x_counts), static_cast<int32_t>(y_counts)});
    }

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
        asked_.x += counts.x;
        asked_.y += counts.y;
        if (!observed_) estimate_.advance(counts);
        device_.move(counts.x, counts.y);
    }

    PointingDevice& device_;
    PointerEstimate estimate_;
    std::optional<GraphicsPoint> target_;
    std::optional<GraphicsPoint> last_report_;
    Axis x_{PointerVariableSearch(static_cast<int>(GRAPHICS_WIDTH))};
    Axis y_{PointerVariableSearch(static_cast<int>(GRAPHICS_HEIGHT))};
    bool observed_ = false;
    bool far_ = false;  // apart by more than two cells, until brought together
    PointerCounts asked_{0, 0};  // since the last frame
    PointerFollowerFrame last_frame_;
    Settled converged_;
    Settled constrained_;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_FOLLOWER_HPP
