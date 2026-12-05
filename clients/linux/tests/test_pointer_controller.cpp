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

// The host's mouse over the display as the machine's pointing device gets it,
// and when the host cursor hides (client specification 15).

#include "app/DisplayCursor.hpp"
#include "app/PointerController.hpp"

#include "FakeHostPointer.hpp"
#include "ScriptedPointerService.hpp"
#include "SelectionFakes.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;
using Catch::Approx;

namespace {

struct Rig {
    HostPointerLog log;
    DisplayCursor cursor;
    ScreenPresentation presentation = filling();
    std::vector<beebium::PointerEvent> events;
    PointerController controller{
        cursor, [this] { return PictureMapping(filling_content(), presentation); }};

    Rig() {
        cursor.set_host_pointer(log.host_pointer());
        attach();
    }
    void attach() {
        controller.attach({amx_mouse()}, [this](const auto& event) { events.push_back(event); });
    }
    void over(double u, double v, HostButtons buttons = 0, bool clients = false) {
        controller.handle({ViewPoint{u * presentation.width, v * presentation.height}, buttons,
                           clients});
    }
    std::vector<bool> pressed() const {
        std::vector<bool> states;
        for (const auto& button : events.back().buttons()) {
            states.push_back(button.pressed());
        }
        return states;
    }
};

}  // namespace

TEST_CASE("A point on the display is sent in frame pixels, whatever the window's size",
          "[pointer][controller]") {
    Rig rig;
    rig.over(0.25, 0.5);
    REQUIRE(rig.events.back().has_position());
    CHECK(rig.events.back().position().x() == Approx(160));
    CHECK(rig.events.back().position().y() == Approx(128));
    rig.presentation = filling(625, 500);
    rig.over(0.75, 0.25);
    CHECK(rig.events.back().position().x() == Approx(480));
    CHECK(rig.events.back().position().y() == Approx(64));
}

TEST_CASE("Every event names the device, with a rising sequence and every button",
          "[pointer][controller]") {
    Rig rig;
    rig.over(0.5, 0.5);
    CHECK(rig.pressed() == std::vector<bool>{false, false, false});
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT);
    CHECK(rig.pressed() == std::vector<bool>{true, false, false});
    rig.over(0.5, 0.5, HOST_BUTTON_MIDDLE);
    CHECK(rig.pressed() == std::vector<bool>{false, true, false});
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT | HOST_BUTTON_RIGHT);
    CHECK(rig.pressed() == std::vector<bool>{true, false, true});
    rig.controller.handle({});
    REQUIRE(rig.events.size() == 5);
    for (std::size_t i = 0; i < rig.events.size(); ++i) {
        CHECK(rig.events[i].pointer_id() == "amx-mouse");
        CHECK(rig.events[i].sequence() == i + 1);
        CHECK(rig.events[i].buttons(0).id() == "execute");
    }
    // A new connection's streams start afresh.
    rig.attach();
    rig.over(0.5, 0.5);
    CHECK(rig.events.back().sequence() == 1);
}

TEST_CASE("Off the picture, or the widget, the pointer has left the display, said once",
          "[pointer][controller]") {
    Rig rig;
    rig.presentation = filling(1250, 2000);  // boxed above and below
    rig.over(0.5, 0.5);
    CHECK(rig.events.back().has_position());
    rig.over(0.5, 0.05);
    CHECK(rig.events.back().left_display());
    rig.over(0.5, 0.06);
    rig.controller.handle({});
    CHECK(rig.events.size() == 2);
    // A button changing out there is news.
    rig.over(0.5, 0.05, HOST_BUTTON_LEFT);
    CHECK(rig.events.size() == 3);
    rig.over(0.5, 0.5);
    CHECK(rig.events.back().has_position());
}

TEST_CASE("A gesture of the client's sends nothing until its buttons are up",
          "[pointer][controller]") {
    Rig rig;
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT, true);
    rig.over(0.6, 0.5, HOST_BUTTON_LEFT);
    rig.over(0.6, 0.5, 0);
    CHECK(rig.events.empty());
    rig.over(0.6, 0.5);
    CHECK(rig.events.size() == 1);
}

