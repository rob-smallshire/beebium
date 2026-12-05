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

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <beebium/extension/PointingDevice.hpp>
#include <beebium/pointing/PointerFollower.hpp>
#include <beebium/pointing/PointerTrace.hpp>
#include <beebium/pointing/ServoPointerFollower.hpp>

#include "pointer_trace_replay.hpp"
#include "test_temp_paths.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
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
    const int* counts_a_frame = nullptr;  // the guest's, at 50 frames a second
    std::vector<PointerCounts> requests;  // every move asked of it

    std::string_view device_id() const override { return "mouse"; }
    std::string_view display_name() const override { return "Mouse"; }
    std::span<const PointingDeviceButton> buttons() const override { return {}; }
    double counts_per_second() const override { return 50.0 * *counts_a_frame; }
    void move(int32_t dx, int32_t dy) override {
        owing.x += dx;
        owing.y += dy;
        requests.push_back({dx, dy});
    }
    void set_button(std::string_view, bool) override {}
    PointerCounts owed() const override { return owing; }
};

// Software that adds four units a count to a coordinate kept on the screen.
struct Guest {
    FakeRam ram;
    FakeMouse mouse;
    SelectedPointerFollower follower{mouse, false};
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
    int x_width = 2;       // in bytes
    int lose_every = 0;    // a count in so many is passed but never shown
    int counted = 0;
    std::function<void(int dx, int dy)> also;  // given the counts of each frame

    // Under the servo law kept for comparison, or the product's.
    explicit Guest(bool servo = false) : follower{mouse, servo} {
        mouse.counts_a_frame = &counts_a_frame;
        store();
    }

    // Writes each report and frame as the server would, if set.
    PointerTraceWriter* trace = nullptr;
    uint64_t sequence = 0;
    int frames_run = 0;
    std::vector<PointerCounts> asked_by_frame;

    // For a replay: the model passes a frame's counts all at its end.
    void run_to(double) {}
    void press(const std::string&, bool) {}

    void store() {
        if (x_width == 1) {
            ram.bytes[x_offset] = static_cast<uint8_t>(x);
        } else {
            ram.set_word(x_offset, x);
        }
        ram.set_word(y_offset, y);
    }

