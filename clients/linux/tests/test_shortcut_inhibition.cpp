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

// Holding the desktop's shortcuts back (#377): when an inhibitor is
// requested and destroyed, against a fake compositor. No test touches a
// real one.

#include "app/ShortcutInhibition.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <vector>

using namespace beebium::linux_client;

namespace {

// A compositor that records each inhibitor made and whether it lives, and
// answers when told to.
struct FakeCompositor {
    struct Made {
        InhibitorEvents events;
        bool alive = true;
    };
    std::vector<std::shared_ptr<Made>> made;

    class Inhibitor final : public ShortcutInhibitor {
    public:
        explicit Inhibitor(std::shared_ptr<Made> made) : made_(std::move(made)) {}
        ~Inhibitor() override { made_->alive = false; }

    private:
        std::shared_ptr<Made> made_;
    };

    InhibitorFactory factory() {
        return [this](InhibitorEvents events) -> std::unique_ptr<ShortcutInhibitor> {
            auto record = std::make_shared<Made>();
            record->events = std::move(events);
            made.push_back(record);
            return std::make_unique<Inhibitor>(record);
        };
    }
    int alive() const {
        int count = 0;
        for (const auto& each : made) {
            count += each->alive ? 1 : 0;
        }
        return count;
    }
    void activate() { made.back()->events.active(); }
    void deactivate() { made.back()->events.inactive(); }
};

// Focused, active and live: everything the rule asks but Alt and Meta up.
void ready(ShortcutInhibition& inhibition) {
    inhibition.set_window_active(true);
    inhibition.set_live(true);
    inhibition.set_display_focused(true);
}

}  // namespace

TEST_CASE("An inhibitor is requested only while the display is focused, active and live",
          "[inhibit]") {
    FakeCompositor compositor;
    ShortcutInhibition inhibition(InhibitionState::idle, compositor.factory());
    CHECK(inhibition.state() == InhibitionState::idle);
    inhibition.set_window_active(true);
    inhibition.set_display_focused(true);
    CHECK(compositor.made.empty());  // not live yet
    inhibition.set_live(true);
    REQUIRE(compositor.made.size() == 1);
    CHECK(inhibition.state() == InhibitionState::requested);
    compositor.activate();
    CHECK(inhibition.state() == InhibitionState::active);

    // Each of the three going destroys it, and its return requests again.
    inhibition.set_display_focused(false);
    CHECK(compositor.alive() == 0);
    CHECK(inhibition.state() == InhibitionState::idle);
    inhibition.set_display_focused(true);
    CHECK(compositor.alive() == 1);
    inhibition.set_window_active(false);
    CHECK(compositor.alive() == 0);
    inhibition.set_window_active(true);
    CHECK(compositor.alive() == 1);
    inhibition.set_live(false);
    CHECK(compositor.alive() == 0);
    CHECK(compositor.made.size() == 3);
}

TEST_CASE("Alt or Meta down destroys the inhibitor, and both up asks again", "[inhibit]") {
    FakeCompositor compositor;
    ShortcutInhibition inhibition(InhibitionState::idle, compositor.factory());
    ready(inhibition);
    compositor.activate();
    // Alt+Tab and Meta chords are the desktop's: a BBC Micro has neither key.
    inhibition.set_host_chord_held(true);
    CHECK(compositor.alive() == 0);
    CHECK_FALSE(inhibition.holding());
    inhibition.set_host_chord_held(false);
    CHECK(compositor.alive() == 1);
    CHECK(compositor.made.size() == 2);
    // A chord held as the display gains the focus asks nothing until it goes.
    inhibition.set_display_focused(false);
    inhibition.set_host_chord_held(true);
    inhibition.set_display_focused(true);
    CHECK(compositor.alive() == 0);
    inhibition.set_host_chord_held(false);
    CHECK(compositor.alive() == 1);
}

