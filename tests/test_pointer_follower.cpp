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

// PointerFollower and PointerVariableSearch (#211) against a guest made of a
// block of RAM: what is taken for the guest's pointer, what is read to find and
// follow it, and what is asked of the mouse. The AMX ROM is in test_amx_mouse.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <beebium/extension/PointingDevice.hpp>
#include <beebium/pointing/PointerFollower.hpp>
#include <beebium/pointing/PointerTrace.hpp>

#include "pointer_trace_replay.hpp"
#include "test_temp_paths.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <vector>

using namespace beebium;

namespace {

class FakeRam final : public GuestRam {
public:
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x8000);
    mutable std::set<size_t> read;  // the single bytes
    mutable int scans = 0;          // the copies of everything

    void set_word(size_t offset, int value) {
        bytes[offset] = static_cast<uint8_t>(value);
        bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
    }

    size_t size() const override { return bytes.size(); }
    uint8_t byte(size_t offset) const override {
        read.insert(offset);
        return bytes[offset];
    }
    void copy_to(std::vector<uint8_t>& copy) const override {
        ++scans;
        copy = bytes;
    }
    Address address_of(size_t offset) const override {
        return {"ram", static_cast<uint32_t>(offset)};
    }
    std::optional<size_t> offset_of(std::string_view region, uint32_t address) const override {
        if (region != "ram" || address >= bytes.size()) return std::nullopt;
        return address;
    }
};

class FakeMouse final : public PointingDevice {
public:
    PointerCounts owing{0, 0};

    std::string_view device_id() const override { return "mouse"; }
    std::string_view display_name() const override { return "Mouse"; }
    std::span<const PointingDeviceButton> buttons() const override { return {}; }
    void move(int32_t dx, int32_t dy) override {
        owing.x += dx;
        owing.y += dy;
    }
    void set_button(std::string_view, bool) override {}
    PointerCounts owed() const override { return owing; }
    // The model passes a frame's counts all at its end, so a reading is
    // settled unless a test says otherwise.
    PointerActivity activity() const override { return activity_now; }
    PointerActivity activity_now{{false, 100000}, {false, 100000}};
};

// Software that adds four units a count to a coordinate kept on the screen.
struct Guest {
    FakeRam ram;
    FakeMouse mouse;
    PointerFollower follower{mouse};
    size_t x_offset = 0xDA6;
    size_t y_offset = 0xDA8;
    int x = 640;
    int y = 512;
    int lowest_x = 0;
    int highest_x = 1276;
    int highest_y = 1020;
    int x_units = 4;  // what a count adds
    int y_units = 4;
    int counts_a_frame = 10;
    int x_width = 2;  // in bytes
    std::function<void(int dx, int dy)> also;  // given the counts of each frame

    // Writes each report and frame as the server would, if set.
    PointerTraceWriter* trace = nullptr;
    uint64_t sequence = 0;
    int frames_run = 0;
    std::vector<PointerCounts> asked_by_frame;

    Guest() { store(); }

    void store() {
        if (x_width == 1) {
            ram.bytes[x_offset] = static_cast<uint8_t>(x);
        } else {
            ram.set_word(x_offset, x);
        }
        ram.set_word(y_offset, y);
    }

    // The host's pointer is here; while traced, at a quarter unit, which the
    // trace holds exactly.
    void report(GraphicsPoint at) {
        if (trace) at = {std::round(at.x * 4) / 4, std::round(at.y * 4) / 4};
        follower.point_at(at);
        if (trace) {
            trace->event(frames_run * 40000ull, "mouse", ++sequence,
                         "at=" + PointerTraceWriter::point(at), {});
        }
    }

    // For a replay: the model passes a frame's counts all at its end.
    void run_to(double) {}
    void press(const std::string&, bool) {}

