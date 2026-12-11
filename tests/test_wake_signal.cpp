// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

// WakeSignal: a consumer's wait ends on a producer's publication, and none is
// lost between the consumer's last look and its sleep.

#include <beebium/WakeSignal.hpp>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

using beebium::WakeSignal;
using namespace std::chrono_literals;

TEST_CASE("A wake signal's wait returns at once when its predicate already holds",
          "[wake_signal]") {
    WakeSignal signal;
    bool asked = false;
    signal.wait_for(1h, [&] {
        asked = true;
        return true;
    });
    CHECK(asked);
}

TEST_CASE("A wake signal's notify with no waiter does nothing", "[wake_signal]") {
    WakeSignal signal;
    signal.notify();
    std::atomic<uint64_t> published{0};
    signal.wait_for(1ms, [&] { return published.load() != 0; });
    CHECK(published.load() == 0);
}

TEST_CASE("A wake signal loses no publication between the consumer's look and its sleep",
          "[wake_signal]") {
    // Ping-pong: the producer publishes only once the consumer has taken the
    // last publication, so the consumer is always about to wait, or waiting,
    // when it comes. A lost wake would leave the wait to its timeout, which
    // the consumer counts; it ends early only by a publication.
    constexpr uint64_t kRounds = 2000;
    WakeSignal signal;
    std::atomic<uint64_t> published{0};
    std::atomic<uint64_t> taken{0};
    int timeouts = 0;

    std::thread consumer([&] {
        for (uint64_t seen = 0; seen < kRounds;) {
            signal.wait_for(10s, [&] { return published.load(std::memory_order_acquire) > seen; });
            const uint64_t now = published.load(std::memory_order_acquire);
            if (now == seen) {
                ++timeouts;
                continue;
            }
            seen = now;
            taken.store(seen, std::memory_order_release);
        }
    });
    for (uint64_t i = 1; i <= kRounds; ++i) {
        while (taken.load(std::memory_order_acquire) != i - 1) std::this_thread::yield();
        published.store(i, std::memory_order_release);
        signal.notify();
    }
    consumer.join();
    CHECK(timeouts == 0);
    CHECK(taken.load() == kRounds);
}

TEST_CASE("A wake signal's wake ends a wait whose predicate it changed", "[wake_signal]") {
    WakeSignal signal;
    std::atomic<bool> running{true};
    std::thread waiter([&] {
        while (running.load()) signal.wait_for(1h, [&] { return !running.load(); });
    });
    running.store(false);
    signal.wake();
    waiter.join();  // would wait an hour if the wake were lost
    CHECK_FALSE(running.load());
}
