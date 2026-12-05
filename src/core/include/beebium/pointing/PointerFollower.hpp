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
#include <deque>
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
// Once the guest's own coordinates have been found in its RAM, each frame
// plans a step afresh from where the guest's pointer is seen to be. The step
// goes straight towards the host's pointer, so a diagonal is one line with
// both axes arriving together, and it is no longer than the counts an axis
// passes to the guest in a frame, so that hardly any are left owed when the
// hand turns. A step stops short of the target rather than pass it.
//
// Counts passed within the time the guest takes to show one, a few
// milliseconds, are taken as on their way, so they are not asked for twice;
// any others it does not show were lost, as software busy drawing loses
// them, and are asked for again. Counts on their way may hold a step back
// but never turn it round.
//
// The host reports its pointer at its own rate, 60 or 120 times a second, not
// once a frame, so a steady hand seems to move by one report in a frame and
// two in the next. Where the hand is is taken over the last five frames, and
// the step aims there, not where it will be: a hand that stops would be gone
// past by as much as it was led, and the host's pointer is hidden, so a
// guest's a frame behind it is not seen to be. A hand is at rest when all
// its reports of the last three frames are within a few units of the latest,
// or when, going two counts a frame or more, it moved no more than that in
// the frame just gone; a slow hand often moves less in one frame than the
// last, and is still moving. A pointer that has come to rest under a hand at
// rest is not moved for less than a count and a half. A report further off
// than the guest goes in a frame is a jump, and the positions before it are
// forgotten. Until the coordinates are found it goes by an estimate.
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
        recent_targets_.clear();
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
            const double ticks_per_count = 1.0e6 / device_.counts_per_second();
            x_.see(*x, x_emitted, owed.x, ticks_per_count);
            y_.see(*y, y_emitted, owed.y, ticks_per_count);
            if (target_) {
                const GraphicsPoint aim = hand(x->units_per_count, y->units_per_count);
                const auto x_error = x_.steer(*x, target_->x, aim.x, x_emitted);
                const auto y_error = y_.steer(*y, target_->y, aim.y, y_emitted);
                const PointerCounts step = plan(x_error, y_error, x->units_per_count,
                                                y->units_per_count);
                request({x_error ? step.x - owed.x : -owed.x,
                         y_error ? step.y - owed.y : -owed.y});
                resting_ = step.x == 0 && step.y == 0 &&
                           stopped(x->units_per_count, y->units_per_count);
                converged = x_.within_cell && y_.within_cell;
                constrained = (x_.held && !x_.within_cell) || (y_.held && !y_.within_cell);
            }
            remember_target(x->units_per_count, y->units_per_count);
        } else {
            for (Axis* axis : {&x_, &y_}) axis->unsee();
            recent_targets_.clear();
        }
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
    // How long to leave a blocked pointer before trying it again, in case the
    // counts were only lost.
    static constexpr int FRAMES_TO_RETRY = 25;
    // A MODE 4 character cell. The guest is a frame behind a moving hand, so
    // anything much closer would be reached only when the hand stopped.
    static constexpr double CELL_UNITS = 32.0;
    // A tenth of a second.
    static constexpr int FRAMES_TO_SETTLE = 5;
    // How often frame() is called.
    static constexpr double FRAMES_PER_SECOND = 50.0;
    // The frames the hand's speed is taken over: a tenth of a second, in
    // which 60 or 120 host positions a second fall evenly.
    static constexpr size_t VELOCITY_FRAMES = 5;
    // How far a hand at rest is reported to wander, in graphics units: a
    // unit either way on each axis.
    static constexpr double REST_UNITS = 3.0;
    // A frame, in the 1 MHz ticks a count is timed in.
    static constexpr double FRAME_TICKS = 1.0e6 / FRAMES_PER_SECOND;
    // The longest a guest takes to show a count, in the same ticks: AMX Art,
    // busy plotting, took up to 3,200 of them. Counts passed longer ago than
    // this that it does not show were lost.
    static constexpr double GUEST_LATENCY_TICKS = 5000.0;

    struct Axis {
        PointerVariableSearch search;
        int64_t requested = 0;
        std::optional<double> last_position{};
        int64_t emitted_at_last_move = 0;
        std::optional<double> blocked_at{};  // how far off the target was
        int frames_blocked = 0;
        bool held = false;  // blocked, and not moved since
        bool within_cell = false;
        // Where the guest's pointer was seen last frame, and the counts passed
        // to it by then.
        std::optional<double> seen{};
        int64_t emitted_when_seen = 0;
        double in_flight = 0.0;  // counts passed it has yet to show

        // Counts passed in the frame just gone that the guest does not show
        // yet. Those passed earlier are taken to have arrived or been lost.
        void see(const PointerVariableSearch::Found& found, int64_t emitted, int32_t owed,
                 double ticks_per_count) {
            const double passed = static_cast<double>(emitted - emitted_when_seen);
            if (seen) {
                const double shown = (found.position - *seen) / found.units_per_count - in_flight;
                // Only counts passed within the time the guest takes to show
                // one can still be on their way; any others were lost. A
                // device still owing counts passed its last just now; one
                // that is not finished its frame's counts, one each
                // ticks_per_count from the frame's start, some time ago.
                const double most =
                    owed != 0 ? std::ceil(GUEST_LATENCY_TICKS / ticks_per_count)
                              : std::max(0.0, std::abs(passed) -
                                                  std::floor((FRAME_TICKS - GUEST_LATENCY_TICKS) /
                                                             ticks_per_count));
                const double bound = std::min(std::abs(passed), most);
                in_flight = std::clamp(passed - shown, passed < 0 ? -bound : 0.0,
                                       passed > 0 ? bound : 0.0);
            }
            seen = found.position;
            emitted_when_seen = emitted;
        }
        void unsee() {
            seen.reset();
            in_flight = 0.0;
        }

        // How far the guest's pointer has to go, in units, once the counts on
        // their way have arrived; nothing while it is being held.
        std::optional<double> steer(const PointerVariableSearch::Found& found, double target,
                                    double aim,
                                    int64_t emitted) {
            within_cell = std::abs(target - found.position) <= CELL_UNITS;
            double error = aim - (found.position + in_flight * found.units_per_count);
            // Counts on their way may hold a step back, but never turn it
            // round: if they do not all arrive, it would only come back.
            if (error * (aim - found.position) < 0) error = 0.0;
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
            if (blocked_at) return std::nullopt;
            return error;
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

    // This frame's step, in counts: straight towards the target, as far as
    // an axis goes in a frame at most, and short of the target rather than
    // past it.
    PointerCounts plan(std::optional<double> x_error, std::optional<double> y_error,
                       double x_units, double y_units) const {
        const double reach = this->reach();
        const double x = x_error ? *x_error / x_units : 0.0;
        const double y = y_error ? *y_error / y_units : 0.0;
        const double most = std::max(std::abs(x), std::abs(y));
        // A pointer at rest stays there for less than a count and a half, so
        // that a hand reported a unit this way and that does not nudge it.
        if (most < (resting_ ? 1.5 : 1.0)) return {0, 0};
        const double scale = std::min(most, reach) / most;
        return {static_cast<int32_t>(x * scale), static_cast<int32_t>(y * scale)};
    }

    // The counts an axis passes to the guest in a frame at most.
    double reach() const { return device_.counts_per_second() / FRAMES_PER_SECOND; }

    // Whether the host's pointer went from `from` to `to` faster than the
    // guest's can follow: a jump, not a motion.
    bool jumped(GraphicsPoint from, GraphicsPoint to, double x_units, double y_units) const {
        return std::abs((to.x - from.x) / x_units) > reach() ||
               std::abs((to.y - from.y) / y_units) > reach();
    }

    // The hand's motion a frame, over the last few frames: positions arrive
    // at the host's rate, not the frames', so one frame may see two of them
    // and the next one, and the motion over a single frame ripples. Nothing
    // just after a jump.
    GraphicsPoint hand_velocity(double x_units, double y_units) const {
        if (!target_ || recent_targets_.empty() || resting() || slowing(x_units, y_units) ||
            jumped(recent_targets_.back(), *target_, x_units, y_units)) {
            return {0, 0};
        }
        const double frames = static_cast<double>(recent_targets_.size());
        return {(target_->x - recent_targets_.front().x) / frames,
                (target_->y - recent_targets_.front().y) / frames};
    }

    // Where the hand is, from its last few positions: the latest of them may
    // be up to a host's report old, by an amount that varies, so a steady
    // hand's positions seem to jitter. On a straight run this is where it is;
    // on a curve it is a little inside; once the reports stop it is the last.
    GraphicsPoint hand(double x_units, double y_units) const {
        const GraphicsPoint velocity = hand_velocity(x_units, y_units);
        if (velocity.x == 0 && velocity.y == 0) return *target_;
        GraphicsPoint sum = *target_;
        for (const auto& p : recent_targets_) {
            sum.x += p.x;
            sum.y += p.y;
        }
        const double n = static_cast<double>(recent_targets_.size() + 1);
        return {sum.x / n + velocity.x * (n - 1) / 2, sum.y / n + velocity.y * (n - 1) / 2};
    }

    // Whether the hand is at rest: every position of the last three frames
    // is within a few units of where it is now. A host reports a
    // hand at rest where it is, or a unit or so off, if at all; a hand
    // moving however slowly gets further than that in a few frames.
    bool resting() const {
        if (!target_ || recent_targets_.size() < 3) return false;
        return std::all_of(recent_targets_.end() - 3, recent_targets_.end(),
                           [&](const GraphicsPoint& p) {
                               return std::hypot(target_->x - p.x, target_->y - p.y) <= REST_UNITS;
                           });
    }

    // Whether the hand has come to rest: it is resting, or it was going
    // fast and moved no further than a hand at rest is reported to in the
    // frame just gone. A host reporting 60 times a second or more cannot
    // miss a frame of a hand going two counts a frame.
    bool stopped(double x_units, double y_units) const {
        if (resting()) return true;
        if (!target_ || recent_targets_.empty() || !slowing(x_units, y_units)) return false;
        return std::hypot(target_->x - recent_targets_.back().x,
                          target_->y - recent_targets_.back().y) <= REST_UNITS;
    }

    // Whether a fast hand went less in the last frame than half what it
    // went a frame before that, on average: stopping. Aimed on at the speed
    // it had, the step would go past it by up to half a frame's motion, which
    // is under a count for a hand going under two counts a frame; slower, a
    // frame with a report fewer, or a unit of jitter, is no reason to stop.
    bool slowing(double x_units, double y_units) const {
        if (!target_ || recent_targets_.size() < 2) return false;
        const double last = std::hypot((target_->x - recent_targets_.back().x) / x_units,
                                       (target_->y - recent_targets_.back().y) / y_units);
        const double before = static_cast<double>(recent_targets_.size() - 1);
        const double usual =
            std::hypot((recent_targets_.back().x - recent_targets_.front().x) / x_units,
                       (recent_targets_.back().y - recent_targets_.front().y) / y_units) /
            before;
        return usual >= 2.0 && last < 0.5 * usual;
    }

    void remember_target(double x_units, double y_units) {
        if (!target_) {
            recent_targets_.clear();
            return;
        }
        // Its positions before it jumped are not where it is.
        if (!recent_targets_.empty() && jumped(recent_targets_.back(), *target_, x_units, y_units)) {
            recent_targets_.clear();
        }
        recent_targets_.push_back(*target_);
        if (recent_targets_.size() > VELOCITY_FRAMES) recent_targets_.pop_front();
    }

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
        device_.move(counts.x, counts.y);
    }

    PointingDevice& device_;
    PointerEstimate estimate_;
    std::optional<GraphicsPoint> target_;
    bool resting_ = false;  // the last step was none, for a hand at rest
    std::deque<GraphicsPoint> recent_targets_;  // at the last frames, the latest last
    Axis x_{PointerVariableSearch(static_cast<int>(GRAPHICS_WIDTH))};
    Axis y_{PointerVariableSearch(static_cast<int>(GRAPHICS_HEIGHT))};
    bool observed_ = false;
    Settled converged_;
    Settled constrained_;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_POINTER_FOLLOWER_HPP
