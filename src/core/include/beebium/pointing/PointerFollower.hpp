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
        if (observed_) return;
        // An axis whose coordinate is read is steered by it, in frame().
        PointerCounts counts = estimate_.move_to(target);
        if (x_.placed) counts.x = 0;
        if (y_.placed) counts.y = 0;
        request(counts);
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

    // Once a frame of emulated time, on the emulation thread. `display` is
    // the frame on the screen, whose pixels across and lines down are the
    // likeliest units of a coordinate in the software's own; without it, a
    // coordinate found is taken to be in graphics units.
    void frame(const GuestRam& ram, const std::optional<FrameMetadata>& display = std::nullopt) {
        const auto owed = device_.owed();
        const auto activity = device_.activity();
        const int64_t x_emitted = x_.requested - owed.x;
        const int64_t y_emitted = y_.requested - owed.y;
        std::vector<int> x_grids;
        std::vector<int> y_grids;
        if (display) {
            for (const auto& region : display->regions) {
                if (region.pixel_width > 0) add_grid(x_grids, region.pixel_width);
            }
            if (x_grids.empty()) add_grid(x_grids, display->width);
            if (display->height > 0) y_grids.push_back(static_cast<int>(display->height) - 1);
        }
        x_.note_edge(target_ ? edge_of(target_->x, GRAPHICS_WIDTH) : 0);
        y_.note_edge(target_ ? edge_of(target_->y, GRAPHICS_HEIGHT) : 0);
        x_.search.frame(ram, x_.requested, x_emitted, y_emitted, settled(activity.x), x_grids,
                        x_.edge);
        y_.search.frame(ram, y_.requested, y_emitted, x_emitted, settled(activity.y), y_grids,
                        y_.edge);

        const auto x = x_.search.found();
        const auto y = y_.search.found();
        // Moving it by the counts its units ask for, before it can be placed.
        if (x || y) {
            estimate_.set_units_per_count(x ? x->units_per_count : estimate_.x_units_per_count(),
                                          y ? y->units_per_count : estimate_.y_units_per_count());
        }
        x_.placed = x && x->mapped;
        y_.placed = y && y->mapped;
        observed_ = x_.placed && y_.placed;
        if (!observed_ && target_) {
            press_at_edge(x_, target_->x, GRAPHICS_WIDTH, true);
            press_at_edge(y_, target_->y, GRAPHICS_HEIGHT, false);
            // One axis is read, the other not yet: the one read is steered
            // by what is read, so that it does not drift while the other's
            // mapping is learned.
            if (x_.placed) request({x_.steer(*x, target_->x, x_emitted, owed.x), 0});
            if (y_.placed) request({0, y_.steer(*y, target_->y, y_emitted, owed.y)});
        }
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
    // How long after the pulse wave's last edge a reading waits for the
    // guest to have served it: the AMX ROM in *ART answers the interrupt up to
    // 2.4 ms late (p99, measured when the engine's ceiling was set), and one
    // read sooner may hold half a count.
    static constexpr uint32_t SETTLE_TICKS = 3000;

    static bool settled(const PointerAxisActivity& axis) {
        return !axis.counting && axis.ticks_since_edge >= SETTLE_TICKS;
    }

    // A mode's pixels across, and twice them, as software may keep a
    // coordinate in either.
    static void add_grid(std::vector<int>& grids, uint32_t pixels) {
        for (const int extreme : {static_cast<int>(pixels) - 1, 2 * static_cast<int>(pixels) - 1}) {
            if (std::find(grids.begin(), grids.end(), extreme) == grids.end()) {
                grids.push_back(extreme);
            }
        }
    }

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
        int pressed = 0;  // the edge of the screen pressed against: -1, 1, or none
        bool placed = false;  // its coordinate is read, and where it is on the screen known
        // The edge the host's pointer was last at, the way counts go, for a
        // while after it left: the guest's comes to it later, by the counts
        // still owed.
        int edge = 0;
        int frames_from_edge = 0;

        void note_edge(int now) {
            if (now != 0) {
                edge = now;
                frames_from_edge = 0;
            } else if (++frames_from_edge > EDGE_HELD_FRAMES) {
                edge = 0;
            }
        }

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
    // How near the screen's edge the host's pointer counts as at it: a MODE 2
    // pixel, the widest, whose last is 1272 across.
    static constexpr double EDGE_UNITS = 8.0;
    // How long after the host's pointer leaves an edge the guest's may still
    // come to it: a second, the most counts owed at the pace a backlog runs.
    static constexpr int EDGE_HELD_FRAMES = 50;
    // Counts kept owed towards an edge pressed against: two batches.
    static constexpr int32_t EDGE_PRESS_COUNTS = 32;
    // The host's pointer is at the edge of the screen, so the guest's
    // belongs at the edge too. Until a coordinate is found and its mapping
    // known, the counts that took the estimate there may leave the guest
    // short of it;
    // pressing on while the host's pointer stays there takes it the rest of
    // the way and holds it still where its software stops it, which is what
    // tells the search where the edge is. A couple of batches are kept owed
    // towards the edge, and whatever is left of them is dropped when the
    // host's pointer leaves it, so that the guest's does not run on.
    // Which edge of the screen a coordinate of the host's pointer is at, the
    // way counts go: -1, 1, or 0 for neither.
    static int edge_of(double target, double extent) {
        return target <= EDGE_UNITS ? -1 : target >= extent - 1 - EDGE_UNITS ? 1 : 0;
    }

    void press_at_edge(Axis& axis, double target, double extent, bool is_x) {
        const int edge = edge_of(target, extent);
        const auto owed_now = device_.owed();
        const int32_t owed = is_x ? owed_now.x : owed_now.y;
        const auto ask = [&](int32_t counts) {
            request(is_x ? PointerCounts{counts, 0} : PointerCounts{0, counts});
        };
        if (axis.pressed != 0 && edge != axis.pressed) {
            if (owed * axis.pressed > 0) ask(-owed);
            axis.pressed = 0;
        }
        if (edge == 0 || axis.placed) return;
        axis.pressed = edge;
        if (owed * edge < EDGE_PRESS_COUNTS) ask(edge * EDGE_PRESS_COUNTS - owed);
    }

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
