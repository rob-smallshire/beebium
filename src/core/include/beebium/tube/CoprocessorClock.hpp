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

#pragma once

#include "Coprocessor.hpp"

#include <cassert>
#include <cstdint>

namespace beebium {

// Converts host time to coprocessor cycles for a fixed ClockRatio, exactly
// and without drift. Every coprocessor implementation can share this rather
// than reimplementing the rational arithmetic.
//
// The time base is undefined until the first cycles_due() call, which defines
// the origin t0 and returns zero -- so a freshly constructed clock never runs
// a catch-up burst from host time zero however long the host has been running.
// Thereafter cycles_due(t) returns the coprocessor cycles that became due since
// the previous call, so the cumulative count after any sequence of calls
// reaching host time t equals exactly floor((t - t0) * numerator / denominator).
// The fractional remainder carries across calls, so over any interval the
// coprocessor runs exactly the cycles the ratio dictates -- never one more or
// one fewer. rebase() returns to the undefined state, so the next call defines
// a fresh origin; this is what a hardware reset does, where host time may jump
// backwards.
class CoprocessorClock {
public:
    explicit CoprocessorClock(ClockRatio ratio)
        : ratio_(ratio) {
        assert(ratio.numerator > 0 && ratio.denominator > 0);
    }

    // Discard the time base: the next cycles_due() call defines the origin
    // and returns zero. Used across a hardware reset, where host time may
    // jump backwards.
    void rebase() {
        have_origin_ = false;
        remainder_ = 0;
    }

    // Number of coprocessor cycles that became due since the previous call,
    // for the given host time. Exact, carries the remainder, never drifts.
    // Asserts host_cycle is not less than the previous host_cycle unless a
    // rebase() (or construction) has reset the origin.
    uint64_t cycles_due(uint64_t host_cycle) {
        if (!have_origin_) {
            have_origin_ = true;
            last_host_cycle_ = host_cycle;
            remainder_ = 0;
            return 0;
        }
        assert(host_cycle >= last_host_cycle_);
        if (host_cycle < last_host_cycle_) {
            // Time ran backwards. The debug assert above flags the misuse; in a
            // release build, rebase to the new origin (zero cycles due) rather
            // than underflow the unsigned delta and run ~2^64 cycles. This is
            // the same effect as an explicit rebase() and matches the Time
            // section of docs/tube-coprocessor-contract.md.
            last_host_cycle_ = host_cycle;
            remainder_ = 0;
            return 0;
        }
        const uint64_t delta = host_cycle - last_host_cycle_;
        last_host_cycle_ = host_cycle;

        // The common cases need no division: a whole ratio (both Acorn boards
        // are N/1) multiplies, and a call so soon after the last that less
        // than a cycle is due (a sync before a host register read) only adds
        // to the remainder. Both give the same floor and remainder as below.
        const uint64_t num = ratio_.numerator;
        const uint64_t den = ratio_.denominator;
        if (den == 1) return delta * num;
        if (delta < kSmallDelta) {
            const uint64_t partial = remainder_ + delta * num;
            if (partial < den) {
                remainder_ = partial;
                return 0;
            }
            remainder_ = partial % den;
            return partial / den;
        }

        const uint64_t q = delta / den;
        const uint64_t r = delta % den;
        const uint64_t partial = remainder_ + r * num;  // < den + den * num
        remainder_ = partial % den;
        return q * num + partial / den;
    }

    ClockRatio ratio() const { return ratio_; }

private:
    // Below this many host cycles since the last call, cycles_due() takes
    // the remainder plus the new fraction in one step, with no overflow.
    static constexpr uint64_t kSmallDelta = uint64_t{1} << 32;

    ClockRatio ratio_;
    uint64_t last_host_cycle_ = 0;
    uint64_t remainder_ = 0;    // fractional cycles carried, always < denominator
    bool have_origin_ = false;  // the first cycles_due() defines the origin
};

}  // namespace beebium