    void frame() {
        const int dx = std::clamp(mouse.owing.x, -counts_a_frame, counts_a_frame);
        const int dy = std::clamp(mouse.owing.y, -counts_a_frame, counts_a_frame);
        mouse.owing.x -= dx;
        mouse.owing.y -= dy;
        x = std::clamp(x + x_units * dx, lowest_x, highest_x);
        y = std::clamp(y + y_units * dy, 0, highest_y);
        store();
        if (also) also(dx, dy);
        follower.frame(ram);
        ++frames_run;
        asked_by_frame.push_back(follower.last_frame().asked);
        if (trace) trace->frame(frames_run * 40000ull, "mouse", follower.last_frame());
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) frame();
    }

    // The hand goes round in circles. How many frames it took to be observed.
    int wander(int most = 400) {
        for (int i = 0; i < most; ++i) {
            const double angle = i * 2 * 3.14159265 / 75;
            report({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
            frame();
            if (follower.observed()) return i;
        }
        return most;
    }
};

}  // namespace

TEST_CASE("The guest's coordinates are found by what moves with the mouse", "[pointer]") {
    Guest guest;
    int tick = 0;
    int both = 600;
    int backwards = 600;
    guest.also = [&](int dx, int dy) {
        guest.ram.set_word(0x100, (tick += 4) % 1000);          // always counting
        guest.ram.set_word(0x200, both += 4 * (dx + dy));       // follows both axes
        guest.ram.set_word(0x300, backwards -= 4 * dx);         // mirrored
        guest.ram.set_word(0x400, guest.x / 32);                // a text column
    };
    CHECK(guest.wander() < 100);

    // A mirrored copy is found too, but followed only after the upright one.
    const auto found = guest.follower.variables(guest.ram);
    REQUIRE(found.x.size() == 2);
    REQUIRE(found.y.size() == 1);
    CHECK(found.x[0].address == 0xDA6);
    CHECK(found.x[0].units_per_count == 4);
    CHECK(found.x[0].scale > 0);
    CHECK(found.x[1].address == 0x300);
    CHECK(found.x[1].scale < 0);
    CHECK(found.y[0].address == 0xDA8);
    CHECK(found.y[0].units_per_count == 4);
}

namespace {

// Software like Quest Paint's driver: a unit for each edge of either pulse
// wave, so two a count, on a screen 320 pixels across and 256 lines down, its
// coordinate held to the screen. Every third frame ends with a count half
// done, and the device says so.
struct PixelGuest {
    FakeRam ram;
    FakeMouse mouse;
    PointerFollower follower{mouse};
    size_t x_offset = 0x0D92;
    size_t y_offset = 0x0D94;
    int x = 160;
    int y = 128;              // up the screen
    bool y_down = false;      // the word counts down the screen instead
    int counts_a_frame = 10;
    int x_half = 0;           // the way a count half done is going, or 0
    int y_half = 0;
    int frames_run = 0;
    FrameMetadata display;

    PixelGuest() {
        display.width = 320;
        display.height = 256;
        display.regions = {{0, 256, 320}};
        store();
    }

    void store() {
        ram.set_word(x_offset, x);
        ram.set_word(y_offset, y_down ? 255 - y : y);
    }

    // One axis's edges for a frame: the second edge of a count half done,
    // then whole counts, and perhaps the first edge of one more.
    void pass(int& value, int& owing, int& half, int highest, bool split,
              PointerAxisActivity& activity) {
        const auto step = [&](int direction) { value = std::clamp(value + direction, 0, highest); };
        if (half != 0) {
            step(half);
            owing -= half;
            half = 0;
        }
        const int counts = std::clamp(owing, -counts_a_frame, counts_a_frame);
        if (counts != 0) {
            const int direction = counts > 0 ? 1 : -1;
            int whole = std::abs(counts);
            if (split) {
                --whole;
                half = direction;
            }
            for (int i = 0; i < whole; ++i) {
                step(direction);
                step(direction);
            }
            owing -= direction * whole;
            if (half != 0) step(half);
        }
        activity = {half != 0, half != 0 ? 10u : 100000u};
    }

    void frame() {
        const bool split = frames_run % 3 == 2;
        pass(x, mouse.owing.x, x_half, 319, split, mouse.activity_now.x);
        pass(y, mouse.owing.y, y_half, 255, split, mouse.activity_now.y);
        store();
        follower.frame(ram, display);
        ++frames_run;
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) frame();
    }

    // The hand goes round in circles.
    void wander(int count) {
        for (int i = 0; i < count; ++i) {
            const double angle = i * 2 * 3.14159265 / 75;
            follower.point_at(
                {640 + 300 * std::sin(angle), 512 + 250 * (1 - std::cos(angle)) - 125});
            frame();
        }
    }
    // The hand goes to a point and rests there.
    void rest_at(GraphicsPoint at, int count = 60) {
        follower.point_at(at);
        frames(count);
    }
};

}  // namespace

