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

// Replaying a pointer trace (#211): the events a client sent, fed to a
// follower over a guest at the times they arrived, and what the guest's
// pointer did as a few numbers.

#ifndef BEEBIUM_TESTS_POINTER_TRACE_REPLAY_HPP
#define BEEBIUM_TESTS_POINTER_TRACE_REPLAY_HPP

#include <beebium/pointing/PointerTrace.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace beebium::test {

// What a replay saw, frame by frame, as counts of what goes wrong in a drawing.
struct ReplayMetrics {
    int frames = 0;
    // The guest's pointer still for two frames while the hand went two counts.
    int stalls = 0;
    // A step of two counts or more after a still frame, under a slow hand.
    int cuts = 0;
    // A step against the hand's motion of two units or more on that axis.
    int reversals = 0;
    // Three frames or more of nothing asked on one axis and two counts or more
    // a frame on the other, the hand moving on both and two counts over the
    // run on the quiet one.
    int flats = 0;
    // The same, of what the guest's pointer did rather than what was asked.
    int seen_flats = 0;
    // Converged going false while the hand had been still for a tenth of a
    // second.
    int lost_while_still = 0;
};

// One frame of a replay.
struct ReplayFrame {
    GraphicsPoint moved{0, 0};              // the hand, in units, in the frame
    std::optional<GraphicsPoint> position;  // the guest's pointer after it
    PointerCounts asked{0, 0};              // of the device, in the frame
    bool converged = false;
};

// Counts what goes wrong, a frame at a time; `units` a count.
class ReplayMeter {
public:
    explicit ReplayMeter(double units = 4.0) : units_(units) {}

    void add(const ReplayFrame& f) {
        ++metrics_.frames;
        const double hand_counts = std::hypot(f.moved.x, f.moved.y) / units_;
        if (f.position && last_position_) {
            const GraphicsPoint step{f.position->x - last_position_->x,
                                     f.position->y - last_position_->y};
            if (step.x == 0 && step.y == 0) {
                ++still_;
                still_travel_ += hand_counts;
                metrics_.stalls += still_ == 2 && still_travel_ >= 2.0;
            } else {
                if (still_ >= 1 && std::max(std::abs(step.x), std::abs(step.y)) >= 2 * units_ &&
                    hand_counts < 1.5) {
                    ++metrics_.cuts;
                }
                still_ = 0;
                still_travel_ = 0;
            }
            if (std::abs(f.moved.x) >= 2 && step.x * f.moved.x < 0) ++metrics_.reversals;
            if (std::abs(f.moved.y) >= 2 && step.y * f.moved.y < 0) ++metrics_.reversals;
            seen_.add(step.x / units_, step.y / units_, f.moved, units_, metrics_.seen_flats);
        }
        asked_.add(f.asked.x, f.asked.y, f.moved, units_, metrics_.flats);
        if (f.position) last_position_ = f.position;

        const bool hand_still = f.moved.x == 0 && f.moved.y == 0;
        still_hand_ = hand_still ? still_hand_ + 1 : 0;
        if (was_converged_ && !f.converged && still_hand_ > 5) ++metrics_.lost_while_still;
        was_converged_ = f.converged;
    }

    const ReplayMetrics& metrics() const { return metrics_; }

private:
    // Runs of one axis quiet while the other goes.
    struct Flats {
        int run = 0;
        int quiet_axis = -1;
        double quiet_travel = 0;
        bool counted = false;

        void add(double x, double y, GraphicsPoint moved, double units, int& flats) {
            const bool both = moved.x != 0 && moved.y != 0;
            int quiet = -1;
            if (both && x == 0 && std::abs(y) >= 2) quiet = 0;
            if (both && y == 0 && std::abs(x) >= 2) quiet = 1;
            if (quiet < 0 || quiet != quiet_axis) {
                run = 0;
                quiet_travel = 0;
                counted = false;
            }
            quiet_axis = quiet;
            if (quiet < 0) return;
            ++run;
            quiet_travel += std::abs(quiet == 0 ? moved.x : moved.y) / units;
            if (!counted && run >= 3 && quiet_travel >= 2.0) {
                ++flats;
                counted = true;
            }
        }
    };

    double units_;
    ReplayMetrics metrics_;
    std::optional<GraphicsPoint> last_position_;
    int still_ = 0;
    double still_travel_ = 0;
    Flats asked_;
    Flats seen_;
    int still_hand_ = 0;
    bool was_converged_ = false;
};

