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
#include "QuadratureEngine.hpp"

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
    GraphicsPoint carried{0, 0};            // unused by the servo, which carries nothing
    GraphicsPoint error{0, 0};              // the target less the position, in units
    const char* state = "unobserved";       // steering, or held
    PointerCounts asked{0, 0};              // since the frame before, of every kind
    PointerCounts owed{0, 0};               // at the start of the frame
    bool converged = false;
    bool constrained = false;
    const char* x_stage = "idle";  // each axis's search
    const char* y_stage = "idle";
};

// Keeps the guest's pointer under the host's, by moving a pointing device.
//
// Once the guest's own coordinates have been found in its RAM, each frame asks
// for the counts still missing, so one the guest lost is asked for again. Until
// then it goes by an estimate.
//
// A law that sent the hand's motion first and only a bias towards the error
// was tried against recorded hands, and lost: a guest that misreads counts
// opens an error that only asking for the whole of it again closes (#211).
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
        if (!observed_) request(estimate_.move_to(target));
    }

    // The host's pointer moved by this many graphics units.
    void move_by(double dx, double dy) {
        target_.reset();
        request(estimate_.move_by(dx, dy));
    }

    // The host's pointer is not over the display.
    void leave() {
        target_.reset();
        estimate_.lose_contact();
        for (Axis* axis : {&x_, &y_}) {
            axis->blocked_at.reset();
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
                            y->units_per_count, target_.has_value());
            if (target_) {
                request({x_.steer(*x, target_->x, x_emitted, owed.x),
                         y_.steer(*y, target_->y, y_emitted, owed.y)});
                converged = x_.within_cell && y_.within_cell;
                constrained = (x_.held && !x_.within_cell) || (y_.held && !y_.within_cell);
            }
        }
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
            last_frame_.state = x_.blocked_at || y_.blocked_at ? "held" : "steering";
        }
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
    // How long to leave a blocked pointer before trying it again, in case the
    // counts were only lost.
    static constexpr int FRAMES_TO_RETRY = 25;
    // A MODE 4 character cell. The guest is a frame behind a moving hand, so
    // anything much closer would be reached only when the hand stopped.
    static constexpr double CELL_UNITS = 32.0;
    // A tenth of a second.
    static constexpr int FRAMES_TO_SETTLE = 5;

    struct Axis {
        PointerVariableSearch search;
        int64_t requested = 0;
        std::optional<double> last_position{};
        int64_t emitted_at_last_move = 0;
        std::optional<double> blocked_at{};  // how far off the target was
        int frames_blocked = 0;
        bool held = false;  // blocked, and not moved since
        bool within_cell = false;

        // The counts to ask for.
        int32_t steer(const PointerVariableSearch::Found& found, double target, int64_t emitted,
                      int32_t owed) {
            const double error = target - found.position;
            within_cell = std::abs(error) <= CELL_UNITS;
            const bool arrived = std::abs(error) <= found.units_per_count;
            if (found.position != last_position || arrived) {
                last_position = found.position;
                held = false;
                try_again(emitted);
            } else if (blocked_at && (std::abs(error) < *blocked_at ||
                                      ++frames_blocked >= FRAMES_TO_RETRY)) {
                try_again(emitted);
            }
            if (!blocked_at && std::llabs(emitted - emitted_at_last_move) >= COUNTS_TO_BLOCK) {
                blocked_at = std::abs(error);
                frames_blocked = 0;
                held = true;
            }
            if (blocked_at) return -owed;
            return static_cast<int32_t>(error / found.units_per_count) - owed;
        }

        void try_again(int64_t emitted) {
            blocked_at.reset();
            emitted_at_last_move = emitted;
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

    // Only what the device will take, so that what it owes tells what it has
    // emitted.
    void request(PointerCounts counts) {
        const auto owed = device_.owed();
        const int32_t most = QuadratureConfig{}.max_owed;
        counts.x = std::clamp(counts.x, -most - owed.x, most - owed.x);
        counts.y = std::clamp(counts.y, -most - owed.y, most - owed.y);
        if (counts.x == 0 && counts.y == 0) return;
        x_.requested += counts.x;
        y_.requested += counts.y;
        asked_.x += counts.x;
        asked_.y += counts.y;
        device_.move(counts.x, counts.y);
    }

    PointingDevice& device_;
    PointerEstimate estimate_;
    std::optional<GraphicsPoint> target_;
    Axis x_{PointerVariableSearch(static_cast<int>(GRAPHICS_WIDTH))};
    Axis y_{PointerVariableSearch(static_cast<int>(GRAPHICS_HEIGHT))};
    bool observed_ = false;
    Settled converged_;
    Settled constrained_;
    PointerCounts asked_{0, 0};  // since the last frame
    PointerFollowerFrame last_frame_;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_FOLLOWER_HPP
