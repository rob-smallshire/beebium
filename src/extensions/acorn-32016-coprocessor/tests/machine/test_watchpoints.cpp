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

// Watchpoints through Debug32016: a hand-assembled loop run by a Tube32016 on a bare Tube chip, with
// no host and no Pandora, so that every access is known.

#include "Board.hpp"
#include "beebium/Debug32016.hpp"
#include "beebium/Tube32016.hpp"

#include <beebium/tube/TubeUla.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

using namespace beebium;

namespace {

constexpr uint32_t kLoop = 0x2000, kLoadByte = 0x2006, kAddQuick = 0x200C;
constexpr uint32_t kDouble = 0x3000, kByte = 0x3010, kCounter = 0x3020;

const std::vector<uint8_t> kProgram{
    0x57, 0x05, 0xC0, 0x00, 0x30, 0x00,  // 2000 MOVD  R0,@H'3000
    0x54, 0xA8, 0xC0, 0x00, 0x30, 0x10,  // 2006 MOVB  @H'3010,R1
    0x8F, 0xA8, 0xC0, 0x00, 0x30, 0x20,  // 200C ADDQD 1,@H'3020
    0xEA, 0x6E,                          // 2012 BR    H'2000
};

struct Hit {
    uint32_t id, address;
    uint8_t value;
    bool is_write;
    bool operator==(const Hit&) const = default;
};

struct WatchRig {
    TubeUla ula;
    Options options;
    Tube32016 tube{coprocessor_board(options), ula};
    Debug32016 debug{tube};
    std::vector<Hit> hits;
    std::vector<uint32_t> hit_pcs;  // the instruction that made each access
    bool stops = true;
    uint64_t now = 0;

    WatchRig() {
        // The ROM's one instruction clears the boot latch, so that RAM is at the low addresses.
        std::vector<uint8_t> rom(Board::kRomBytes, 0);
        const uint8_t clear_latch[]{0x5C, 0xA8, 0xC0, 0xF9, 0x00, 0x00};  // MOVQB 0,@H'F90000
        std::copy(std::begin(clear_latch), std::end(clear_latch), rom.begin());
        tube.set_rom(rom);
        tube.reset();
        tube.run_until(now);  // sets the time origin
        debug.pause();
        debug.step_instruction();
        REQUIRE_FALSE(tube.board().booting());
        for (size_t i = 0; i < kProgram.size(); ++i) debug.write(kLoop + uint32_t(i), kProgram[i]);
        tube.cpu().set(ns32k::Register::PC, kLoop);
        tube.cpu().set(ns32k::Register::R0, 0x44332211);
        debug.write(kByte, 0x5A);
        debug.set_watchpoint_hit_callback(
            [this](const WatchpointEntry& wp, uint32_t address, uint8_t value, bool is_write, uint32_t pc) {
                hits.push_back({wp.id, address, value, is_write});
                hit_pcs.push_back(pc);
                if (stops) debug.pause();
            });
    }
    void watch(uint32_t start, uint32_t end, WatchType type, uint32_t id = 1) {
        auto entries = debug.watchpoint_entries();
        entries.push_back({id, start, end, type});
        debug.set_watchpoint_entries(entries);
    }
    void run() {
        debug.resume();
        tube.run_until(now += 2000);
    }
    uint32_t pc() { return tube.cpu().get(ns32k::Register::PC); }
};

}  // namespace

TEST_CASE("32016 watchpoint: a write stops the core after the instruction", "[ns32016][debugger][watchpoint]") {
    WatchRig rig;
    rig.watch(kDouble, kDouble + 4, WATCH_WRITE);
    rig.run();
    CHECK(rig.debug.is_paused());
    // The double takes two bus cycles, but there is one stop, so one report: the first.
    CHECK(rig.hits == std::vector<Hit>{{1, kDouble, 0x11, true}});
    CHECK(rig.pc() == kLoadByte);
    CHECK(rig.hit_pcs == std::vector<uint32_t>{kLoop});  // the store, which PC is now past
    CHECK(rig.debug.peek(kDouble + 3) == 0x44);  // the instruction finished
    SECTION("and the next run stops at the next access") {
        rig.run();
        CHECK(rig.hits.size() == 2);
        CHECK(rig.pc() == kLoadByte);
    }
}

TEST_CASE("32016 watchpoint: one byte inside a word is matched, with its own value", "[ns32016][debugger][watchpoint]") {
    WatchRig rig;
    rig.watch(kDouble + 3, kDouble + 4, WATCH_WRITE);
    rig.run();
    CHECK(rig.hits == std::vector<Hit>{{1, kDouble + 3, 0x44, true}});
}

TEST_CASE("32016 watchpoint: reads and writes are told apart", "[ns32016][debugger][watchpoint]") {
    WatchRig rig;
    SECTION("a read watchpoint sees a load") {
        rig.watch(kByte, kByte + 1, WATCH_READ);
        rig.run();
        CHECK(rig.hits == std::vector<Hit>{{1, kByte, 0x5A, false}});
        CHECK(rig.pc() == kAddQuick);
    }
    SECTION("a write watchpoint does not") {
        rig.watch(kByte, kByte + 1, WATCH_WRITE);
        rig.run();
        CHECK(rig.hits.empty());
        CHECK_FALSE(rig.debug.is_paused());
    }
    SECTION("a read-modify-write is both, when the first does not stop the core") {
        rig.stops = false;
        rig.watch(kCounter, kCounter + 1, WATCH_BOTH);
        rig.run();
        REQUIRE(rig.hits.size() > 2);
        CHECK(rig.hits[0] == Hit{1, kCounter, 0, false});
        CHECK(rig.hits[1] == Hit{1, kCounter, 1, true});
    }
}

TEST_CASE("32016 watchpoint: fetching the program is not a data access", "[ns32016][debugger][watchpoint]") {
    WatchRig rig;
    rig.watch(kLoop, kLoop + uint32_t(kProgram.size()), WATCH_BOTH);
    rig.run();
    CHECK(rig.hits.empty());
}

TEST_CASE("32016 watchpoint: a step reports its accesses once", "[ns32016][debugger][watchpoint]") {
    WatchRig rig;
    rig.watch(kDouble, kDouble + 4, WATCH_WRITE);
    rig.debug.step_instruction();
    CHECK(rig.pc() == kLoadByte);
    CHECK(rig.hit_pcs == std::vector<uint32_t>(rig.hits.size(), kLoop));
    // Both bus cycles: the debugger, not the core, decides which of a step's hits stops it.
    CHECK(rig.hits == std::vector<Hit>{{1, kDouble, 0x11, true}, {1, kDouble + 2, 0x33, true}});
    rig.hits.clear();
    rig.run();
    // The run does not report the stepped store again: it goes round the loop to the next one.
    CHECK(rig.hits.size() == 1);
    CHECK(rig.pc() == kLoadByte);
    CHECK(rig.debug.peek(kCounter) == 1);
}

TEST_CASE("32016 watchpoint: with none set the program runs as if none had been", "[ns32016][debugger][watchpoint]") {
    WatchRig plain, watched;
    watched.stops = false;
    watched.watch(kDouble, kCounter + 4, WATCH_BOTH);
    for (int i = 0; i < 5; ++i) { plain.run(); watched.run(); }
    CHECK_FALSE(watched.hits.empty());
    CHECK(watched.debug.cycle_count() == plain.debug.cycle_count());  // watching costs no time
    watched.debug.set_watchpoint_entries({});
    watched.hits.clear();
    watched.run();
    CHECK(watched.hits.empty());
}