TEST_CASE("A button the machine had down is let go when the client takes the mouse",
          "[pointer][controller]") {
    Rig rig;
    rig.over(0.5, 0.5, HOST_BUTTON_RIGHT);
    rig.over(0.5, 0.5, HOST_BUTTON_RIGHT | HOST_BUTTON_LEFT, true);
    CHECK(rig.events.size() == 2);
    CHECK(rig.pressed() == std::vector<bool>{false, false, false});
}

TEST_CASE("While the server is silent the mouse is held back, and then goes on",
          "[pointer][controller]") {
    Rig rig;
    rig.controller.on_status(following());
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT);
    REQUIRE_FALSE(rig.log.shown());
    rig.controller.set_live(false);
    CHECK(rig.log.shown());
    // The button is let go, for when the server hears of it.
    REQUIRE(rig.events.size() == 2);
    CHECK(rig.events.back().left_display());
    CHECK(rig.pressed() == std::vector<bool>{false, false, false});
    rig.over(0.6, 0.5);
    CHECK(rig.events.size() == 2);
    CHECK(rig.log.shown());
    rig.controller.set_live(true);
    rig.over(0.6, 0.5);
    CHECK(rig.events.size() == 3);
    CHECK_FALSE(rig.log.shown());
}

TEST_CASE("With no pointing device nothing is sent and nothing hides", "[pointer][controller]") {
    Rig rig;
    rig.controller.detach();
    rig.controller.on_status(following());
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT);
    CHECK(rig.events.empty());
    CHECK(rig.log.hidden.empty());
}

TEST_CASE("Shown When Apart hides the host cursor only over the display, the guest's pointer "
          "under it",
          "[pointer][cursor]") {
    for (const bool over : {false, true}) {
        for (const auto observer : {beebium::POINTER_OBSERVER_NONE, beebium::POINTER_OBSERVER_MEMORY,
                                    beebium::POINTER_OBSERVER_SPRITE}) {
            for (const bool converged : {false, true}) {
                for (const bool constrained : {false, true}) {
                    const bool apart = observer == beebium::POINTER_OBSERVER_NONE || !converged ||
                                       constrained;
                    CHECK(hides_host_pointer(over, observer, converged, constrained,
                                             HostPointerState::shown_when_apart) ==
                          (over && !apart));
                    // The other two states never look at the server's flags.
                    CHECK(hides_host_pointer(over, observer, converged, constrained,
                                             HostPointerState::hidden) == over);
                    CHECK_FALSE(hides_host_pointer(over, observer, converged, constrained,
                                                   HostPointerState::shown));
                }
            }
        }
    }
}

TEST_CASE("The host cursor follows the status, the place and the state, asked only for changes",
          "[pointer][cursor]") {
    Rig rig;
    rig.controller.on_status(following());
    CHECK(rig.log.hidden.empty());  // not over the display yet
    rig.over(0.5, 0.5);
    rig.over(0.6, 0.5);
    rig.controller.on_status(following());
    CHECK(rig.log.hidden == std::vector<bool>{true});
    rig.controller.on_status(following(true));
    CHECK(rig.log.hidden == std::vector<bool>{true, false});
    rig.controller.on_status(following());
    rig.controller.set_state(HostPointerState::shown);
    CHECK(rig.log.hidden == std::vector<bool>{true, false, true, false});
    rig.controller.set_state(HostPointerState::shown_when_apart);
    rig.controller.handle({});
    CHECK(rig.log.hidden == std::vector<bool>{true, false, true, false, true, false});
}