TEST_CASE("A coordinate in the screen's pixels is found and placed once pressed to an edge",
          "[pointer]") {
    PixelGuest guest;
    guest.wander(300);

    // Found, two units a count though a reading with a count half done is odd,
    // but where it is on the screen not yet known.
    auto found = guest.follower.variables(guest.ram);
    REQUIRE_FALSE(found.x.empty());
    REQUIRE_FALSE(found.y.empty());
    CHECK(found.x[0].address == 0x0D92);
    CHECK(found.x[0].units_per_count == 2);
    CHECK(found.y[0].address == 0x0D94);
    CHECK(found.y[0].units_per_count == 2);
    CHECK_FALSE(found.x[0].mapped);
    CHECK_FALSE(guest.follower.observed());

    // The right edge and the top place it: where it stops names the screen.
    guest.rest_at({1279, 512});
    guest.rest_at({640, 1023});
    REQUIRE(guest.follower.observed());
    found = guest.follower.variables(guest.ram);
    CHECK(found.x[0].mapped);
    CHECK(found.x[0].scale == Catch::Approx(1279.0 / 319));
    CHECK(found.y[0].mapped);
    CHECK(found.y[0].scale == Catch::Approx(1023.0 / 255));

    guest.rest_at({400, 300});
    CHECK(std::abs(guest.x - 100) <= 2);
    CHECK(std::abs(guest.y - 75) <= 2);
    CHECK(guest.follower.converged());
}

TEST_CASE("A coordinate that counts down the screen is followed", "[pointer]") {
    PixelGuest guest;
    guest.y_down = true;
    guest.store();
    guest.wander(300);
    guest.rest_at({1279, 1023});
    guest.rest_at({0, 0});
    REQUIRE(guest.follower.observed());
    const auto found = guest.follower.variables(guest.ram);
    CHECK(found.y[0].address == 0x0D94);
    CHECK(found.y[0].scale == Catch::Approx(-1023.0 / 255));

    guest.rest_at({400, 300});
    CHECK(std::abs(guest.y - 75) <= 2);
    CHECK(guest.follower.converged());
}

TEST_CASE("A coordinate found but not placed moves by its own units until it is", "[pointer]") {
    PixelGuest guest;
    guest.wander(300);
    REQUIRE_FALSE(guest.follower.observed());
    // From the centre of the screen, a hand a quarter of the way across takes
    // the pointer about as far, at two units a count.
    guest.rest_at({640, 512});
    const int from = guest.x;
    guest.rest_at({960, 512});
    CHECK(std::abs(guest.x - from - 80) <= 16);
}

TEST_CASE("A pointer that meets the edge of the screen is still found", "[pointer]") {
    Guest guest;
    guest.x = 1200;  // the hand takes it 200 to the right and back
    CHECK(guest.wander() < 200);
    CHECK(guest.follower.variables(guest.ram).x.at(0).address == 0xDA6);
}

TEST_CASE("Nothing is read until the mouse is used", "[pointer]") {
    Guest guest;
    guest.frames(50);
    guest.follower.point_at({300, 300});  // an arrival moves nothing
    guest.frames(50);
    CHECK(guest.ram.scans == 0);
    CHECK(guest.ram.read.empty());
}

TEST_CASE("Only the coordinates found are read while they are followed", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.ram.read.clear();
    guest.ram.scans = 0;
    for (int i = 0; i < 20; ++i) {
        guest.follower.point_at({100.0 + 50 * i, 900.0 - 40 * i});
        guest.frames(10);
    }
    CHECK(guest.follower.observed());
    CHECK(guest.ram.scans == 0);
    CHECK(guest.ram.read == std::set<size_t>{0xDA6, 0xDA7, 0xDA8, 0xDA9});
}

TEST_CASE("Coordinates remembered are tried before RAM is searched", "[pointer]") {
    Guest guest;
    guest.follower.remember({{{"ram", 0xDA6, 4, 0, 1276}}, {{"ram", 0xDA8, 4, 0, 1020}}});
    CHECK(guest.wander() < 40);
    CHECK(guest.ram.scans == 0);
}

