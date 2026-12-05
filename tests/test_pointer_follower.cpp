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

#include <algorithm>
#include <cmath>
#include <cstdint>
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
    int x_width = 2;       // in bytes
    int lose_every = 0;    // a count in so many is passed but never shown
    int counted = 0;
    std::function<void(int dx, int dy)> also;  // given the counts of each frame

    Guest() {
        mouse.counts_a_frame = &counts_a_frame;
        store();
    }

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

    // The hand goes round in circles. How many frames it took to be observed.
    int wander(int most = 400) {
        for (int i = 0; i < most; ++i) {
            const double angle = i * 2 * 3.14159265 / 75;
            follower.point_at({640 + 200 * std::sin(angle), 512 + 200 * (1 - std::cos(angle))});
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

namespace {

// A guest settled with its pointer at `start`, the word a frame late or not.
Guest& settle(Guest& guest, GraphicsPoint start) {
    guest.wander();
    REQUIRE(guest.follower.observed());
    guest.follower.point_at(start);
    guest.frames(60);
    REQUIRE(guest.follower.converged());
    guest.mouse.requests.clear();
    return guest;
}

int sign(double value) { return (value > 0) - (value < 0); }

// The furthest the guest's pointer is from a hand going round at 600 units a
// second, in units: 17.8 measured, a frame of the hand's motion and a count.
// It aims where the hand is, not a frame on, since a hand that stops is gone
// past by as much as it is led; the host's pointer is hidden, so a guest's a
// frame behind it is not seen to be.
constexpr double TRAILING_BOUND = 20.0;

}  // namespace

TEST_CASE("The guest's pointer goes to a diagonal target in a straight line, both axes together",
          "[pointer][steering]") {
    Guest guest;
    settle(guest, {400, 400});
    const double x0 = guest.x, y0 = guest.y;
    const GraphicsPoint target{x0 + 400, y0 + 200};
    guest.follower.point_at(target);

    int x_arrived = -1, y_arrived = -1;
    double worst = 0.0;
    for (int i = 0; i < 100; ++i) {
        guest.frame();
        // From the line through the start and the target, in units.
        const double off = std::abs((guest.x - x0) * 200 - (guest.y - y0) * 400) /
                           std::hypot(400.0, 200.0);
        worst = std::max(worst, off);
        if (x_arrived < 0 && std::abs(guest.x - target.x) <= 4) x_arrived = i;
        if (y_arrived < 0 && std::abs(guest.y - target.y) <= 4) y_arrived = i;
    }
    CHECK(worst <= 4.0);  // a count
    REQUIRE(x_arrived >= 0);
    CHECK(x_arrived == y_arrived);
    CHECK(std::none_of(guest.mouse.requests.begin(), guest.mouse.requests.end(),
                       [](const PointerCounts& c) { return c.x < 0 || c.y < 0; }));
}

TEST_CASE("The guest's pointer follows a hand going round at touchpad speed, close behind",
          "[pointer][steering]") {
    // 600 units a second on a circle of radius 200: 12 units a frame.
    Guest guest;
    const auto at = [](int i) {
        const double angle = i * 0.06;
        return GraphicsPoint{640 + 200 * std::sin(angle), 512 - 200 * std::cos(angle)};
    };
    settle(guest, at(0));

    double trailing = 0.0;
    int overshoots = 0;
    int x_flips = 0, y_flips = 0;
    int x_last = 0, y_last = 0;
    for (int i = 1; i < 1 + 2 * 105; ++i) {  // twice round
        const GraphicsPoint target = at(i);
        const GraphicsPoint velocity{target.x - at(i - 1).x, target.y - at(i - 1).y};
        guest.follower.point_at(target);
        const size_t asked = guest.mouse.requests.size();
        guest.frame();
        PointerCounts request{0, 0};
        for (size_t k = asked; k < guest.mouse.requests.size(); ++k) {
            request.x += guest.mouse.requests[k].x;
            request.y += guest.mouse.requests[k].y;
        }
        if (i < 10) continue;  // under way
        // What the guest showed against where the hand was when it was asked.
        trailing = std::max(trailing, std::hypot(target.x - guest.x, target.y - guest.y));
        if (sign(target.x - guest.x) == -sign(velocity.x) && std::abs(target.x - guest.x) > 4) {
            ++overshoots;
        }
        if (sign(target.y - guest.y) == -sign(velocity.y) && std::abs(target.y - guest.y) > 4) {
            ++overshoots;
        }
        if (request.x != 0) {
            x_flips += x_last != 0 && sign(request.x) != x_last;
            x_last = sign(request.x);
        }
        if (request.y != 0) {
            y_flips += y_last != 0 && sign(request.y) != y_last;
            y_last = sign(request.y);
        }
    }
    INFO("trailing " << trailing);
    // Each component of the hand's velocity changes sign twice a time round.
    CHECK(x_flips <= 4);
    CHECK(y_flips <= 4);
    CHECK(overshoots == 0);
    CHECK(trailing <= TRAILING_BOUND);
}

TEST_CASE("A hand that turns back is followed back within two frames", "[pointer][steering]") {
    Guest guest;
    settle(guest, {300, 512});
    const int r = guest.counts_a_frame;  // the counts an axis emits in a frame
    bool bounded = true;
    guest.follower.point_at({1200, 512});
    for (int i = 0; i < 5; ++i) {
        guest.frame();
        bounded = bounded && std::abs(guest.mouse.owing.x) <= r * 3 / 2;
    }
    const int turned_at = guest.x;
    guest.follower.point_at({300, 512});
    int furthest = turned_at;
    std::vector<int> xs;
    for (int i = 0; i < 40; ++i) {
        guest.frame();
        bounded = bounded && std::abs(guest.mouse.owing.x) <= r * 3 / 2;
        furthest = std::max(furthest, guest.x);
        xs.push_back(guest.x);
    }
    CHECK(bounded);
    CHECK(xs.at(2) < xs.at(1));  // going back by the second frame
    CHECK(furthest <= turned_at + 2 * r * guest.x_units);
    CHECK(std::abs(xs.back() - 300) <= 4);
}

TEST_CASE("A hand that jumps back beside the guest's pointer is not overshot",
          "[pointer][steering]") {
    // A jump is not a speed to keep up with.
    Guest guest;
    settle(guest, {640, 512});
    guest.follower.point_at({900, 512});  // for a frame
    guest.frame();
    guest.follower.point_at({650, 512});
    int least = 2000;
    for (int i = 0; i < 20; ++i) {
        guest.frame();
        least = std::min(least, guest.x);
    }
    CHECK(least >= 650 - 4);
    CHECK(std::abs(guest.x - 650) <= 4);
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

TEST_CASE("A steady hand reported at a host's event rate moves the guest's pointer evenly",
          "[pointer][steering]") {
    // Positions arrive at 60 or 120 a second against 50 frames, so a frame
    // sees one or two of them at 60; the guest's pointer, at four units a
    // count, should still move by the hand's speed a frame to within a count.
    const double hz = GENERATE(60.0, 120.0);
    const double speed = GENERATE(150.0, 450.0);  // units a second, at 15 degrees
    INFO(hz << " Hz, " << speed << " units a second");
    Guest guest;
    const GraphicsPoint start{200, 300};
    settle(guest, start);
    const double angle = 15 * 3.14159265358979 / 180;
    const auto at = [&](double t) {
        return GraphicsPoint{start.x + speed * t * std::cos(angle),
                             start.y + speed * t * std::sin(angle)};
    };
    const double x_counts = speed * std::cos(angle) / 50 / 4;  // a frame
    const double y_counts = speed * std::sin(angle) / 50 / 4;
    int event = 0;
    int last_x = guest.x, last_y = guest.y;
    int uneven = 0;
    double worst = 0.0;
    const int frames = static_cast<int>(900.0 / (speed * std::cos(angle)) * 50);  // on the screen
    for (int n = 1; n <= frames; ++n) {
        while ((event + 1) / hz <= n / 50.0) guest.follower.point_at(at(++event / hz));
        guest.frame();
        if (n > 25) {
            const double x_step = (guest.x - last_x) / 4.0;
            const double y_step = (guest.y - last_y) / 4.0;
            uneven += x_step < std::floor(x_counts) || x_step > std::ceil(x_counts);
            uneven += y_step < std::floor(y_counts) || y_step > std::ceil(y_counts);
            worst = std::max(worst, std::abs(-(guest.x - start.x) * std::sin(angle) +
                                             (guest.y - start.y) * std::cos(angle)));
        }
        last_x = guest.x;
        last_y = guest.y;
    }
    CHECK(uneven == 0);
    CHECK(worst <= 4.0);  // within a count of the hand's line
}

TEST_CASE("A steady hand that stops is run past by no more than a frame of its motion",
          "[pointer][steering]") {
    // The step for the frame in which the hand stops was planned for it going
    // on; from the next frame on, a hand that has not moved is taken to be at
    // rest. Measured: 4 and 12 units at 60 a second, 8 and 16 at 120, for 450
    // and 900 units a second; none at 150.
    const double hz = GENERATE(60.0, 120.0);
    const double speed = GENERATE(150.0, 450.0, 900.0);  // units a second, along x
    INFO(hz << " Hz, " << speed << " units a second");
    Guest guest;
    settle(guest, {200, 512});
    const double stop_at = 1000;
    int event = 0;
    int furthest = 0;
    for (int n = 1; n <= 300; ++n) {
        while ((event + 1) / hz <= n / 50.0) {
            ++event;
            guest.follower.point_at({std::min(200 + speed * event / hz, stop_at), 512});
        }
        guest.frame();
        furthest = std::max(furthest, guest.x);
    }
    CHECK(furthest <= stop_at + speed / 50 + 4);
    CHECK(std::abs(guest.x - stop_at) <= 4);
}

TEST_CASE("A still hand that twitches is followed without passing it and coming back",
          "[pointer][steering]") {
    // One host position a few counts on from a hand at rest is not a speed to
    // run on at: taken for one, the guest's pointer went the twitch twice
    // over and came back, a jiggle the size of the twitch.
    const int counts = GENERATE(1, 2, 4, 8);
    INFO("a twitch of " << counts << " counts");
    Guest guest;
    settle(guest, {400, 400});
    for (int twitch = 1; twitch <= 4; ++twitch) {
        const double target = 400 + twitch * counts * 4.0;
        guest.follower.point_at({target, 400});
        int furthest = guest.x;
        for (int n = 0; n < 15; ++n) {
            guest.frame();
            furthest = std::max(furthest, guest.x);
        }
        CHECK(furthest <= target);
        CHECK(std::abs(guest.x - target) <= 4);
    }
}

TEST_CASE("A long fast move that stops comes to rest without coming back", "[pointer][steering]") {
    // After a long move the host goes on reporting the hand where it stopped,
    // or within a unit of it, as a trackpad does; and software busy drawing,
    // as AMX Art is, misses counts while the pointer moves. Neither is a
    // reason for the guest's pointer to go past the hand and come back.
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
    const double angle = degrees * 3.14159265358979 / 180;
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
    int event = 0;
    const auto report = [&](int n) {
        while ((event + 1) / hz <= n / 50.0) guest.follower.point_at(at(++event / hz));
    };
    for (int n = 1; n <= 40; ++n) {
        report(n);
        guest.frame();
    }
    // The hand stopped in frame 40: from here the guest's pointer may go on
    // towards it, but never away, and is still within three frames.
    int moves = 0;
    int last_move = 0;
    for (int n = 41; n <= 115; ++n) {
        report(n);
        const int x = guest.x, y = guest.y;
        guest.frame();
        if (guest.x == x && guest.y == y) continue;
        const GraphicsPoint stop = at(0.8);
        INFO("frame " << n << ": " << x << "," << y << " to " << guest.x << "," << guest.y);
        CHECK(std::hypot(stop.x - guest.x, stop.y - guest.y) < std::hypot(stop.x - x, stop.y - y));
        ++moves;
        last_move = n - 40;
        UNSCOPED_INFO("move at stop+" << n - 40 << ": " << x << "," << y << " to " << guest.x << ","
                                      << guest.y << " for " << at(n / 50.0).x << "," << at(n / 50.0).y);
    }
    CHECK(moves <= 2);
    CHECK(last_move <= 3);
}

TEST_CASE("A hand drawing a slow circle is followed round it without stalling and cutting across",
          "[pointer][steering]") {
    // A slow hand, a count a frame or less, still moves: a frame with less in
    // it than the last is no stop. Taken for one, the guest's pointer waited
    // for a count and a half and then went straight at the hand, cutting
    // across the curve.
    const double speed = GENERATE(100.0, 200.0, 400.0);  // units a second
    const double hz = GENERATE(60.0, 120.0);
    INFO(speed << " units a second, reports at " << hz << " Hz, jittered by a unit");
    Guest guest;
    const double radius = 160;
    const GraphicsPoint centre{450, 560};
    const double omega = speed / radius;
    const auto at = [&](double t) {
        const int k = static_cast<int>(t * hz + 0.5);
        return GraphicsPoint{centre.x + radius * std::sin(omega * t) + (k * 7 % 3) - 1,
                             centre.y - radius * std::cos(omega * t) + (k * 5 / 3 % 3) - 1};
    };
    settle(guest, at(0));
    const double counts_a_frame = speed / 50 / 4;
    const int frames = static_cast<int>(2 * 3.14159265358979 / omega * 50);
    int event = 0;
    int still = 0;   // frames running with no step
    int stalls = 0;  // two or more of them, then a step of two counts or more
    int cuts = 0;    // one, then a step of two counts or more
    double worst = 0.0;
    for (int n = 1; n <= frames; ++n) {
        while ((event + 1) / hz <= n / 50.0) guest.follower.point_at(at(++event / hz));
        const size_t asked = guest.mouse.requests.size();
        guest.frame();
        int step = 0;
        for (size_t i = asked; i < guest.mouse.requests.size(); ++i) {
            step = std::max({step, std::abs(guest.mouse.requests[i].x),
                             std::abs(guest.mouse.requests[i].y)});
        }
        if (n > 25) {
            if (step >= 2 && counts_a_frame < 1.5) {
                stalls += still >= 2;
                cuts += still == 1;
            }
            worst = std::max(worst, std::abs(std::hypot(guest.x - centre.x, guest.y - centre.y) -
                                             radius));
        }
        still = step == 0 ? still + 1 : 0;
    }
    INFO(stalls << " stalls, " << cuts << " single frames of none then two, " << worst
                << " units from the circle at most");
    // A pointer that truncates its steps short of the hand, behind a hand
    // going a count a frame, now and then finds it just under a count away
    // and waits a frame: 3 and 4 a circle measured at 200 units a second, 5
    // and 7 before, with 1 and 3 stalls; at 100, 9 and 11 stalls before.
    CHECK(stalls == 0);
    CHECK(cuts <= 4);
    CHECK(worst <= 4.0 + std::sqrt(2.0));  // within a count, and the reports' unit either way
}