TEST_CASE("Hidden hides the host cursor over the display, apart or not", "[pointer][cursor]") {
    Rig rig;
    rig.controller.set_state(HostPointerState::hidden);
    CHECK(rig.log.hidden.empty());  // not over the display yet
    rig.over(0.5, 0.5);
    CHECK(rig.log.hidden == std::vector<bool>{true});
    rig.controller.on_status(following(true));  // constrained: apart
    rig.controller.on_status(following());
    CHECK(rig.log.hidden == std::vector<bool>{true});
    rig.controller.handle({});  // off the display
    CHECK(rig.log.hidden == std::vector<bool>{true, false});
    rig.over(0.5, 0.5);
    rig.controller.set_state(HostPointerState::shown_when_apart);
    rig.controller.on_status(following(true));
    CHECK(rig.log.hidden == std::vector<bool>{true, false, true, false});
    // A selection is the client's, and shows the cursor in every state.
    rig.controller.set_state(HostPointerState::hidden);
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT, true);
    CHECK(rig.log.shown());
    rig.over(0.5, 0.5);  // the release ends the client's gesture
    // A silent server holds the mouse back, and the cursor shows.
    rig.over(0.5, 0.5);
    REQUIRE_FALSE(rig.log.shown());
    rig.controller.set_live(false);
    CHECK(rig.log.shown());
    // And nothing hides without a device.
    rig.controller.set_live(true);
    rig.over(0.5, 0.5);
    REQUIRE_FALSE(rig.log.shown());
    rig.controller.detach();
    CHECK(rig.log.shown());
    rig.over(0.5, 0.5);
    CHECK(rig.log.shown());
}

TEST_CASE("A selection shows the host cursor, the machine's picture being held still",
          "[pointer][cursor]") {
    Rig rig;
    rig.controller.on_status(following());
    rig.over(0.5, 0.5);
    REQUIRE_FALSE(rig.log.shown());
    rig.over(0.5, 0.5, HOST_BUTTON_LEFT, true);
    CHECK(rig.log.shown());
}

TEST_CASE("Losing the stream or the connection shows the host cursor", "[pointer][cursor]") {
    Rig rig;
    rig.controller.on_status(following());
    rig.over(0.5, 0.5);
    REQUIRE_FALSE(rig.log.shown());
    SECTION("the stream") { rig.controller.ended("amx-mouse"); }
    SECTION("the connection") { rig.controller.detach(); }
    CHECK(rig.log.shown());
}

TEST_CASE("The cursor shows only when neither the guest nor a resting mouse hides it",
          "[pointer][cursor]") {
    Rig rig;
    rig.controller.on_status(following());
    rig.over(0.5, 0.5);
    rig.cursor.hide_for_rest(true);
    rig.cursor.hide_for_rest(false);
    CHECK(rig.log.hidden == std::vector<bool>{true});
    rig.cursor.hide_for_rest(true);
    rig.controller.handle({});
    CHECK(rig.log.hidden == std::vector<bool>{true});
    rig.cursor.hide_for_rest(false);
    CHECK(rig.log.hidden == std::vector<bool>{true, false});
}

TEST_CASE("The button legend names the device's buttons, left to right, with the host's gestures",
          "[pointer][legend]") {
    CHECK(pointer_button_legend(amx_mouse()) ==
          QStringLiteral("Execute: click. Move: middle button. Cancel: right-click"));
    beebium::PointerDescription ball;
    ball.set_pointer_id("marconi-rb2-trackerball");
    for (const char* name : {"Left", "Centre", "Right"}) {
        ball.add_buttons()->set_display_name(name);
    }
    CHECK(pointer_button_legend(ball) ==
          QStringLiteral("Left: click. Centre: middle button. Right: right-click"));
    // A fourth button has no gesture here, so it is not offered.
    ball.add_buttons()->set_display_name("Fourth");
    CHECK(pointer_button_legend(ball) ==
          QStringLiteral("Left: click. Centre: middle button. Right: right-click"));
    beebium::PointerDescription one;
    one.add_buttons()->set_display_name("Fire");
    CHECK(pointer_button_legend(one) == QStringLiteral("Fire: click"));
    CHECK(pointer_button_legend(beebium::PointerDescription()).isEmpty());
}