TEST_CASE("Coordinates the library knows are tried before RAM is searched", "[pointer]") {
    Guest guest;
    guest.follower.know({{{"ram", 0xDA6, 4, 0, 1276}}, {{"ram", 0xDA8, 4, 0, 1020}}});
    CHECK(guest.wander() < 40);
    CHECK(guest.ram.scans == 0);
    // They are the library's to keep, not a search's to remember.
    CHECK(guest.follower.variables(guest.ram).x.empty());
}

TEST_CASE("Coordinates the library has wrong are given up for a search", "[pointer]") {
    Guest guest;
    guest.follower.know({{{"ram", 0xDA7, 4, 0, 1276}}, {{"ram", 0xDA9, 4, 0, 1020}}});
    CHECK(guest.wander() < 200);
    CHECK(guest.ram.scans > 0);
    CHECK(guest.follower.variables(guest.ram).x.at(0).address == 0xDA6);
    CHECK(guest.follower.variables(guest.ram).y.at(0).address == 0xDA8);
}

TEST_CASE("The library's coordinates are followed ahead of those a search found", "[pointer]") {
    Guest guest;
    // Two that move alike until the mouse stops, then are told apart.
    int copy_x = 0;
    guest.also = [&](int, int) {
        guest.ram.set_word(0x500, copy_x ? copy_x : guest.x);
        guest.ram.set_word(0x502, guest.y);
    };
    guest.frame();
    guest.follower.remember({{{"ram", 0x500, 4, 0, 1276}}, {{"ram", 0x502, 4, 0, 1020}}});
    guest.follower.know({{{"ram", 0xDA6, 4, 100, 1000}}, {{"ram", 0xDA8, 4, 100, 1000}}});
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.follower.point_at({640, 512});
    guest.frames(60);
    copy_x = 600;
    guest.frames(3);
    CHECK(guest.follower.position()->x == 640);
}

TEST_CASE("Coordinates that stop following the mouse are dropped and looked for again",
          "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.ram.scans = 0;

    // The same software moves its pointer itself for a while.
    guest.also = [&](int, int) { guest.ram.set_word(0xDA6, guest.x = 1300); };
    for (int i = 0; i < 100 && guest.follower.observed(); ++i) {
        guest.follower.point_at({i % 20 < 10 ? 300.0 : 900.0, 512});
        guest.frame();
    }
    REQUIRE_FALSE(guest.follower.observed());
    guest.also = nullptr;
    guest.x = 640;
    CHECK(guest.wander() < 100);
    CHECK(guest.ram.scans == 0);

    // Other software keeps its pointer elsewhere.
    guest.ram.set_word(0xDA6, 0);
    guest.ram.set_word(0xDA8, 0);
    guest.x_offset = 0x1234;
    guest.y_offset = 0x1236;
    guest.also = [&](int, int) { guest.ram.set_word(0xDA6, 2000); guest.ram.set_word(0xDA8, 2000); };
    guest.frames(5);
    for (int i = 0; i < 10 && !(guest.ram.scans > 0 && guest.follower.observed()); ++i) {
        guest.wander(60);
    }
    CHECK(guest.ram.scans > 0);
    REQUIRE(guest.follower.observed());
    CHECK(guest.follower.variables(guest.ram).x.at(0).address == 0x1234);
}

TEST_CASE("Counts the guest lost are asked for again", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.follower.point_at({1000, 200});
    guest.frames(10);
    guest.x -= 100;  // 25 counts' worth
    guest.frames(60);
    CHECK(guest.x == 1000);
    CHECK(guest.y == 200);
    CHECK(guest.follower.converged());
    CHECK(guest.mouse.owing.x == 0);
}

TEST_CASE("A word read half written is not believed", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.follower.point_at({640, 512});
    guest.frames(60);
    guest.also = [&](int, int) { guest.ram.set_word(0xDA6, guest.x + 256); };
    guest.frame();
    guest.also = nullptr;
    CHECK(guest.mouse.owing.x == 0);
    guest.frames(10);
    CHECK(guest.x == 640);
    CHECK(guest.follower.converged());
}

