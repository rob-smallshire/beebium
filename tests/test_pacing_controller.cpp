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

// Tests for the deficit-based PacingController.
//
// The controller outputs cycles-per-tick based on how many cycles are
// "owed" at the current wall-clock time. Tests simulate tick sequences
// with I/O bursts (shortened tick periods) and verify correct average rate.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <beebium/PacingClock.hpp>
#include <beebium/PacingController.hpp>
#include <beebium/SleepQuantum.hpp>

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

using namespace beebium;
using Catch::Matchers::WithinAbs;

namespace {

struct TickResult {
    int64_t wall_ns;
    uint64_t cycles;
    uint32_t cycles_this_tick;
    double deficit;
};

/// Simulate ticks with optional I/O burst (shortened tick periods).
std::vector<TickResult> simulate(
    PacingController& ctrl,
    int num_ticks,
    int io_burst_start = -1,
    int io_burst_end = -1,
    int64_t base_interval_ns = 500'000,
    int64_t io_interval_ns = 200'000)
{
    std::vector<TickResult> results;
    int64_t wall_ns = 0;
    uint64_t total_cycles = 0;

    for (int i = 0; i < num_ticks; i++) {
        bool io = (i >= io_burst_start && i < io_burst_end);

        uint32_t cycles = ctrl.update(wall_ns, total_cycles);
        total_cycles += cycles;
        wall_ns += io ? io_interval_ns : base_interval_ns;

        results.push_back({wall_ns, total_cycles, cycles,
                            ctrl.last_deficit()});
    }
    return results;
}

double average_clock_rate(const std::vector<TickResult>& results,
                          int from_tick, int to_tick) {
    if (from_tick >= to_tick || to_tick > static_cast<int>(results.size()))
        return 0;
    auto& first = results[static_cast<size_t>(from_tick)];
    auto& last = results[static_cast<size_t>(to_tick - 1)];
    double wall_secs = static_cast<double>(last.wall_ns - first.wall_ns) / 1e9;
    double cycles = static_cast<double>(last.cycles - first.cycles);
    return wall_secs > 0 ? cycles / wall_secs : 0;
}

} // namespace


TEST_CASE("PacingController steady state matches target rate", "[pacing]") {
    PacingController ctrl(2'000'000, 500'000);

    auto results = simulate(ctrl, 1000);

    double rate = average_clock_rate(results, 500, 1000);
    REQUIRE_THAT(rate, WithinAbs(2'000'000, 10'000));

    // Cycles per tick should be near nominal (1,000 at 2MHz/500us) in steady state
    REQUIRE(results.back().cycles_this_tick >= 950);
    REQUIRE(results.back().cycles_this_tick <= 1'050);
}


TEST_CASE("PacingController adapts to shortened I/O tick", "[pacing]") {
    PacingController ctrl(2'000'000, 500'000);

    auto results = simulate(ctrl, 1000, 100, 150);

    SECTION("cycles reduce during burst") {
        // During burst: 200us tick at 2 MHz = 400 cycles target
        // After controller reacts (a few ticks), cycles should be small
        REQUIRE(results[105].cycles_this_tick <= 500);
    }

    SECTION("burst rate is close to target") {
        double rate = average_clock_rate(results, 110, 150);
        REQUIRE_THAT(rate, WithinAbs(2'000'000, 500'000));
    }

    SECTION("recovery is fast") {
        // After burst ends, should return to ~1,000 within a few ticks
        REQUIRE(results[160].cycles_this_tick >= 800);
    }

    SECTION("overall rate matches target") {
        double rate = average_clock_rate(results, 0, 1000);
        REQUIRE_THAT(rate, WithinAbs(2'000'000, 50'000));
    }
}


TEST_CASE("PacingController handles repeated short bursts", "[pacing]") {
    PacingController ctrl(2'000'000, 500'000);

    int num_ticks = 2000;
    int64_t wall_ns = 0;
    uint64_t total_cycles = 0;

    for (int i = 0; i < num_ticks; i++) {
        bool io = (i % 15) >= 10;
        uint32_t cycles = ctrl.update(wall_ns, total_cycles);
        total_cycles += cycles;
        wall_ns += io ? 200'000 : 500'000;
    }

    double wall_secs = static_cast<double>(wall_ns) / 1e9;
    double rate = static_cast<double>(total_cycles) / wall_secs;
    REQUIRE_THAT(rate, WithinAbs(2'000'000, 100'000));
}


TEST_CASE("PacingController 3 MHz coprocessor", "[pacing]") {
    PacingController ctrl(3'000'000, 500'000);

    auto results = simulate(ctrl, 1000, 100, 150);

    double rate = average_clock_rate(results, 200, 1000);
    REQUIRE_THAT(rate, WithinAbs(3'000'000, 100'000));

    // Base cycles should be 1,500 at 3MHz/500us in steady state
    REQUIRE(results.back().cycles_this_tick >= 1'400);
    REQUIRE(results.back().cycles_this_tick <= 1'600);
}


TEST_CASE("PacingController recovery from burst is bounded", "[pacing]") {
    PacingController ctrl(2'000'000, 500'000);

    // Long burst: 200 ticks at 200us
    auto results = simulate(ctrl, 500, 50, 250);

    SECTION("first burst tick overshoots") {
        // First tick runs nominal cycles (deficit = 1,000 before burst)
        REQUIRE(results[50].cycles_this_tick >= 900);
    }

    SECTION("subsequent burst ticks are smaller") {
        // After controller reacts, cycles should reduce
        REQUIRE(results[55].cycles_this_tick <= 500);
    }

    SECTION("deficit after burst is bounded") {
        REQUIRE(std::abs(results[260].deficit) < 5'000);
    }

    SECTION("recovery completes") {
        // After burst, cycles should return to near nominal
        REQUIRE(results[260].cycles_this_tick >= 500);
    }
}

TEST_CASE("estimate_max_speed_multiplier extrapolates from active fraction",
          "[pacing]") {
    // Running real-time but computing only half the wall clock -> could double.
    REQUIRE_THAT(estimate_max_speed_multiplier(1.0, 0.5), WithinAbs(2.0, 1e-9));
    // 8% active at 1x -> ~12.5x headroom.
    REQUIRE_THAT(estimate_max_speed_multiplier(1.0, 0.08), WithinAbs(12.5, 1e-9));
    // Already running at 4x while computing a quarter of the time -> 16x.
    REQUIRE_THAT(estimate_max_speed_multiplier(4.0, 0.25), WithinAbs(16.0, 1e-9));
}

TEST_CASE("estimate_max_speed_multiplier returns achieved when saturated",
          "[pacing]") {
    // Fully busy (active_fraction == 1): the ceiling is the achieved rate.
    REQUIRE_THAT(estimate_max_speed_multiplier(12.0, 1.0), WithinAbs(12.0, 1e-9));
    // active_fraction above 1 (measurement noise) is clamped, never below achieved.
    REQUIRE_THAT(estimate_max_speed_multiplier(12.0, 1.5), WithinAbs(12.0, 1e-9));
}

TEST_CASE("estimate_max_speed_multiplier reports no estimate when idle",
          "[pacing]") {
    // Nothing to extrapolate from: paused/idle window or zero achieved rate.
    REQUIRE(estimate_max_speed_multiplier(1.0, 0.0) == 0.0);
    REQUIRE(estimate_max_speed_multiplier(0.0, 0.5) == 0.0);
    REQUIRE(estimate_max_speed_multiplier(-1.0, 0.5) == 0.0);
}

TEST_CASE("PacingController catch-up clamp scales with speed", "[pacing]") {
    // 2 MHz, 500us quantum -> nominal 1000 cycles, 1x ceiling max_cycles 3000.
    PacingController ctrl(2'000'000, 500'000);

    // A 1s elapsed against 0 cycles is a deficit far above the clamp, so the
    // return is the (speed-scaled) ceiling.
    SECTION("1x is clamped to the nominal ceiling") {
        REQUIRE(ctrl.update(1'000'000'000, 0, 1.0) == 3000);
    }
    SECTION("S>1 raises the ceiling proportionally") {
        // Without this, paced speed could never exceed max_ratio (~3x) however
        // high the request -- the regression this guards against.
        REQUIRE(ctrl.update(1'000'000'000, 0, 4.0) == 12000);
    }
    SECTION("S<1 does not shrink the ceiling below the 1x headroom") {
        REQUIRE(ctrl.update(1'000'000'000, 0, 0.5) == 3000);
    }
    SECTION("default speed is 1x") {
        REQUIRE(ctrl.update(1'000'000'000, 0) == 3000);
    }
}

TEST_CASE("PacingController keeps real time when every tick is late", "[pacing]") {
    // #241: on a loaded host the emulation thread can wake well after each
    // quantum. With the ceiling fixed at max_ratio quanta of cycles, ticks
    // four quanta apart ran the machine at 0.75x with the host idle. The
    // ceiling now spans the time since the last tick.
    constexpr int64_t quantum_ns = 500'000;
    constexpr int64_t late_ns = 4 * quantum_ns;
    auto run = [&](bool pass_span) {
        PacingController ctrl(2'000'000, quantum_ns);
        int64_t wall_ns = 0;
        uint64_t total = 0;
        for (int i = 0; i < 2000; ++i) {
            wall_ns += late_ns;
            total += ctrl.update(wall_ns, total, 1.0, pass_span ? late_ns : 0);
        }
        return static_cast<double>(total) / (static_cast<double>(wall_ns) / 1e9);
    };
    CHECK_THAT(run(true), WithinAbs(2'000'000.0, 2'000.0));
    // Without the span the ceiling holds it at three quanta per four.
    CHECK_THAT(run(false), WithinAbs(1'500'000.0, 2'000.0));
}

TEST_CASE("PacingController ceiling is unchanged for on-time ticks", "[pacing]") {
    // A tick one quantum after the last keeps the fixed ceiling of max_ratio
    // quanta, so catch-up after a short stall is still spread out.
    PacingController ctrl(2'000'000, 500'000);
    REQUIRE(ctrl.update(1'000'000'000, 0, 1.0, 500'000) == 3000);
    REQUIRE(ctrl.update(1'000'000'000, 0, 1.0, 100'000) == 3000);
}

TEST_CASE("PacingController late-tick ceiling spans at most kMaxSpanNs", "[pacing]") {
    // A tick 0.9 s late (below the suspend threshold) must not run 0.9 s of
    // emulation in one go: the span is clamped to 50 ms, 3 x 2 MHz x 50 ms.
    PacingController ctrl(2'000'000, 500'000);
    REQUIRE(ctrl.update(1'000'000'000, 0, 1.0, 900'000'000) == 300'000);
    REQUIRE(ctrl.update(1'000'000'000, 0, 1.0, PacingController::kMaxSpanNs) == 300'000);
    // At 4x the span scales with the speed, as the fixed ceiling does.
    REQUIRE(ctrl.update(1'000'000'000, 0, 4.0, 10'000'000) == 240'000);
}

// A hard reset (debugger.reset) zeroes the machine's cycle counter while the
// pacing clock still holds the pre-reset total from its last report_cycles.
// rebase() must re-anchor the baseline to the machine's actual (post-reset)
// count: anchoring it to the stale, larger total makes the next
// total_cycles - baseline_cycles underflow, the controller reads the machine
// as wildly ahead, and it paces down to one cycle per tick -- a ~kHz crawl that
// leaves a reset machine unable to boot. rebase(current) takes the real count.
TEST_CASE("PacingClock rebase after a reset does not crawl", "[pacing]") {
    PacingConfig config{2'000'000, 500, 1.0};  // 2 MHz, real-time
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});

    // A long session has elapsed: the clock last saw a large cycle total.
    clock.report_cycles(600'000'000);

    // A hard reset zeroes the machine's counter; rebase is handed that count.
    clock.rebase(10);

    // Wall time passes while the reset machine has barely advanced (behind
    // real time), so the controller should ask for a healthy catch-up.
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    clock.report_cycles(110);

    uint64_t next = clock.cycles_for_next_tick();

    // With the stale baseline the difference underflows and the controller
    // returns its floor of 1; the fix yields the real deficit, clamped to the
    // controller's ceiling (nominal 1000 * 3 = 3000 at 1x).
    REQUIRE(next >= 1000);
}

// steady_clock keeps advancing across an OS sleep, so a tick that spans a
// suspend sees a wall gap of seconds. Charging that as owed emulation would
// fast-forward the machine to catch the whole sleep back on wake. The clock
// must drop such a gap and simply resume real-time pacing from the wake.
TEST_CASE("PacingClock drops a long suspend gap instead of catching up",
          "[pacing]") {
    PacingConfig config{2'000'000, 500, 1.0};  // 2 MHz, real-time
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});

    clock.rebase(1000);        // anchor baseline and wall clock to now
    clock.report_cycles(1000);

    // The process is suspended for over a second; the machine does not advance.
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    clock.report_cycles(1000);  // no cycles ran during the "sleep"

    uint64_t next = clock.cycles_for_next_tick();

    // The gap is dropped, not emulated back: a single nominal tick (1000 at
    // 2 MHz / 500 us), never the catch-up ceiling (nominal * 3 = 3000) that a
    // multi-second deficit would otherwise demand.
    REQUIRE(next <= 1500);
}

// A paused clock's timer thread blocks rather than ticking, so an idle server
// (a paused machine, or one waiting for its first Run()) is not woken
// thousands of times a second (#119). Resuming restarts the ticks.
TEST_CASE("PacingClock does not tick while paused", "[pacing]") {
    PacingConfig config{2'000'000, 500, 1.0};
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});
    clock.start();

    clock.pause();
    // Let a tick already in flight land before sampling.
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const uint64_t paused_ticks = clock.timing_stats().ticks_executed;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(clock.timing_stats().ticks_executed == paused_ticks);

    clock.resume();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(clock.timing_stats().ticks_executed > paused_ticks);

    clock.stop();
}

// In unlimited mode the emulation thread does not wait for ticks, so the timer
// thread blocks rather than making them (#352).
TEST_CASE("PacingClock does not tick while unlimited", "[pacing]") {
    PacingConfig config{2'000'000, 500, 0.0};
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});
    clock.start();
    const auto ticks_in_100_ms = [&clock] {
        // Let a tick already in flight land before sampling.
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const uint64_t before = clock.timing_stats().ticks_executed;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        return clock.timing_stats().ticks_executed - before;
    };

    CHECK(ticks_in_100_ms() == 0);
    clock.set_speed_multiplier(1.0);
    CHECK(ticks_in_100_ms() > 0);
    clock.set_speed_multiplier(0.0);
    CHECK(ticks_in_100_ms() == 0);

    // A finite speed does not restart a paused clock; resuming does.
    clock.pause();
    clock.set_speed_multiplier(1.0);
    CHECK(ticks_in_100_ms() == 0);
    clock.resume();
    CHECK(ticks_in_100_ms() > 0);

    clock.stop();
}

TEST_CASE("PacingClock going unlimited releases a thread waiting for a tick", "[pacing]") {
    PacingConfig config{2'000'000, 500, 1.0};
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});
    // Paused, the timer thread makes no ticks.
    clock.start();
    clock.pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    clock.wait_for_tick();  // consume the tick left over from before the pause

    // Waits again after a time-out, as the emulation loop does, so that it is
    // waiting at the change however late this thread's sleep ends.
    std::chrono::steady_clock::time_point released;
    std::thread waiter([&clock, &released] {
        while (clock.speed_multiplier() != 0.0) clock.wait_for_tick();
        released = std::chrono::steady_clock::now();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const auto changed = std::chrono::steady_clock::now();
    clock.set_speed_multiplier(0.0);
    waiter.join();
    // Timed from the change, not from the start of the wait: a host may stretch
    // the sleep tenfold. Without the release, the rest of the wait's 100 ms.
    CHECK(released - changed < std::chrono::milliseconds(50));
    clock.stop();
}

TEST_CASE("PacingClock stop releases an unlimited timer thread promptly", "[pacing]") {
    PacingConfig config{2'000'000, 500, 0.0};
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});
    clock.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    const auto before = std::chrono::steady_clock::now();
    clock.stop();
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::milliseconds(50));
}

TEST_CASE("PacingClock stop releases a paused timer thread promptly", "[pacing]") {
    PacingConfig config{2'000'000, 500, 1.0};
    PacingClock clock(config, std::chrono::microseconds(500), PlatformSleep{});
    clock.start();
    clock.pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    const auto before = std::chrono::steady_clock::now();
    clock.stop();
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::milliseconds(50));
}

TEST_CASE("BEEBIUM_PACING_QUANTUM_US takes a whole number of microseconds", "[pacing]") {
    CHECK(parse_pacing_quantum_us("1000") == std::chrono::microseconds(1000));
    CHECK(parse_pacing_quantum_us("1") == std::chrono::microseconds(1));
    CHECK(parse_pacing_quantum_us("1000000") == std::chrono::microseconds(1'000'000));
    for (const char* malformed : {"", "0", "-5", "1000001", "1.5", "1000us", " 1000", "abc"}) {
        INFO(malformed);
        CHECK_FALSE(parse_pacing_quantum_us(malformed).has_value());
    }
}

TEST_CASE("A pacing controller's catch-up ceiling follows the quantum it is given",
          "[pacing]") {
    // The quantum, measured or set by BEEBIUM_PACING_QUANTUM_US, fixes the
    // cycles per tick and the ceiling on them, at the default ratio of 3.
    const PacingController at_152_us(2'000'000, 152'000);
    const PacingController at_1_ms(2'000'000, 1'000'000);
    CHECK(at_152_us.nominal_cycles() == 304);
    CHECK(at_152_us.max_cycles() == 912);
    CHECK(at_1_ms.nominal_cycles() == 2000);
    CHECK(at_1_ms.max_cycles() == 6000);
}

// =============================================================================
// Calibrating the sleep request for the target tick
// =============================================================================

namespace {

using std::chrono::microseconds;
using std::chrono::nanoseconds;

// What a sleep of `request` lands at, under several hosts' overshoot.
nanoseconds constant_overshoot(nanoseconds request) { return request + microseconds(50); }
nanoseconds proportional_overshoot(nanoseconds request) {
    return nanoseconds(request.count() * 155 / 100);
}
// A timer that wakes only on its own steps: a request lands at the end of
// the step it ends in (250 us lands at 441, 495 at 881, 1,000 at 1,322).
nanoseconds stepped_overshoot(nanoseconds request) {
    const int64_t step = 440'500;
    return nanoseconds((request.count() + step - 1) / step * step);
}

bool within_a_tenth(nanoseconds tick) {
    return tick >= microseconds(900) && tick <= microseconds(1100);
}

}  // namespace

TEST_CASE("Calibration finds the request for a 1 ms tick under constant overshoot",
          "[pacing][calibration]") {
    int measurements = 0;
    const auto result = calibrate_sleep_request(
        [&](nanoseconds r) { ++measurements; return constant_overshoot(r); }, microseconds(150));
    CHECK(within_a_tenth(result.tick));
    CHECK(result.tick == constant_overshoot(result.request));
    CHECK(result.floor == microseconds(150));
    CHECK(measurements <= 5);
}

TEST_CASE("Calibration finds the request for a 1 ms tick under proportional overshoot",
          "[pacing][calibration]") {
    const auto result = calibrate_sleep_request(proportional_overshoot, microseconds(130));
    CHECK(within_a_tenth(result.tick));
    CHECK(result.request < microseconds(700));
    CHECK(result.request >= microseconds(130));
}

TEST_CASE("Calibration under a stepped timer keeps the closest tick and never goes below the floor",
          "[pacing][calibration]") {
    // The floor is what a 100 us request lands at.
    const nanoseconds floor = stepped_overshoot(microseconds(100));
    std::vector<nanoseconds> requests;
    const auto result = calibrate_sleep_request(
        [&](nanoseconds r) { requests.push_back(r); return stepped_overshoot(r); }, floor);
    for (const auto r : requests) CHECK(r >= floor);
    CHECK(result.request >= floor);
    CHECK(result.tick == stepped_overshoot(result.request));
    // No request lands within a tenth of 1 ms here (881 us or 1,322 us), so
    // the closest one measured is kept: 881 us.
    CHECK(result.tick == nanoseconds(881'000));
    CHECK(requests.size() <= 5);
}

TEST_CASE("Calibration on a coarse timer settles at the floor", "[pacing][calibration]") {
    // 15.6 ms granularity: the shortest sleep is far longer than the target.
    const auto coarse = [](nanoseconds r) {
        const int64_t step = 15'600'000;
        return nanoseconds(std::max<int64_t>(1, (r.count() + step - 1) / step) * step);
    };
    const nanoseconds floor = coarse(microseconds(100));
    const auto result = calibrate_sleep_request(coarse, floor);
    CHECK(result.request == floor);
    CHECK(result.tick == nanoseconds(15'600'000));
}
