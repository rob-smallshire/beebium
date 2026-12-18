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

// The board's data watch: told of the cycles that a device answers, and of no others.

#include "BoardTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <span>

namespace {
struct Recorder : DataWatch {
    std::vector<std::pair<ns32k::BusCycle, uint16_t>> seen;
    void data_cycle(const ns32k::BusCycle& cycle, uint16_t value) override { seen.push_back({cycle, value}); }
};
}  // namespace

TEST_CASE("A data watch is told of reads and writes with their values", "[watch]") {
    FakeTube tube;
    tube.value[1] = 0x7E;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    Recorder watch;
    board.set_data_watch(&watch);

    board.write(write_cycle(0x3000, 2), 0x1234);
    board.read(read_cycle(0x3000, 2));
    board.read(read_cycle(0xFFFFF2));  // a Tube register
    REQUIRE(watch.seen.size() == 3);
    CHECK(watch.seen[0].first.is_write);
    CHECK(watch.seen[0].second == 0x1234);
    CHECK_FALSE(watch.seen[1].first.is_write);
    CHECK(watch.seen[1].second == 0x1234);
    CHECK(watch.seen[2].second == 0x7E);
    CHECK(tube.reads.size() == 1);  // the watch strobes nothing itself

    board.set_data_watch(nullptr);
    board.read(read_cycle(0x3000));
    CHECK(watch.seen.size() == 3);
}

TEST_CASE("A data watch is not told of fetches, acknowledge cycles or the debugger", "[watch]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    Recorder watch;
    board.set_data_watch(&watch);

    std::array<uint8_t, 4> bytes{};
    board.fetch(0x3000, std::span<uint8_t>(bytes));
    board.read(read_cycle(0xFFFE00, 1, ns32k::BusStatus::InterruptAcknowledge));
    board.peek(0x3000);
    board.poke(0x3000, 1);
    CHECK(watch.seen.empty());
}
