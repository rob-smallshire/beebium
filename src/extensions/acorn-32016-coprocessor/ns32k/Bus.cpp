// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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


// A port of ns32k_probe/timing/bus.py, which is copyright 2026 Robert Smallshire and MIT-licensed
// (the notice is in Timings.hpp). Where the comments here are brief, the reasons are there.

#include "Bus.hpp"

#include <algorithm>
#include <limits>

namespace ns32k {

namespace {

// From a refresh's start to the end of its hold on the bus (MEASURED, and traced on the circuit).
constexpr Clock kRequestToHoldEnd = 4;
// From a refresh's start until the counter runs again, if the bus is idle.
constexpr Clock kSequencerClocks = 8;
constexpr Clock kNever = std::numeric_limits<Clock>::max();
constexpr Clock kLongAgo = std::numeric_limits<Clock>::min() / 2;

}  // namespace

Bus::Bus(const BoardTiming& board, uint32_t start_address, bool booting)
    : board_(board),
      t2_(kLongAgo),
      refresh_due_(board.refresh_count ? board.refresh_count : kNever),
      fetch_address_(start_address),
      booting_(booting) {}

Clock Bus::cycle(Clock at, uint32_t address, int extra_clocks) {
    Clock start = std::max(at, free_);
    while (refresh_due_ <= start) {
        const Clock refresh = refresh_due_;
        if (t2_ <= refresh && refresh <= t2_ + 1) {
            // TSO, low in T2 and T3, holds the sequencer clear: wait for the last cycle's T4.
            refresh_due_ = t2_ + 2;
            continue;
        }
        Clock restart;
        if (start < refresh + kRequestToHoldEnd) {
            start = refresh + kRequestToHoldEnd;
            restart = start + 1;        // T2 of the held cycle clears the sequencer
        } else {
            restart = std::min(refresh + kSequencerClocks, start + 1);
        }
        refresh_due_ = restart + board_.refresh_count;
    }
    t2_ = start + 1;
    free_ = start + kCycleClocks + board_.bus_extra + extra_clocks;
    if (board_.rom_wait && is_rom(address & kAddressMask, booting_)) free_ += board_.rom_wait;
    return start;
}

void Bus::fetch() {
    cycle(std::max(free_, room_), fetch_address_, 0);
    const int bytes = 2 - static_cast<int>(fetch_address_ & 1);
    fetch_address_ = (fetch_address_ + static_cast<uint32_t>(bytes)) & kAddressMask;
    queued_ += bytes;
    arrivals_[static_cast<size_t>((first_ + count_) % kQueueBytes)] = {free_, bytes};
    ++count_;
}

void Bus::prefetch_until(Clock until) {
    while (queued_ <= kQueueBytes - 2 && std::max(free_, room_) < until) {
        fetch();
    }
}

void Bus::take(int count) {
    while (count > kQueueBytes - 2) {
        take(2);
        count -= 2;
    }
    prefetch();
    while (queued_ < count) {
        fetch();
    }
    const bool was_full = queued_ > kQueueBytes - 2;
    queued_ -= count;
    while (count) {
        Arrival& arrival = arrivals_[static_cast<size_t>(first_)];
        wait_until(arrival.clock);
        if (arrival.bytes <= count) {
            count -= arrival.bytes;
            first_ = (first_ + 1) % kQueueBytes;
            --count_;
        } else {
            arrival.bytes -= count;
            count = 0;
        }
    }
    if (was_full) {
        room_ = time_;
    }
}

Clock Bus::data_cycle(uint32_t address, bool is_write, int extra_clocks) {
    const Clock start = cycle(time_, address, extra_clocks);
    if (is_write) booting_ = false;
    return start;
}

void Bus::flush(uint32_t address) {
    prefetch();
    first_ = 0;
    count_ = 0;
    queued_ = 0;
    fetch_address_ = address & kAddressMask;
    room_ = time_;
}

}  // namespace ns32k
