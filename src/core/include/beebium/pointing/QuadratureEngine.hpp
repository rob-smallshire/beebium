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

#ifndef BEEBIUM_POINTING_QUADRATURE_ENGINE_HPP
#define BEEBIUM_POINTING_QUADRATURE_ENGINE_HPP

#include "../extension/PointingDevice.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace beebium {

struct QuadratureConfig {
    // VIA ticks (1 MHz) one count takes at the most, so the ceiling on an
    // axis's speed: 2048 is 488 counts a second. Software has half of it, from
    // an edge of the pulse wave until the level wave changes, to read the
    // direction. The AMX ROM is offered the interrupt only after the MOS has
    // tried everything else: under MOS 1.20 it reads the direction 450 us
    // after the edge on an idle machine and up to 800 us after it on a busy
    // one, so a shorter count makes it move the wrong way. This ceiling is
    // still the bound the ROM's interrupt latency sets for working off a
    // backlog; pacing only lowers the rate when little is owed, as a real
    // mouse moving slowly goes slower (see QuadratureEngine::PACE_TICKS).
    //
    // The two axes share one horizon, the time the larger backlog takes at
    // the ceiling (or PACE_TICKS, if longer), and each spreads its counts
    // over it: the axis owing more runs at the ceiling and the other at the
    // ratio, so the pointer goes in a straight line to the hand, not along a
    // diagonal and then along one axis. Each count's length is still decided
    // as it starts, so a change in what either axis owes bends the path at
    // the next count.
    uint32_t ticks_per_count = 2048;
    // The most counts an axis may owe. Motion beyond it is dropped, so the
    // guest's pointer stops soon after the hand does.
    int32_t max_owed = 512;
};

// One axis of a quadrature encoder: a pulse wave, which software interrupts
// on, and a level wave, which it then reads for the direction of motion.
//
// The axis owes a signed number of counts and works them off by stepping a
// phase, 0 to 3, up for a positive count and down for a negative one. A count
// is a whole cycle, 0 back to 0, so that each wave rises once and falls once
// in it: software that interrupts on one edge of one wave, whichever edge it
// is, sees one interrupt per count. A count once begun is finished before a
// change of direction is looked at, so a reversal neither loses nor invents
// one.
//
// The level wave changes just before each edge of the pulse wave, not midway
// between two, which leaves software as long as possible to read it.
//
// A count's length is decided as it starts, from what is owed then: the owed
// counts spread over the horizon the engine gives, but never shorter than
// ticks_per_count. A slow hand owes a count or two a frame, and its counts
// then come 5 to 10 ms apart, as a real mouse's do. At the ceiling the level
// wave changes 1 ms after the pulse edge, and the AMX ROM in *ART, busy at
// some points of its frame, serves the interrupt up to 2 or 3 ms late: it
// read such counts the wrong way in a drawing hand's circles, which jerked
// them. A backlog of five counts or more on the AMX still runs at the
// ceiling, on the axis owing more.
//
// request() and owed() may be called from any thread. tick() and phase()
// belong to the emulation thread.
class QuadratureAxis {
public:
    explicit QuadratureAxis(const QuadratureConfig& config)
        : ticks_per_count_(config.ticks_per_count), max_owed_(config.max_owed) {}

    // Owe `counts` more, as far as the bound allows; the rest is dropped.
    void request(int32_t counts) { add_owed(counts); }

    // The counts not yet finished.
    int32_t owed() const { return owed_.load(std::memory_order_relaxed); }

    unsigned phase() const { return phase_; }

    // Whether a count is half done, and the ticks since the pulse wave last
    // changed.
    PointerAxisActivity activity() const { return {direction_ != 0, ticks_since_pulse_edge_}; }

    uint32_t ticks_per_count() const { return ticks_per_count_; }

