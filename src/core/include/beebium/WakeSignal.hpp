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

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace beebium {

// One consumer thread's wait for a producer's publication, cheap for the
// producer: notify() costs a fence and a load unless the consumer is waiting,
// and takes the lock only then.
//
// The consumer waits with a ready() predicate that reads what the producer
// publishes (a ring's write position, say). The two sides are a Dekker pair:
// the producer publishes, fences, then reads waiting_; the consumer sets
// waiting_, fences, then calls ready(). The two sequentially consistent
// fences mean at least one side sees the other's store, so a publication
// either is seen by ready() or finds waiting_ set and wakes the wait: none is
// lost between the consumer's last look and its sleep.
class WakeSignal {
public:
    // Producer: after publishing, wake the consumer if it is waiting.
    void notify() {
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (!waiting_.load(std::memory_order_relaxed)) return;
        wake();
    }

    // Any thread: end the consumer's wait now, whether or not it is waiting,
    // for a change ready() will see (a stop). A wake with no waiter ends the
    // next wait at once only if ready() then holds.
    void wake() {
        {
            std::lock_guard lock(mutex_);
            ++generation_;
        }
        condition_.notify_one();
    }

    // Consumer: return when ready() holds, when woken, or after `timeout`.
    // ready() is called with the signal's lock held, so it must be quick and
    // must not wait on the producer.
    template <typename Rep, typename Period, typename Ready>
    void wait_for(std::chrono::duration<Rep, Period> timeout, Ready&& ready) {
        std::unique_lock lock(mutex_);
        const uint64_t seen = generation_;
        waiting_.store(true, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (!ready()) {
            condition_.wait_for(lock, timeout, [&] { return generation_ != seen; });
        }
        waiting_.store(false, std::memory_order_relaxed);
    }

private:
    std::atomic<bool> waiting_{false};
    std::mutex mutex_;
    std::condition_variable condition_;
    uint64_t generation_ = 0;  // guarded by mutex_
};

}  // namespace beebium