TEST_CASE("Turned off by the compositor, it is not asked again until the focus is regained",
          "[inhibit]") {
    FakeCompositor compositor;
    ShortcutInhibition inhibition(InhibitionState::idle, compositor.factory());
    ready(inhibition);
    compositor.activate();
    compositor.deactivate();
    CHECK(inhibition.state() == InhibitionState::turned_off);
    CHECK(compositor.alive() == 0);
    // Nothing else that holds asks again: the compositor is not fought.
    inhibition.set_live(false);
    inhibition.set_live(true);
    CHECK(compositor.made.size() == 1);
    CHECK(inhibition.state() == InhibitionState::turned_off);

    SECTION("by the display's focus leaving and returning") {
        inhibition.set_display_focused(false);
        CHECK(inhibition.state() == InhibitionState::turned_off);
        inhibition.set_display_focused(true);
    }
    SECTION("by the window being activated again") {
        inhibition.set_window_active(false);
        inhibition.set_window_active(true);
    }
    SECTION("by Alt or Meta let go after a press") {
        inhibition.set_host_chord_held(true);
        CHECK(compositor.made.size() == 1);
        inhibition.set_host_chord_held(false);
    }
    CHECK(compositor.made.size() == 2);
    CHECK(inhibition.state() == InhibitionState::requested);
}

TEST_CASE("An answer to an inhibitor already destroyed changes nothing", "[inhibit]") {
    FakeCompositor compositor;
    ShortcutInhibition inhibition(InhibitionState::idle, compositor.factory());
    ready(inhibition);
    const auto first = compositor.made.back();
    inhibition.set_host_chord_held(true);
    inhibition.set_host_chord_held(false);
    first->events.inactive();
    CHECK(inhibition.state() == InhibitionState::requested);
    CHECK(compositor.alive() == 1);
    first->events.active();
    CHECK(inhibition.state() == InhibitionState::requested);
}

TEST_CASE("A change of several inputs at once requests or destroys once", "[inhibit]") {
    FakeCompositor compositor;
    ShortcutInhibition inhibition(InhibitionState::idle, compositor.factory());
    // Focus and activation arriving together with Alt still down: nothing.
    inhibition.set_inputs({true, true, true, true});
    CHECK(compositor.made.empty());
    inhibition.set_inputs({true, true, true, false});
    CHECK(compositor.made.size() == 1);
    // Deactivated with the focus gone: destroyed, and nothing made meanwhile.
    inhibition.set_inputs({false, false, true, false});
    CHECK(compositor.alive() == 0);
    CHECK(compositor.made.size() == 1);
}

TEST_CASE("Without the protocol nothing is requested, and the state says why", "[inhibit]") {
    for (const auto unavailable : {InhibitionState::not_wayland, InhibitionState::not_offered}) {
        FakeCompositor compositor;
        ShortcutInhibition inhibition(unavailable, compositor.factory());
        ready(inhibition);
        inhibition.set_host_chord_held(true);
        inhibition.set_host_chord_held(false);
        CHECK(compositor.made.empty());
        CHECK(inhibition.state() == unavailable);
    }
}

TEST_CASE("A window with no surface yet stays idle, and asks when the rule next holds",
          "[inhibit]") {
    bool surface = false;
    FakeCompositor compositor;
    auto make = compositor.factory();
    ShortcutInhibition inhibition(
        InhibitionState::idle,
        [&](InhibitorEvents events) -> std::unique_ptr<ShortcutInhibitor> {
            return surface ? make(std::move(events)) : nullptr;
        });
    ready(inhibition);
    CHECK(inhibition.state() == InhibitionState::idle);
    surface = true;
    inhibition.set_display_focused(false);
    inhibition.set_display_focused(true);
    CHECK(inhibition.state() == InhibitionState::requested);
}

TEST_CASE("Every change of state is told, and each state has its sentence", "[inhibit]") {
    FakeCompositor compositor;
    ShortcutInhibition inhibition(InhibitionState::idle, compositor.factory());
    std::vector<InhibitionState> told;
    inhibition.on_state_changed([&](InhibitionState state) { told.push_back(state); });
    ready(inhibition);
    compositor.activate();
    inhibition.set_host_chord_held(true);
    CHECK(told == std::vector<InhibitionState>{InhibitionState::requested,
                                               InhibitionState::active, InhibitionState::idle});
    for (const auto state :
         {InhibitionState::not_wayland, InhibitionState::not_offered, InhibitionState::idle,
          InhibitionState::requested, InhibitionState::active, InhibitionState::turned_off}) {
        CHECK_FALSE(inhibition_sentence(state).empty());
    }
}