// Feeds a trace's events for one pointer to `rig.follower` and steps a frame
// at each of its frames. `rig.run_to(fraction)` takes the guest to that part
// of the way through the frame, as the event's time places it between the
// frames either side; `rig.frame()` ends the frame and steps the follower;
// `rig.press(id, down)` sets a button. An empty pointer id is the first in the
// trace.
template <typename Rig>
ReplayMetrics replay_pointer_trace(const std::vector<PointerTraceRecord>& records, Rig& rig,
                                   std::string pointer_id = {}, double units = 4.0) {
    std::vector<const PointerTraceRecord*> mine;
    for (const auto& r : records) {
        const auto& id = r.is_frame ? r.frame.pointer_id : r.event.pointer_id;
        if (pointer_id.empty()) pointer_id = id;
        if (id == pointer_id) mine.push_back(&r);
    }
    ReplayMeter meter(units);
    ReplayFrame frame;
    std::optional<GraphicsPoint> hand;
    int64_t last_frame_us = 0;
    bool seen_frame = false;
    for (size_t i = 0; i < mine.size(); ++i) {
        const auto& r = *mine[i];
        if (r.is_frame) {
            rig.frame();
            const auto& done = rig.follower.last_frame();
            frame.position = done.position;
            frame.asked = done.asked;
            frame.converged = done.converged;
            meter.add(frame);
            frame = {};
            last_frame_us = r.frame.host_us;
            seen_frame = true;
            continue;
        }
        const auto& e = r.event;
        int64_t next_frame_us = -1;
        for (size_t j = i + 1; j < mine.size() && next_frame_us < 0; ++j) {
            if (mine[j]->is_frame) next_frame_us = mine[j]->frame.host_us;
        }
        double fraction = 0.0;
        if (seen_frame && next_frame_us > last_frame_us) {
            fraction = std::clamp(static_cast<double>(e.host_us - last_frame_us) /
                                      static_cast<double>(next_frame_us - last_frame_us),
                                  0.0, 1.0);
        }
        rig.run_to(fraction);
        for (const auto& [id, down] : e.buttons) rig.press(id, down);
        switch (e.input) {
            case PointerTraceEvent::Input::Position:
                if (hand) {
                    frame.moved.x += e.graphics.x - hand->x;
                    frame.moved.y += e.graphics.y - hand->y;
                }
                hand = e.graphics;
                rig.follower.point_at(e.graphics);
                break;
            case PointerTraceEvent::Input::Motion:
                frame.moved.x += e.graphics.x;
                frame.moved.y += e.graphics.y;
                rig.follower.move_by(e.graphics.x, e.graphics.y);
                break;
            case PointerTraceEvent::Input::Left:
                hand.reset();
                rig.follower.leave();
                break;
            case PointerTraceEvent::Input::None:
                break;
        }
    }
    return meter.metrics();
}

// A trace of a hand following `path` for `seconds`, reported `hz` times a
// second, with a frame every 40,000 cycles of a 2 MHz guest, and as many still
// frames after; frames carry only their time.
inline void write_hand_trace(std::ostream& out, const std::function<GraphicsPoint(double)>& path,
                             double seconds, double hz, const std::string& pointer_id,
                             int still_frames = 0) {
    char line[160];
    const int frames = static_cast<int>(seconds * 50);
    int event = 0;
    for (int n = 1; n <= frames + still_frames; ++n) {
        while (n <= frames && event / hz < n / 50.0) {
            const double t = event / hz;
            const GraphicsPoint at = path(t);
            std::snprintf(line, sizeof line, "E t=%lld cycle=%llu id=%s seq=%d at=%.2f,%.2f\n",
                          static_cast<long long>(t * 1e6),
                          static_cast<unsigned long long>((n - 1) * 40000ull), pointer_id.c_str(),
                          ++event, at.x, at.y);
            out << line;
        }
        std::snprintf(line, sizeof line, "F t=%lld cycle=%llu id=%s\n",
                      static_cast<long long>(n * 20000ll),
                      static_cast<unsigned long long>(n * 40000ull), pointer_id.c_str());
        out << line;
    }
}

}  // namespace beebium::test

#endif  // BEEBIUM_TESTS_POINTER_TRACE_REPLAY_HPP