    void frame() {
        const int dx = std::clamp(mouse.owing.x, -counts_a_frame, counts_a_frame);
        const int dy = std::clamp(mouse.owing.y, -counts_a_frame, counts_a_frame);
        mouse.owing.x -= dx;
        mouse.owing.y -= dy;
        x = std::clamp(x + x_units * shown(dx), lowest_x, highest_x);
        y = std::clamp(y + y_units * shown(dy), 0, highest_y);
        store();
        if (also) also(dx, dy);
        follower.frame(ram);
        ++frames_run;
        asked_by_frame.push_back(follower.last_frame().asked);
        if (trace) trace->frame(frames_run * 40000ull, "mouse", follower.last_frame());
    }
    int shown(int counts) {
        int lost = 0;
        for (int i = 0; i < std::abs(counts); ++i) {
            if (lose_every && ++counted % lose_every == 0) ++lost;
        }
        return counts - (counts > 0 ? lost : -lost);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) frame();
    }

    // The hand goes round in circles, on from where it last stopped. How many
    // frames it took to be observed.
    int turned = 0;
    int wander(int most = 400) {
        for (int i = 0; i < most; ++i) {
            const double angle = turned++ * 2 * 3.14159265 / 75;
            report({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
            frame();
            if (follower.observed()) return i;
        }
        return most;
    }

    // Where the hand was last reported.
    GraphicsPoint hand{640, 512};
    void report(GraphicsPoint at) {
        hand = at;
        follower.point_at(at);
        if (trace) {
            trace->event(frames_run * 40000ull, "mouse", ++sequence,
                         "at=" + PointerTraceWriter::point(at), {});
        }
    }

    // A frame: what the hand did in it and what came of it.
    struct Frame {
        int n;               // from 1
        GraphicsPoint hand;  // where it was last reported
        GraphicsPoint moved;  // by the reports in the frame, in units
        PointerCounts asked;  // of the mouse, in the frame
        int x, y;             // the guest's, before
    };

    // The hand where `path` puts it, `t` seconds from now, reported `hz`
    // times a second for this many frames; `each` sees every frame.
    void follow(const std::function<GraphicsPoint(double)>& path, int count, double hz = 60,
                const std::function<void(const Frame&)>& each = {}) {
        int event = 0;
        for (int n = 1; n <= count; ++n) {
            Frame f{n, hand, {0, 0}, {0, 0}, x, y};
            const size_t asked = mouse.requests.size();
            while ((event + 1) / hz <= n / 50.0) {
                const GraphicsPoint from = hand;
                report(path(++event / hz));
                f.moved.x += hand.x - from.x;
                f.moved.y += hand.y - from.y;
            }
            frame();
            f.hand = hand;
            for (size_t i = asked; i < mouse.requests.size(); ++i) {
                f.asked.x += mouse.requests[i].x;
                f.asked.y += mouse.requests[i].y;
            }
            if (each) each(f);
        }
    }

    // The hand goes straight to `to` at `speed` units a second and stays.
    void stroke_to(GraphicsPoint to, double speed = 400, double hz = 60,
                   const std::function<void(const Frame&)>& each = {}) {
        const GraphicsPoint from = hand;
        const double seconds = std::hypot(to.x - from.x, to.y - from.y) / speed;
        follow([&](double t) {
                   const double u = seconds > 0 ? std::min(t / seconds, 1.0) : 1.0;
                   return GraphicsPoint{from.x + u * (to.x - from.x), from.y + u * (to.y - from.y)};
               },
               static_cast<int>(std::ceil(seconds * 50)) + 1, hz, each);
    }

    // The hand goes to `to` and circles it, as a person does, until the
    // guest's pointer is within a count or so of it.
    void come_to(GraphicsPoint to) {
        stroke_to(to);
        for (int i = 0; i < 8; ++i) {
            const auto& at = follower.position();
            if (at && std::abs(at->x - to.x) <= 4.5 && std::abs(at->y - to.y) <= 4.5) return;
            follow([&](double t) {
                       const double a = std::min(t, 1.0) * 2 * 3.14159265358979;
                       return GraphicsPoint{to.x + 40 * std::sin(a), to.y + 40 * (1 - std::cos(a))};
                   },
                   52);
        }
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
        guest.ram.set_word(0x300, backwards -= 4 * dx);         // the wrong way
        guest.ram.set_word(0x400, guest.x / 32);                // a text column
    };
    CHECK(guest.wander() < 100);

    const auto found = guest.follower.variables(guest.ram);
    REQUIRE(found.x.size() == 1);
    REQUIRE(found.y.size() == 1);
    CHECK(found.x[0].address == 0xDA6);
    CHECK(found.x[0].units_per_count == 4);
    CHECK(found.y[0].address == 0xDA8);
    CHECK(found.y[0].units_per_count == 4);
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
    guest.stroke_to({640, 512});
    guest.frames(60);
    copy_x = 600;
    guest.frames(3);
    CHECK(guest.x != 600);
    CHECK(guest.follower.position()->x == guest.x);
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
    for (int i = 0; i < 600 && !(guest.ram.scans > 0 && guest.follower.observed()); ++i) {
        guest.wander(1);
    }
    CHECK(guest.ram.scans > 0);
    REQUIRE(guest.follower.observed());
    CHECK(guest.follower.variables(guest.ram).x.at(0).address == 0x1234);
}

TEST_CASE("Counts the guest lost are made up as the hand next moves, and not before",
          "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.stroke_to({1000, 200});
    guest.frames(10);
    guest.x -= 40;  // 10 counts' worth, within two cells
    const int x = guest.x + 40;
    const size_t asked = guest.mouse.requests.size();
    guest.frames(60);
    CHECK(guest.mouse.requests.size() == asked);
    CHECK(guest.x == x - 40);
    // Away from the guest's pointer, then back.
    guest.stroke_to({1200, 200});
    guest.stroke_to({1000, 200});
    guest.frames(10);
    CHECK(std::abs(guest.x - 1000) <= 4);
    CHECK(std::abs(guest.y - 200) <= 4);
    CHECK(guest.follower.converged());
    CHECK(guest.mouse.owing.x == 0);
}

TEST_CASE("A word read half written is not believed", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.stroke_to({640, 512});
    guest.frames(60);
    REQUIRE(guest.follower.converged());
    const int x = guest.x;
    guest.also = [&](int, int) { guest.ram.set_word(0xDA6, guest.x + 256); };
    guest.report({644, 512});
    guest.frame();
    guest.also = nullptr;
    CHECK(guest.mouse.owing.x == 0);
    guest.frames(10);
    CHECK(std::abs(guest.x - (x + 4)) <= 4);
    CHECK(guest.follower.converged());
}

TEST_CASE("A pointer the guest is holding is reported and not pushed at", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.lowest_x = 400;
    guest.highest_x = 800;

    guest.stroke_to({1200, 512});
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

    // Back inside, nothing has been saved up; the error is made up as the
    // hand goes on moving.
    guest.come_to({600, 512});
    guest.frames(30);
    CHECK(std::abs(guest.x - 600) <= 4);
    CHECK(guest.follower.converged());
    CHECK_FALSE(guest.follower.constrained());
}

TEST_CASE("The guest's pointer stays converged while the hand moves", "[pointer]") {
    Guest guest;
    guest.wander();
    guest.stroke_to({640, 512});
    guest.frames(10);
    REQUIRE(guest.follower.converged());
    bool always = true;
    for (int i = 0; i < 300; ++i) {
        const double angle = i * 2 * 3.14159265 / 75;  // 840 units a second
        guest.report({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
        guest.frame();
        if (i > 10) always = always && guest.follower.converged();
    }
    CHECK(always);
}

TEST_CASE("A pointer held within a character cell of the host's is converged", "[pointer]") {
    Guest guest;
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.highest_x = 800;
    guest.stroke_to({824, 512});
    guest.frames(100);
    CHECK(guest.x == 800);
    CHECK(guest.follower.converged());
    CHECK_FALSE(guest.follower.constrained());
}

TEST_CASE("Converged changes only after holding for a tenth of a second", "[pointer]") {
    Guest guest;
    guest.wander();
    guest.stroke_to({640, 512});
    guest.frames(60);
    REQUIRE(guest.follower.converged());

    guest.stroke_to({700, 512});
    for (int i = 0; i < 10; ++i) {
        guest.frame();
        CHECK(guest.follower.converged());
    }
    // A guest that stops taking counts while the hand goes on.
    guest.highest_x = guest.x;
    guest.report({1000, 512});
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
        guest.come_to(target);
        guest.frames(10);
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
    guest.come_to({640, 512});
    guest.frames(10);
    REQUIRE(guest.follower.converged());
    guest.ram.scans = 0;

    guest.x_units = -4;
    bool observed = true;
    const auto watch = [&](const Guest::Frame&) {
        observed = observed && guest.follower.observed();
    };
    guest.stroke_to({800, 512}, 800, 60, watch);  // several batches of 16 counts
    // It went the wrong way, and the follower saw where it went.
    CHECK(guest.x < 640);
    CHECK(guest.follower.position()->x == guest.x);
    guest.x_units = 4;
    guest.stroke_to({1100, 512}, 400, 60, watch);
    guest.stroke_to({700, 512}, 400, 60, watch);
    guest.stroke_to({1000, 512}, 400, 60, watch);
    guest.frames(10);
    CHECK(observed);
    CHECK(guest.ram.scans == 0);
    CHECK(std::abs(guest.x - 1000) <= 8);
    CHECK(guest.follower.converged());
}

namespace {

// A guest whose pointer has been followed to `start` and is converged there.
Guest& settle(Guest& guest, GraphicsPoint start) {
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.come_to(start);
    guest.frames(10);
    REQUIRE(guest.follower.converged());
    guest.mouse.requests.clear();
    return guest;
}

// A unit either way, as a host reports a hand: the same for the same report.
double jitter_x(int k) { return k * 7 % 3 - 1; }
double jitter_y(int k) { return k * 5 / 3 % 3 - 1; }

constexpr double PI = 3.14159265358979;

}  // namespace

TEST_CASE("A hand still on an axis moves nothing on it, and a moving hand no more than its motion "
          "and a share of it",
          "[pointer][steering]") {
    const int gain = GENERATE(4, 1);
    const int lose_every = GENERATE(0, 8);
    const double hz = GENERATE(60.0, 120.0);
    INFO(gain << " units a count, a count in " << lose_every << " lost, reports at " << hz
              << " Hz");
    Guest guest;
    guest.x_units = guest.y_units = gain;
    guest.counts_a_frame = 40 / gain;  // faster than the hand goes round
    guest.follower.know({{{"ram", 0xDA6, gain, 0, 1276}},
                         {{"ram", 0xDA8, gain, 0, 1020}}});
    settle(guest, {400, 300});
    guest.lose_every = lose_every;
    // Round, still, along x alone, still, along y alone, still with one
    // twitch, and slowly round.
    const GraphicsPoint o = guest.hand;
    const auto at = [&](double t) {
        const int k = static_cast<int>(t * hz + 0.5);
        if (t < 1.0) {
            return GraphicsPoint{o.x + 150 * std::sin(2 * t * PI) + jitter_x(k),
                                 o.y + 150 * (1 - std::cos(2 * t * PI)) + jitter_y(k)};
        }
        const GraphicsPoint p{o.x, o.y};
        if (t < 1.5) return p;
        if (t < 2.5) return GraphicsPoint{p.x + 200 * (t - 1.5), p.y};
        if (t < 3.0) return GraphicsPoint{p.x + 200, p.y};
        if (t < 4.0) return GraphicsPoint{p.x + 200, p.y + 200 * (t - 3.0)};
        if (t < 4.5) return GraphicsPoint{p.x + 200 + (t > 4.2 ? 3 : 0), p.y + 200};
        const double u = t - 4.5;
        return GraphicsPoint{p.x + 203 + 100 * std::sin(u * PI / 1.5) + jitter_x(k),
                             p.y + 200 + 100 * (1 - std::cos(u * PI / 1.5)) + jitter_y(k)};
    };
    int still_moved = 0;  // on an axis the hand did not move
    int over = 0;         // by more than the hand's motion and a share of it
    int frames_still = 0;
    double worst_ratio = 0.0;
    guest.follow(at, 300, hz, [&](const Guest::Frame& f) {
        const bool near = std::abs(f.hand.x - guest.x) <= 48 && std::abs(f.hand.y - guest.y) <= 48;
        for (const auto& [moved, asked] :
             {std::pair{f.moved.x, f.asked.x}, std::pair{f.moved.y, f.asked.y}}) {
            if (moved == 0) {
                ++frames_still;
                still_moved += asked != 0;
                continue;
            }
            const double d = std::abs(moved) / gain;
            over += std::abs(asked) > (near ? 1.25 : 2.0) * d + 2;
            if (d >= 1) worst_ratio = std::max(worst_ratio, std::abs(asked) / d);
        }
    });
    INFO(frames_still << " axis-frames still, worst ratio " << worst_ratio);
    REQUIRE(frames_still > 100);
    CHECK(still_moved == 0);
    CHECK(over == 0);
}

TEST_CASE("A hand drawing a slow circle is drawn by the guest's pointer as the hand drew it",
          "[pointer][steering]") {
    const double speed = GENERATE(100.0, 200.0);  // units a second
    const double hz = GENERATE(60.0, 120.0);
    INFO(speed << " units a second, reports at " << hz << " Hz, jittered by a unit");
    Guest guest;
    const double radius = 160;
    const GraphicsPoint centre{450, 560};
    const double omega = speed / radius;
    const auto at = [&](double t) {
        const int k = static_cast<int>(t * hz + 0.5);
        return GraphicsPoint{centre.x + radius * std::sin(omega * t) + jitter_x(k),
                             centre.y - radius * std::cos(omega * t) + jitter_y(k)};
    };
    settle(guest, at(0));
    double apart = 0.0;  // the guest's travel from the hand's, in counts
    int stalls = 0;      // the hand moved two counts or more, the guest not at all
    double worst = 0.0;
    std::vector<GraphicsPoint> recent;
    int still = 0;
    double travelled_still = 0.0;
    guest.follow(at, static_cast<int>(2 * PI / omega * 50), hz, [&](const Guest::Frame& f) {
        if (f.n <= 25) return;  // the pointer settled within a count of the hand
        apart = std::max(
            {apart, std::abs(f.hand.x - guest.x) / 4, std::abs(f.hand.y - guest.y) / 4});
        if (guest.x == f.x && guest.y == f.y) {
            ++still;
            travelled_still += std::hypot(f.moved.x, f.moved.y) / 4;
            stalls += still >= 2 && travelled_still >= 2.0;
        } else {
            still = 0;
            travelled_still = 0.0;
        }
        worst = std::max(worst,
                         std::abs(std::hypot(guest.x - centre.x, guest.y - centre.y) - radius));
    });
    INFO(stalls << " stalls, " << apart << " counts apart at most, " << worst
                << " units from the circle at most");
    // Measured: 0.9 and 1.0 counts apart, and 3.9 and 3.8 units off the
    // circle, at 100 and 200 units a second.
    CHECK(stalls == 0);
    CHECK(apart <= 1.0);
    CHECK(worst <= 4.0 + std::sqrt(2.0));  // within a count, and the reports' unit either way
}

TEST_CASE("Counts a guest loses while the hand draws are made up as it draws",
          "[pointer][steering]") {
    const double hz = GENERATE(60.0, 120.0);
    INFO("reports at " << hz << " Hz");
    Guest guest;
    const double radius = 160;
    const GraphicsPoint centre{450, 560};
    const double omega = 200 / radius;
    const auto at = [&](double t) {
        const int k = static_cast<int>(t * hz + 0.5);
        return GraphicsPoint{centre.x + radius * std::sin(omega * t) + jitter_x(k),
                             centre.y - radius * std::cos(omega * t) + jitter_y(k)};
    };
    settle(guest, at(0));
    guest.lose_every = 8;
    double worst = 0.0, last = 0.0;
    guest.follow(at, static_cast<int>(3 * 2 * PI / omega * 50), hz, [&](const Guest::Frame& f) {
        last = std::hypot(f.hand.x - guest.x, f.hand.y - guest.y);
        worst = std::max(worst, last);
    });
    INFO("apart " << worst << " units at most, " << last << " at the end");
    // Never two cells apart, so never brought together whatever the hand.
    CHECK(worst <= 16.0);
    CHECK(last <= 16.0);
}

TEST_CASE("A hand arriving away from the guest's pointer has it come under the host's within a "
          "second, still or moving",
          "[pointer][steering]") {
    const double degrees = GENERATE(-1.0, 0.0, 45.0, 90.0, 180.0);  // -1: still
    const double hz = GENERATE(60.0, 120.0);
    INFO("arriving 400 units right of the guest's pointer, "
         << (degrees < 0 ? std::string("still") : "moving at " + std::to_string(degrees))
         << ", reports at " << hz << " Hz");
    Guest guest;
    settle(guest, {300, 400});
    guest.follower.leave();
    const GraphicsPoint arrival{guest.x + 400.0, static_cast<double>(guest.y)};
    guest.hand = arrival;
    guest.follower.point_at(arrival);
    const double angle = degrees * PI / 180;
    const double speed = degrees < 0 ? 0.0 : 300.0;
    const auto at = [&](double t) {
        const double u = speed * std::min(t, 1.5);
        return GraphicsPoint{arrival.x + u * std::cos(angle), arrival.y + u * std::sin(angle)};
    };
    int converged_at = -1;
    double past = 0.0;  // beyond the hand, along the way the guest's pointer came
    bool stayed = true;
    guest.follow(at, 100, hz, [&](const Guest::Frame& f) {
        const bool near = std::abs(f.hand.x - guest.x) <= 32 && std::abs(f.hand.y - guest.y) <= 32;
        if (converged_at < 0 && near) converged_at = f.n;
        if (converged_at >= 0) stayed = stayed && near;
        if (converged_at < 0 || f.n <= converged_at + 2) past = std::max(past, guest.x - f.hand.x);
    });
    INFO("converged at frame " << converged_at << ", " << past << " units past the hand");
    REQUIRE(converged_at >= 0);
    CHECK(converged_at <= 50);
    CHECK(past <= 4.0);
    CHECK(stayed);
    CHECK(guest.follower.converged());
}

TEST_CASE("A pointer the guest put two cells or more from a still hand is brought to it",
          "[pointer][steering]") {
    Guest guest;
    settle(guest, {640, 512});
    const int x = guest.x;
    guest.x -= 100;  // as when a program puts its pointer somewhere
    guest.frames(5);
    CHECK(std::abs(guest.x - x) <= 4);
    CHECK(guest.mouse.owing.x == 0);
    // Within two cells it is left until the hand moves.
    guest.x -= 40;
    const size_t asked = guest.mouse.requests.size();
    guest.frames(30);
    CHECK(guest.mouse.requests.size() == asked);
}

TEST_CASE("A hand that goes on past where the guest keeps its pointer moves it at once on "
          "coming back",
          "[pointer][steering]") {
    Guest guest;
    settle(guest, {640, 512});
    guest.lowest_x = 400;
    guest.highest_x = 800;
    int most_owed = 0;
    guest.stroke_to({1100, 512}, 400, 60, [&](const Guest::Frame&) {
        most_owed = std::max(most_owed, std::abs(guest.mouse.owing.x));
    });
    // Held still past the edge, the pointer is tried every half second, and
    // what it is sent it does not keep.
    guest.frames(5);
    const size_t asked = guest.mouse.requests.size();
    guest.frames(100);
    CHECK(guest.mouse.requests.size() - asked <= 4);
    guest.frames(1);
    CHECK(guest.x == 800);
    CHECK(most_owed <= 2 * guest.counts_a_frame);
    CHECK(guest.mouse.owing.x == 0);  // nothing banked
    std::vector<int> xs;
    guest.stroke_to({600, 512}, 400, 60, [&](const Guest::Frame&) { xs.push_back(guest.x); });
    REQUIRE(xs.size() > 2);
    CHECK(xs.at(0) < 800);
}

TEST_CASE("A long fast move that stops comes to rest when the hand does", "[pointer][steering]") {
    const bool jitter = GENERATE(false, true);
    const int lose_every = GENERATE(0, 8);
    const double degrees = GENERATE(0.0, 35.0);
    const double hz = GENERATE(60.0, 120.0);
    INFO((jitter ? "jittered" : "steady") << " reports at " << hz << " Hz, a count in "
                                           << lose_every << " lost, at " << degrees << " degrees");
    Guest guest;
    const GraphicsPoint start{150, 200};
    settle(guest, start);
    guest.lose_every = lose_every;
    const double angle = degrees * PI / 180;
    const auto at = [&](double t) {
        const double u = 800 * std::min(t, 0.8);
        GraphicsPoint p{start.x + u * std::cos(angle), start.y + u * std::sin(angle)};
        if (jitter && t > 0.8) {
            const int k = static_cast<int>(t * hz);
            p.x += k % 3 - 1;
            p.y += (k / 3) % 3 - 1;
        }
        return p;
    };
    const GraphicsPoint stop = at(0.8);
    int moves = 0, away = 0, last_move = 0;
    guest.follow(at, 115, hz, [&](const Guest::Frame& f) {
        if (f.n <= 40 || (guest.x == f.x && guest.y == f.y)) return;
        // Within a count of the hand, a jittering hand may move it.
        ++moves;
        last_move = f.n - 40;
        away += std::hypot(stop.x - guest.x, stop.y - guest.y) >
                std::max(std::hypot(stop.x - f.x, stop.y - f.y), 4 * std::sqrt(2.0) + 2);
    });
    INFO(moves << " moves after the stop, the last at stop+" << last_move << ", " << away
               << " away");
    // What the last frame of motion asked is shown in the next. A hand
    // reported a unit either way is moving, so counts the guest lost are
    // made up while it does, a count at a time towards it.
    CHECK(away == 0);
    if (!jitter) CHECK(moves <= 1);
    if (!jitter) CHECK(last_move <= 1);
    if (lose_every == 0) CHECK(moves <= 2);
}

TEST_CASE("A steady hand reported at a host's event rate moves the guest's pointer as it moves",
          "[pointer][steering]") {
    // Positions arrive at 60 or 120 a second against 50 frames, so a frame
    // sees one or two of them at 60; the guest's pointer moves in each frame
    // by what the hand did in it, to within a count, and stays on the hand's
    // line.
    const double hz = GENERATE(60.0, 120.0);
    const double speed = GENERATE(150.0, 450.0);  // units a second, at 15 degrees
    INFO(hz << " Hz, " << speed << " units a second");
    Guest guest;
    const GraphicsPoint start{200, 300};
    settle(guest, start);
    const double angle = 15 * PI / 180;
    const auto at = [&](double t) {
        return GraphicsPoint{start.x + speed * t * std::cos(angle),
                             start.y + speed * t * std::sin(angle)};
    };
    double worst_step = 0.0;
    double worst = 0.0;
    const int frames = static_cast<int>(900.0 / (speed * std::cos(angle)) * 50);  // on the screen
    guest.follow(at, frames, hz, [&](const Guest::Frame& f) {
        worst_step = std::max({worst_step, std::abs((guest.x - f.x) - f.moved.x) / 4,
                               std::abs((guest.y - f.y) - f.moved.y) / 4});
        worst = std::max(worst, std::abs(-(guest.x - start.x) * std::sin(angle) +
                                         (guest.y - start.y) * std::cos(angle)));
    });
    INFO("steps off the hand's motion by " << worst_step << " counts at most, " << worst
                                            << " units off its line");
    CHECK(worst_step <= 1.25);  // 1.03 measured
    CHECK(worst <= 4.0);        // a count
}

TEST_CASE("A still hand that twitches moves the guest's pointer by the twitch",
          "[pointer][steering]") {
    const int counts = GENERATE(1, 2, 4, 8);
    INFO("a twitch of " << counts << " counts");
    Guest guest;
    settle(guest, {400, 400});
    for (int twitch = 1; twitch <= 4; ++twitch) {
        const int before = guest.x;
        guest.report({guest.hand.x + counts * 4.0, guest.hand.y});
        guest.frames(15);
        CHECK(std::abs(guest.x - before - counts * 4) <= 4);
    }
}

TEST_CASE("A hand that turns back takes the guest's pointer back in the frame it turns",
          "[pointer][steering]") {
    Guest guest;
    settle(guest, {300, 512});
    std::vector<int> xs;
    // Right at 800 units a second for 0.4 seconds, then back.
    const auto at = [](double t) {
        return GraphicsPoint{300 + 800 * std::min(t, 0.4) - 800 * std::max(t - 0.4, 0.0), 512};
    };
    int turned = -1;
    guest.follow(at, 40, 60, [&](const Guest::Frame& f) {
        xs.push_back(guest.x);
        if (turned < 0 && f.moved.x < 0) turned = f.n - 1;
    });
    REQUIRE(turned > 0);
    CHECK(xs.at(turned) < xs.at(turned - 1));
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

    guest.come_to({1000, 600});
    guest.frames(10);
    CHECK(std::abs(guest.x * x.scale - 1000) <= 2 * x.scale);
    CHECK(guest.follower.converged());
    CHECK(guest.ram.bytes[0xDA7] == 0xA5);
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
        made.follow([](double t) {
                        const double a = t * 200 / 160;
                        return GraphicsPoint{450 + 160 * std::sin(a), 560 - 160 * std::cos(a)};
                    },
                    300, 60);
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
    CHECK(metrics.reversals == 0);
    CHECK(metrics.lost_while_still == 0);

    // The same hand under the law kept for comparison.
    Guest servo(true);
    const auto servo_metrics = beebium::test::replay_pointer_trace(records, servo);
    CHECK(servo_metrics.frames == made.frames_run);
    CHECK(servo.follower.converged());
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
