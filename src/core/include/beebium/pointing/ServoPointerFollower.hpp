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

#ifndef BEEBIUM_POINTING_SERVO_POINTER_FOLLOWER_HPP
#define BEEBIUM_POINTING_SERVO_POINTER_FOLLOWER_HPP

// THE A/B REFERENCE ONLY, NOT A PRODUCT OPTION (#211). The follower's law as
// it was at ccbedb67, before 375f7aa3: each frame asks for the whole error.
// BEEBIUM_POINTER_LAW=servo selects it, so that the law in PointerFollower can
// be compared with it under a real hand. This file goes when the comparison is
// over.

#include "../extension/PointingDevice.hpp"
#include "GuestRam.hpp"
#include "PointerFollower.hpp"
#include "PointerSpace.hpp"
#include "PointerVariableSearch.hpp"
#include "QuadratureEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <variant>

namespace beebium {

class ServoPointerFollower {
public:
    explicit ServoPointerFollower(PointingDevice& device) : device_(device) {}

    void know(const PointerVariables& variables) {
        x_.search.know(variables.x);
        y_.search.know(variables.y);
    }

    void remember(const PointerVariables& variables) {
        for (const auto& v : variables.x) x_.search.remember(v);
        for (const auto& v : variables.y) y_.search.remember(v);
    }

    void point_at(GraphicsPoint target) {
        target_ = target;
        if (!observed_) request(estimate_.move_to(target));
    }

    void move_by(double dx, double dy) {
        target_.reset();
        request(estimate_.move_by(dx, dy));
    }

    void leave() {
        target_.reset();
        estimate_.lose_contact();
        for (Axis* axis : {&x_, &y_}) {
            axis->blocked_at.reset();
            axis->held = false;
            axis->last_position.reset();
        }
    }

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
            last_frame_.state = x_.blocked_at || y_.blocked_at ? "servo-held" : "servo";
        }
        last_frame_.asked = asked_;
        last_frame_.owed = owed;
        last_frame_.converged = converged_.value;
        last_frame_.constrained = constrained_.value;
        last_frame_.x_stage = x_.search.stage();
        last_frame_.y_stage = y_.search.stage();
        asked_ = {0, 0};
    }

    bool observed() const { return observed_; }
    const std::optional<GraphicsPoint>& position() const { return estimate_.position(); }
    bool converged() const { return converged_.value; }
    bool constrained() const { return constrained_.value; }
    const PointerFollowerFrame& last_frame() const { return last_frame_; }

    PointerVariables variables(const GuestRam& ram) const {
        return {x_.search.variables(ram), y_.search.variables(ram)};
    }

private:
    static constexpr int64_t COUNTS_TO_BLOCK = 48;
    static constexpr int FRAMES_TO_RETRY = 25;
    static constexpr double CELL_UNITS = 32.0;
    static constexpr int FRAMES_TO_SETTLE = 5;

    // The estimate as it was at ccbedb67.
    class Estimate {
    public:
        const std::optional<GraphicsPoint>& position() const { return position_; }
        void lose_contact() { in_contact_ = false; }
        void place(GraphicsPoint position, double x_units_per_count, double y_units_per_count,
                   bool in_contact) {
            position_ = position;
            x_units_per_count_ = x_units_per_count;
            y_units_per_count_ = y_units_per_count;
            in_contact_ = in_contact;
        }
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
        void advance(PointerCounts counts) {
            if (!position_) return;
            position_ = clamp_to_graphics({position_->x + counts.x * x_units_per_count_,
                                           position_->y + counts.y * y_units_per_count_});
        }
        double x_units_per_count_ = 4.0;
        double y_units_per_count_ = 4.0;
        std::optional<GraphicsPoint> position_;
        bool in_contact_ = false;
        double carried_x_ = 0.0;
        double carried_y_ = 0.0;
    };

    struct Axis {
        PointerVariableSearch search;
        int64_t requested = 0;
        std::optional<double> last_position{};
        int64_t emitted_at_last_move = 0;
        std::optional<double> blocked_at{};
        int frames_blocked = 0;
        bool held = false;
        bool within_cell = false;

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
    Estimate estimate_;
    std::optional<GraphicsPoint> target_;
    Axis x_{PointerVariableSearch(static_cast<int>(GRAPHICS_WIDTH))};
    Axis y_{PointerVariableSearch(static_cast<int>(GRAPHICS_HEIGHT))};
    bool observed_ = false;
    Settled converged_;
    Settled constrained_;
    PointerCounts asked_{0, 0};
    PointerFollowerFrame last_frame_;
};

// The follower BEEBIUM_POINTER_LAW names: "servo" for the reference above,
// otherwise the product's. For the A/B comparison only.
class SelectedPointerFollower {
public:
    static bool servo_selected() {
        const char* law = std::getenv("BEEBIUM_POINTER_LAW");
        return law && std::strcmp(law, "servo") == 0;
    }

    SelectedPointerFollower(PointingDevice& device, bool servo)
        : follower_(make(device, servo)) {}
    explicit SelectedPointerFollower(PointingDevice& device)
        : SelectedPointerFollower(device, servo_selected()) {}

    void know(const PointerVariables& v) {
        std::visit([&](auto& f) { f.know(v); }, follower_);
    }
    void remember(const PointerVariables& v) {
        std::visit([&](auto& f) { f.remember(v); }, follower_);
    }
    void point_at(GraphicsPoint t) {
        std::visit([&](auto& f) { f.point_at(t); }, follower_);
    }
    void move_by(double dx, double dy) {
        std::visit([&](auto& f) { f.move_by(dx, dy); }, follower_);
    }
    void leave() {
        std::visit([](auto& f) { f.leave(); }, follower_);
    }
    void frame(const GuestRam& ram) {
        std::visit([&](auto& f) { f.frame(ram); }, follower_);
    }
    bool observed() const {
        return std::visit([](const auto& f) { return f.observed(); }, follower_);
    }
    const std::optional<GraphicsPoint>& position() const {
        return std::visit(
            [](const auto& f) -> const std::optional<GraphicsPoint>& { return f.position(); },
            follower_);
    }
    bool converged() const {
        return std::visit([](const auto& f) { return f.converged(); }, follower_);
    }
    bool constrained() const {
        return std::visit([](const auto& f) { return f.constrained(); }, follower_);
    }
    const PointerFollowerFrame& last_frame() const {
        return std::visit(
            [](const auto& f) -> const PointerFollowerFrame& { return f.last_frame(); },
            follower_);
    }
    PointerVariables variables(const GuestRam& ram) const {
        return std::visit([&](const auto& f) { return f.variables(ram); }, follower_);
    }

private:
    using Variant = std::variant<PointerFollower, ServoPointerFollower>;

    static Variant make(PointingDevice& device, bool servo) {
        if (servo) return Variant(std::in_place_type<ServoPointerFollower>, device);
        return Variant(std::in_place_type<PointerFollower>, device);
    }


    Variant follower_;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_SERVO_POINTER_FOLLOWER_HPP