TEST_CASE("A pointer the guest is holding is reported and not pushed at", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.lowest_x = 400;
    guest.highest_x = 800;

    guest.follower.point_at({1200, 512});
    guest.frames(60);
    CHECK(guest.x == 800);
    CHECK(guest.follower.constrained());
    CHECK_FALSE(guest.follower.converged());

    // It stays so, through the tries to see whether it still is.
    bool always = true;
    for (int i = 0; i < 200; ++i) {
        guest.frame();
        always = always && guest.follower.constrained() && guest.follower.observed();
    }
    CHECK(always);

    // Back inside, nothing has been saved up.
    guest.follower.point_at({600, 512});
    guest.frames(30);
    CHECK(guest.x == 600);
    CHECK(guest.follower.converged());
    CHECK_FALSE(guest.follower.constrained());
}

TEST_CASE("The guest's pointer stays converged while the hand moves", "[pointer]") {
    Guest guest;
    guest.wander();
    guest.frames(60);
    REQUIRE(guest.follower.converged());
    bool always = true;
    for (int i = 0; i < 300; ++i) {
        const double angle = i * 2 * 3.14159265 / 75;  // 840 units a second
        guest.follower.point_at({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
        guest.frame();
        // The hand starts from wherever wandering left it.
        if (i > 60) always = always && guest.follower.converged();
    }
    CHECK(always);
}

TEST_CASE("A pointer held within a character cell of the host's is converged", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.highest_x = 800;
    guest.follower.point_at({824, 512});
    guest.frames(100);
    CHECK(guest.x == 800);
    CHECK(guest.follower.converged());
    CHECK_FALSE(guest.follower.constrained());
}

TEST_CASE("Converged changes only after holding for a tenth of a second", "[pointer]") {
    Guest guest;
    guest.wander();
    guest.follower.point_at({640, 512});
    guest.frames(60);
    REQUIRE(guest.follower.converged());

    guest.follower.point_at({700, 512});  // there within three frames
    for (int i = 0; i < 10; ++i) {
        guest.frame();
        CHECK(guest.follower.converged());
    }
    guest.follower.point_at({100, 512});
    guest.frames(4);
    CHECK(guest.follower.converged());
    guest.frames(2);
    CHECK_FALSE(guest.follower.converged());
}

TEST_CASE("Coordinates in a program's own units are followed on the display", "[pointer]") {
    Guest guest;
    guest.x = 100;
    guest.y = 200;
    guest.x_units = 1;
    guest.counts_a_frame = 20;
    PointerVariable x{"ram", 0xDA6, 1, 0, 635};
    PointerVariable y{"ram", 0xDA8, 1, 0, 507};
    x.scale = 1279.0 / 635;
    SECTION("from the bottom") {
        guest.highest_x = 635;
        guest.highest_y = 507;
        guest.y_units = 1;
        y.scale = 1023.0 / 507;
    }
    SECTION("from the top") {
        guest.highest_x = 635;
        guest.highest_y = 255;
        guest.y_units = -1;
        y.highest = 255;
        y.scale = -1023.0 / 255;
        y.origin = 1023;
    }
    guest.store();
    guest.follower.know({{x}, {y}});
    CHECK(guest.wander() < 100);
    CHECK(guest.ram.scans == 0);

    for (const GraphicsPoint target : {GraphicsPoint{1000, 900}, GraphicsPoint{50, 100}}) {
        guest.follower.point_at(target);
        guest.frames(100);
        CHECK(std::abs(guest.x * x.scale - target.x) <= 4);
        CHECK(std::abs(y.origin + guest.y * y.scale - target.y) <= 5);
        CHECK(std::abs(guest.follower.position()->y - target.y) <= 5);
        CHECK(guest.follower.converged());
    }
}

namespace {

// One axis of a guest, driving a PointerVariableSearch directly: every count
// asked for is emitted at once, and the word at 0xDA6 adds four units a count
// while `follows`.
struct SearchRig {
    FakeRam ram;
    PointerVariableSearch search{1280};
    int64_t counts = 0;
    int value = 640;
    bool follows = true;

    SearchRig() { ram.set_word(0xDA6, value); }

    // A frame in which the hand moves `step` counts.
    void frame(int step) {
        counts += step;
        if (follows) value = std::clamp(value + 4 * step, 0, 1276);
        ram.set_word(0xDA6, value);
        search.frame(ram, counts, counts, 0);
    }

    // Back and forth, 8 counts a frame, for this many frames.
    void wiggle(int frames, int phase = 0) {
        for (int i = 0; i < frames; ++i) frame((i + phase) % 12 < 6 ? 8 : -8);
    }

    // Frames until it is tracked, moving one way 8 counts a frame.
    int frames_to_track(int most = 100) {
        for (int i = 0; i < most; ++i) {
            frame(i < most / 2 ? 8 : -8);
            if (search.found()) return i + 1;
        }
        return most;
    }
};

const PointerVariable KNOWN_X{"ram", 0xDA6, 4, 0, 1276};

}  // namespace

TEST_CASE("A known word is tracked within a batch of starting to move, however long it was still",
          "[pointer]") {
    // Before it moves, the search has scanned RAM and found nothing, whatever
    // its phase when the word starts.
    for (int still_frames = 4; still_frames < 60; ++still_frames) {
        SearchRig rig;
        rig.search.know({KNOWN_X});
        rig.follows = false;
        rig.wiggle(still_frames);
        REQUIRE_FALSE(rig.search.found());
        rig.follows = true;
        // A batch is 16 counts, two frames; the one under way when it starts
        // may be judged a miss.
        CHECK(rig.frames_to_track() <= 4);
    }
}

TEST_CASE("A known word that misses is still followed when it follows again", "[pointer]") {
    SearchRig rig;
    rig.search.know({KNOWN_X});
    REQUIRE(rig.frames_to_track() <= 4);

    // The guest moves it against the counts for several batches.
    bool kept = true;
    for (int i = 0; i < 12; ++i) {
        rig.counts += 8;
        rig.value -= 32;
        rig.ram.set_word(0xDA6, rig.value);
        rig.search.frame(rig.ram, rig.counts, rig.counts, 0);
        kept = kept && rig.search.found().has_value();
    }
    CHECK(kept);

    rig.wiggle(8);
    REQUIRE(rig.search.found());
    CHECK(rig.search.found()->position == rig.value);
}

TEST_CASE("A remembered word is tried again before a scan once it is lost", "[pointer]") {
    SearchRig rig;
    rig.search.remember(KNOWN_X);
    REQUIRE(rig.frames_to_track() <= 4);
    REQUIRE(rig.ram.scans == 0);

    // It stops following for a while, and is let go.
    rig.value = 2000;
    rig.follows = false;
    for (int i = 0; i < 12 && rig.search.found(); ++i) rig.frame(8);
    REQUIRE_FALSE(rig.search.found());

    rig.value = 640;
    rig.follows = true;
    CHECK(rig.frames_to_track() <= 6);
    CHECK(rig.ram.scans == 0);
}

TEST_CASE("A known word that moves the wrong way for a batch is still followed and steered from",
          "[pointer]") {
    // As when the guest holds interrupts off across two edges and reads the
    // direction wrongly.
    Guest guest;
    guest.follower.know({{KNOWN_X}, {{"ram", 0xDA8, 4, 0, 1020}}});
    REQUIRE(guest.wander() < 40);
    guest.follower.point_at({640, 512});
    guest.frames(30);
    REQUIRE(guest.follower.converged());
    guest.ram.scans = 0;

    guest.follower.point_at({1000, 512});
    guest.x_units = -4;
    bool observed = true;
    for (int i = 0; i < 10; ++i) {  // several batches of 16 counts
        guest.frame();
        observed = observed && guest.follower.observed();
    }
    // It went the wrong way, and the follower saw where it went.
    CHECK(guest.x < 640);
    CHECK(guest.follower.position()->x == guest.x);
    guest.x_units = 4;
    for (int i = 0; i < 60; ++i) {
        guest.frame();
        observed = observed && guest.follower.observed();
    }
    CHECK(observed);
    CHECK(guest.ram.scans == 0);
    CHECK(guest.x == 1000);
    CHECK(guest.follower.converged());
}

TEST_CASE("A coordinate the library says is a byte is read as one, followed and steered from",
          "[pointer]") {
    Guest guest;
    guest.x_width = 1;
    guest.x = 100;
    guest.x_units = 1;
    guest.highest_x = 255;
    guest.ram.bytes[0xDA7] = 0xA5;  // the byte after it is something else
    guest.store();
    PointerVariable x{"ram", 0xDA6, 1, 0, 255};
    x.width = 1;
    x.scale = 1279.0 / 255;
    guest.follower.know({{x}, {{"ram", 0xDA8, 4, 0, 1020}}});
    CHECK(guest.wander() < 100);
    CHECK(guest.ram.scans == 0);

    guest.follower.point_at({1000, 600});
    guest.frames(100);
    CHECK(std::abs(guest.x * x.scale - 1000) <= x.scale);
    CHECK(guest.follower.converged());
    CHECK(guest.ram.bytes[0xDA7] == 0xA5);
}

TEST_CASE("A pointer trace begins by describing its machine, which reading skips",
          "[pointer][trace]") {
    const auto trace_filepath = beebium::test::unique_temp_path("beebium_pointer_trace_", ".txt");
    {
        PointerTraceWriter trace(trace_filepath.string(), {"model BBC Model B", "fdc acorn-1770"});
        REQUIRE(trace.is_open());
        trace.event(80000, "amx-mouse", 1, "left", {});
    }
    std::ifstream in(trace_filepath);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    in.clear();
    in.seekg(0);
    const auto records = read_pointer_trace(in);
    in.close();
    std::filesystem::remove(trace_filepath);

    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "# beebium pointer trace 1");
    CHECK(lines[1] == "# model BBC Model B");
    CHECK(lines[2] == "# fdc acorn-1770");
    REQUIRE(records.size() == 1);
    CHECK(records[0].event.input == PointerTraceEvent::Input::Left);
}

TEST_CASE("A pointer trace is read back as it was written", "[pointer][trace]") {
    const auto trace_filepath = beebium::test::unique_temp_path("beebium_pointer_trace_", ".txt");
    {
        PointerTraceWriter trace(trace_filepath.string());
        REQUIRE(trace.is_open());
        trace.event(80000, "amx-mouse", 7, "at=100.50,200.25 pixels=50.00,60.00",
                    {{"execute", true}, {"cancel", false}});
        trace.event(80000, "amx-mouse", 8, "by=-3.00,4.00 points=-1.00,1.00/640x512", {});
        trace.event(80000, "amx-mouse", 9, "left", {});
        PointerFollowerFrame f;
        f.target = GraphicsPoint{100.5, 200.25};
        f.observed = true;
        f.position = GraphicsPoint{96, 204};
        f.error = {4.5, -3.75};
        f.state = "near";
        f.asked = {1, -1};
        f.owed = {2, 0};
        f.converged = true;
        trace.frame(120000, "amx-mouse", f);
    }
    std::ifstream in(trace_filepath);
    const auto records = read_pointer_trace(in);
    in.close();
    std::filesystem::remove(trace_filepath);

    REQUIRE(records.size() == 4);
    const auto& at = records[0].event;
    CHECK_FALSE(records[0].is_frame);
    CHECK(at.cycle == 80000);
    CHECK(at.pointer_id == "amx-mouse");
    CHECK(at.sequence == 7);
    CHECK(at.input == PointerTraceEvent::Input::Position);
    CHECK(at.graphics.x == 100.5);
    CHECK(at.graphics.y == 200.25);
    REQUIRE(at.buttons.size() == 2);
    CHECK(at.buttons[0] == std::pair<std::string, bool>{"execute", true});
    CHECK(at.buttons[1] == std::pair<std::string, bool>{"cancel", false});
    CHECK(records[1].event.input == PointerTraceEvent::Input::Motion);
    CHECK(records[1].event.graphics.x == -3.0);
    CHECK(records[2].event.input == PointerTraceEvent::Input::Left);
    CHECK(records[0].event.host_us <= records[3].frame.host_us);

    const auto& f = records[3].frame;
    REQUIRE(records[3].is_frame);
    CHECK(f.cycle == 120000);
    CHECK(f.observed);
    REQUIRE(f.position);
    CHECK(f.position->x == 96);
    CHECK(f.error.y == -3.75);
    CHECK(f.state == "near");
    CHECK(f.asked.y == -1);
    CHECK(f.owed.x == 2);
    CHECK(f.converged);
    CHECK_FALSE(f.constrained);
}

TEST_CASE("A trace replayed over the same guest asks what was asked as it was made",
          "[pointer][trace]") {
    const auto trace_filepath = beebium::test::unique_temp_path("beebium_pointer_trace_", ".txt");
    Guest made;
    {
        PointerTraceWriter trace(trace_filepath.string());
        made.trace = &trace;
        made.wander();
        // A slow circle reported at 60 Hz, then the hand still.
        int event = 0;
        for (int n = 1; n <= 300; ++n) {
            while ((event + 1) / 60.0 <= n / 50.0) {
                const double a = ++event / 60.0 * 200 / 160;
                made.report({450 + 160 * std::sin(a), 560 - 160 * std::cos(a)});
            }
            made.frame();
        }
        made.frames(25);
        made.trace = nullptr;
    }
    std::ifstream in(trace_filepath);
    const auto records = read_pointer_trace(in);
    in.close();
    std::filesystem::remove(trace_filepath);

    Guest replayed;
    const auto metrics = beebium::test::replay_pointer_trace(records, replayed);
    CHECK(metrics.frames == made.frames_run);
    CHECK(replayed.asked_by_frame.size() == made.asked_by_frame.size());
    bool same = replayed.asked_by_frame.size() == made.asked_by_frame.size();
    for (size_t i = 0; same && i < made.asked_by_frame.size(); ++i) {
        same = replayed.asked_by_frame[i].x == made.asked_by_frame[i].x &&
               replayed.asked_by_frame[i].y == made.asked_by_frame[i].y;
    }
    CHECK(same);
    CHECK(replayed.x == made.x);
    CHECK(replayed.y == made.y);
    CAPTURE(metrics.stalls, metrics.cuts, metrics.reversals, metrics.flats, metrics.seen_flats,
            metrics.lost_while_still);
    CHECK(metrics.stalls == 0);
    CHECK(metrics.lost_while_still == 0);
    CHECK(replayed.follower.converged());
}

TEST_CASE("A flat is a run of one axis asked nothing while the hand moves on both",
          "[pointer][trace]") {
    using beebium::test::ReplayFrame;
    using beebium::test::ReplayMeter;
    auto frame = [](GraphicsPoint moved, PointerCounts asked, GraphicsPoint at) {
        ReplayFrame f;
        f.moved = moved;
        f.asked = asked;
        f.position = at;
        return f;
    };
    SECTION("three frames of it, the quiet axis owed two counts, are one flat") {
        ReplayMeter meter;
        for (int i = 0; i < 5; ++i) meter.add(frame({8, 3}, {2, 0}, {100.0 + 8 * i, 100}));
        CHECK(meter.metrics().flats == 1);
        CHECK(meter.metrics().seen_flats == 1);
    }
    SECTION("two frames of it are not") {
        ReplayMeter meter;
        meter.add(frame({8, 3}, {2, 0}, {100, 100}));
        meter.add(frame({8, 3}, {2, 0}, {108, 100}));
        meter.add(frame({8, 3}, {2, 1}, {116, 104}));
        meter.add(frame({8, 3}, {2, 0}, {124, 104}));
        CHECK(meter.metrics().flats == 0);
    }
    SECTION("a hand all but still on the quiet axis makes none") {
        ReplayMeter meter;
        for (int i = 0; i < 5; ++i) meter.add(frame({8, 0.5}, {2, 0}, {100.0 + 8 * i, 100}));
        CHECK(meter.metrics().flats == 0);
    }
    SECTION("nor does a hand moving on one axis only") {
        ReplayMeter meter;
        for (int i = 0; i < 5; ++i) meter.add(frame({8, 0}, {2, 0}, {100.0 + 8 * i, 100}));
        CHECK(meter.metrics().flats == 0);
    }
}

TEST_CASE("Converged lost while the hand is still is counted", "[pointer][trace]") {
    beebium::test::ReplayMeter meter;
    beebium::test::ReplayFrame f;
    f.position = GraphicsPoint{100, 100};
    f.converged = true;
    for (int i = 0; i < 10; ++i) meter.add(f);
    f.converged = false;
    meter.add(f);
    CHECK(meter.metrics().lost_while_still == 1);
}
