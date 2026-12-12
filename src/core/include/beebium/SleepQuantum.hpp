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

#include "PlatformSleep.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace beebium {

/// The median of what `samples` sleeps of `request` take by the steady
/// clock, after a few unmeasured ones (the first sleeps may be slower).
inline std::chrono::nanoseconds measure_sleep(const PlatformSleep& sleeper,
                                              std::chrono::nanoseconds request,
                                              int samples = 50) {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono;
    for (int i = 0; i < 5; i++) {
        sleeper.sleep(request);
    }
    std::vector<int64_t> durations;
    durations.reserve(static_cast<size_t>(samples));
    for (int i = 0; i < samples; i++) {
        const auto before = Clock::now();
        sleeper.sleep(request);
        const auto after = Clock::now();
        durations.push_back(duration_cast<nanoseconds>(after - before).count());
    }
    std::sort(durations.begin(), durations.end());
    return nanoseconds(durations[static_cast<size_t>(samples / 2)]);
}

/// The shortest sleep the platform gives: what a 100 us request lands at,
/// the median of 100. It includes the platform's overhead and timer
/// granularity: about 150 us on Linux (constant overshoot), 130 us on macOS,
/// 500 us on Windows with the high-resolution timer, 15.6 ms on Windows
/// without it.
inline std::chrono::nanoseconds measure_sleep_quantum(const PlatformSleep& sleeper,
                                                      int samples = 100) {
    return measure_sleep(sleeper, std::chrono::microseconds(100), samples);
}

/// The pacing tick aimed for: the wall time between two of the pacing
/// timer's wake-ups. A tick of a millisecond costs a slow host far less than
/// the shortest sleep (about nine points of a core at 1x on a Pi 400) and
/// loses nothing measurable in smoothness on any host measured.
inline constexpr std::chrono::nanoseconds kPacingTargetTick = std::chrono::milliseconds(1);

/// The sleep request found to give the target tick on this host, what it
/// lands at, and the floor below which no request goes.
struct SleepCalibration {
    std::chrono::nanoseconds request;
    std::chrono::nanoseconds tick;
    std::chrono::nanoseconds floor;
};

/// Find the sleep request that lands at about `target`. A sleep overshoots
/// its request by an amount that differs by platform: a constant on Linux, a
/// proportion on macOS, and on Windows a step that is not even monotonic in
/// the request. So the request is found by measurement: sleep it, see what
/// lands, and scale it by target / landed, for up to `max_rounds`
/// measurements or until the landed tick is within a tenth of the target. The request is
/// never below `floor` (what the shortest sleep lands at), nor above twice
/// the target. If no round comes within a tenth, the round that came
/// closest is used.
///
/// `measure(request)` returns what a sleep of `request` lands at: in the
/// server, measure_sleep on the platform's sleeper; in tests, a model.
template <typename Measure>
SleepCalibration calibrate_sleep_request(Measure&& measure, std::chrono::nanoseconds floor,
                                         std::chrono::nanoseconds target = kPacingTargetTick,
                                         int max_rounds = 5) {
    using std::chrono::nanoseconds;
    const auto clamp = [&](nanoseconds request) {
        return std::clamp(request, floor, std::max(floor, 2 * target));
    };
    const auto error = [&](nanoseconds landed) {
        return landed > target ? landed - target : target - landed;
    };
    nanoseconds request = clamp(target);
    nanoseconds landed = measure(request);
    SleepCalibration best{request, landed, floor};
    for (int round = 1; round < max_rounds && error(landed) * 10 > target; ++round) {
        const nanoseconds next = clamp(nanoseconds(static_cast<int64_t>(
            static_cast<double>(request.count()) * static_cast<double>(target.count()) /
            static_cast<double>(std::max<int64_t>(landed.count(), 1)))));
        if (next == request) break;  // pinned at a bound
        request = next;
        landed = measure(request);
        if (error(landed) < error(best.tick)) best = {request, landed, floor};
    }
    return best;
}

/// The pacing quantum asked for by the BEEBIUM_PACING_QUANTUM_US environment
/// variable, which replaces the measured one for experiments with the pacing
/// slice: a whole number of microseconds from 1 to 1,000,000, digits only.
/// nullopt for anything else, which the caller reports and ignores.
inline std::optional<std::chrono::nanoseconds> parse_pacing_quantum_us(std::string_view text) {
    constexpr uint32_t kMaxUs = 1'000'000;
    uint32_t us = 0;
    const char* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, us);
    if (text.empty() || ec != std::errc() || ptr != end || us == 0 || us > kMaxUs) {
        return std::nullopt;
    }
    return std::chrono::microseconds(us);
}

} // namespace beebium