    // One VIA tick: at most one phase step. A count starting now is spread
    // with the others owed over `horizon_ticks`.
    void tick(uint32_t horizon_ticks) {
        if (ticks_since_pulse_edge_ < std::numeric_limits<uint32_t>::max()) {
            ++ticks_since_pulse_edge_;
        }
        if (ticks_to_wait_ > 0) {
            --ticks_to_wait_;
            return;
        }
        if (direction_ == 0) {
            const int32_t owed_now = owed();
            if (owed_now == 0) return;
            direction_ = owed_now > 0 ? 1 : -1;
            const auto owed_counts = static_cast<uint32_t>(owed_now > 0 ? owed_now : -owed_now);
            const uint32_t length = std::max(ticks_per_count_, horizon_ticks / owed_counts);
            ticks_after_pulse_ =
                std::max<uint32_t>(length / 2, 2 * LEVEL_SETUP_TICKS) - LEVEL_SETUP_TICKS;
        }
        const unsigned from = phase_;
        phase_ = (phase_ + static_cast<unsigned>(direction_)) & 3u;
        // The pulse wave changes between phases 1 and 2 and between 3 and 0.
        const bool pulse_edge = ((direction_ > 0 ? from : phase_) & 1u) != 0;
        ticks_to_wait_ = (pulse_edge ? ticks_after_pulse_ : LEVEL_SETUP_TICKS) - 1;
        if (pulse_edge) ticks_since_pulse_edge_ = 0;
        if (phase_ == 0) {
            add_owed(-direction_);
            direction_ = 0;
        }
    }

private:
    void add_owed(int32_t counts) {
        int32_t current = owed_.load(std::memory_order_relaxed);
        int32_t next;
        do {
            next = static_cast<int32_t>(std::clamp<int64_t>(
                static_cast<int64_t>(current) + counts, -max_owed_, max_owed_));
        } while (!owed_.compare_exchange_weak(current, next, std::memory_order_relaxed));
    }

    // How long before an edge of the pulse wave the level wave changes.
    static constexpr uint32_t LEVEL_SETUP_TICKS = 4;

    const uint32_t ticks_per_count_;
    uint32_t ticks_after_pulse_ = 0;  // of the count in progress
    const int64_t max_owed_;
    std::atomic<int32_t> owed_{0};
    unsigned phase_ = 0;
    int direction_ = 0;  // of the count in progress, 0 between counts
    uint32_t ticks_to_wait_ = 0;
    uint32_t ticks_since_pulse_edge_ = std::numeric_limits<uint32_t>::max();
};

// The moving parts of a mouse or a tracker ball: two quadrature axes and the
// buttons. It knows nothing of pins; a PointerWiring presents it at the User
// Port.
//
// Motion is requested and buttons are set from any thread, and kept in
// atomics for the emulation thread to read. Steps happen in emulated time, so
// what the guest counts does not depend on how fast the machine is run.
class QuadratureEngine {
public:
    explicit QuadratureEngine(const QuadratureConfig& config = {}) : x_(config), y_(config) {}

    // The shortest horizon, half a frame, over which what is owed is spread
    // (#211).
    static constexpr uint32_t PACE_TICKS = 10000;

    // Move by this many counts: positive is right for x and up for y.
    void request(int32_t dx_counts, int32_t dy_counts) {
        if (dx_counts != 0) x_.request(dx_counts);
        if (dy_counts != 0) y_.request(dy_counts);
    }

    void set_button(size_t index, bool pressed) {
        const auto bit = static_cast<uint8_t>(1u << index);
        if (pressed) {
            buttons_.fetch_or(bit, std::memory_order_relaxed);
        } else {
            buttons_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_relaxed);
        }
    }

    bool button(size_t index) const {
        return (buttons_.load(std::memory_order_relaxed) >> index) & 1u;
    }

    void tick() {
        const uint32_t horizon = drain_horizon();
        x_.tick(horizon);
        y_.tick(horizon);
    }

    const QuadratureAxis& x() const { return x_; }
    const QuadratureAxis& y() const { return y_; }

private:
    // The ticks the larger backlog takes at the ceiling, or PACE_TICKS.
    uint32_t drain_horizon() const {
        const auto most = static_cast<uint32_t>(
            std::max(std::abs(int64_t{x_.owed()}), std::abs(int64_t{y_.owed()})));
        return std::max(PACE_TICKS, x_.ticks_per_count() * most);
    }

    QuadratureAxis x_;
    QuadratureAxis y_;
    std::atomic<uint8_t> buttons_{0};
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_QUADRATURE_ENGINE_HPP
