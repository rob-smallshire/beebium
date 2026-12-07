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

// A machine window's mouse against an in-process server (client
// specification 15): what reaches the machine's pointing device, and the
// host cursor, which here is a fake. Mouse events are sent to the widget,
// never made by moving a cursor.

#include "app/ClientSettings.hpp"
#include "app/DisplayWidget.hpp"
#include "app/ImmersiveExit.hpp"
#include "app/MachineSession.hpp"
#include "app/MainWindow.hpp"
#include "app/PeripheralsSidebar.hpp"

#include "FakeBeebiumServer.hpp"
#include "FakeHostPointer.hpp"

#include <QAction>
#include <QActionGroup>
#include <QEnterEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <memory>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

DecodedFrame picture() {
    DecodedFrame frame;
    frame.width = 640;
    frame.height = 256;
    frame.display_width = 640;
    frame.display_height = 256;
    frame.regions = {{0, 256, 640}};
    frame.pixels.assign(std::size_t{640} * 256 * 4, '\x10');
    return frame;
}

struct PointerWindow {
    HostPointerLog log;
    FakeServer server;
    QTemporaryDir directory;
    ClientSettings settings{directory.filePath(QStringLiteral("Beebium.conf"))};
    std::unique_ptr<MainWindow> window;

    explicit PointerWindow(bool mouse = true) {
        if (mouse) {
            server.pointers.pointers = {amx_mouse()};
            std::lock_guard lock(server.peripherals.mutex);
            auto* user_port = server.peripherals.listing.add_attachment_points();
            user_port->set_id("user-port");
            user_port->set_display_name("User Port");
            auto* device = server.peripherals.listing.add_extensions();
            device->set_id("amx-mouse");
            device->set_label("AMX Mouse");
            device->add_attaches_to("user-port");
            auto* attachment = device->add_attachments();
            attachment->set_point("user-port");
        }
        window = std::make_unique<MainWindow>(QRhiWidget::Api::OpenGL, nullptr, &settings);
        window->setAttribute(Qt::WA_DeleteOnClose, false);
        window->set_host_pointer(log.host_pointer());
        window->show();
        window->connect_to(server.endpoint());
        REQUIRE(wait_until([&] { return window->session().connected(); }));
        display().show_still(picture());
        REQUIRE(wait_until([&] { return display().live_content().has_value(); }));
        if (mouse) {
            REQUIRE(wait_until([&] { return display().takes_mouse(); }));
        } else {
            REQUIRE(wait_until([&] { return server.pointers.listings == 1; }));
        }
    }
    DisplayWidget& display() { return window->display(); }

    void mouse(QEvent::Type type, Qt::MouseButton button = Qt::NoButton,
               Qt::MouseButtons buttons = Qt::NoButton,
               Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        const QPointF centre(display().width() / 2.0, display().height() / 2.0);
        QMouseEvent event(type, centre, display().mapToGlobal(centre), button, buttons, modifiers);
        QCoreApplication::sendEvent(&display(), &event);
    }
    void drag(Qt::KeyboardModifiers modifiers) {
        mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseMove, Qt::NoButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton, modifiers);
    }
    // Ends the stream, so every event sent has been received.
    std::vector<beebium::PointerEvent> received() {
        window->session().disconnect_from_server();
        return server.pointers.received();
    }
    void hide_cursor() {
        mouse(QEvent::MouseMove);
        server.pointers.push(following());
        REQUIRE(wait_until([&] { return !log.shown(); }));
    }
    static QMenu* host_pointer_menu(MainWindow& of) {
        for (QAction* menu : of.menuBar()->actions()) {
            if (menu->text() == QStringLiteral("&View")) {
                for (QAction* action : menu->menu()->actions()) {
                    if (action->menu() && action->text().remove(QLatin1Char('&')) ==
                                              QStringLiteral("Host Pointer")) {
                        return action->menu();
                    }
                }
            }
        }
        return nullptr;
    }
    static QAction* host_pointer_state(MainWindow& of, const QString& text) {
        QMenu* menu = host_pointer_menu(of);
        for (QAction* action : menu ? menu->actions() : QList<QAction*>()) {
            if (action->text().remove(QLatin1Char('&')) == text) {
                return action;
            }
        }
        return nullptr;
    }
};

}  // namespace

TEST_CASE("A plain drag is the machine's", "[pointer][window]") {
    PointerWindow live;
    live.mouse(QEvent::MouseMove);
    SECTION("plain") { live.drag(Qt::NoModifier); }
    SECTION("Shift") { live.drag(Qt::ShiftModifier); }
    SECTION("Ctrl") { live.drag(Qt::ControlModifier); }
    const auto events = live.received();
    REQUIRE(events.size() == 4);
    CHECK(events[0].has_position());
    CHECK_FALSE(events[0].buttons(0).pressed());
    CHECK(events[1].buttons(0).pressed());
    CHECK(events[2].buttons(0).pressed());
    CHECK_FALSE(events[3].buttons(0).pressed());
    CHECK(live.server.pointers.streams_finished == 1);
}

TEST_CASE("An Alt or Meta drag is the selection's, and so is the click that ends it",
          "[pointer][window][selection]") {
    PointerWindow live;
    SECTION("Alt") { live.drag(Qt::AltModifier); }
    SECTION("Meta") { live.drag(Qt::MetaModifier); }
    REQUIRE(live.display().frozen());
    live.mouse(QEvent::MouseMove);  // the picture is held still
    live.drag(Qt::NoModifier);
    CHECK_FALSE(live.display().frozen());
    CHECK(live.received().empty());
}

TEST_CASE("An Alt press that starts no selection is not the machine's either",
          "[pointer][window]") {
    PointerWindow live;
    live.mouse(QEvent::MouseButtonPress, Qt::RightButton, Qt::RightButton, Qt::AltModifier);
    live.mouse(QEvent::MouseMove, Qt::NoButton, Qt::RightButton);
    live.mouse(QEvent::MouseButtonRelease, Qt::RightButton);
    CHECK(live.received().empty());
}

TEST_CASE("Leaving the display is told, and shows the host cursor", "[pointer][window]") {
    PointerWindow live;
    live.hide_cursor();
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(&live.display(), &leave);
    CHECK(live.log.shown());
    const auto events = live.received();
    REQUIRE(events.size() == 2);
    CHECK(events[1].left_display());
}

TEST_CASE("The immersive exit bar is off the display", "[pointer][window][immersive]") {
    PointerWindow live;
    live.hide_cursor();
    auto* bar = live.window->findChild<ImmersiveExit*>();
    REQUIRE(bar);
    QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), QPointF(5, 5));
    QCoreApplication::sendEvent(bar, &enter);
    CHECK(live.log.shown());
}

TEST_CASE("Disconnecting or closing shows the host cursor and ends the stream",
          "[pointer][window]") {
    PointerWindow live;
    live.hide_cursor();
    SECTION("disconnecting") { live.window->session().disconnect_from_server(); }
    SECTION("closing") { live.window.reset(); }
    CHECK(live.log.shown());
    CHECK(live.server.pointers.streams_finished == 1);
}

TEST_CASE("A server heard from again has the mouse again, on the same connection",
          "[pointer][window]") {
    PointerWindow live;
    live.hide_cursor();
    beebium::ServerStatusEvent heartbeat;
    heartbeat.set_status(beebium::SERVER_STATUS_READY);
    live.server.system.push(heartbeat);
    wait_until([] { return false; }, 100ms);  // the watchdog runs from the first
    live.window->session().tick_liveness(LivenessTracker::Clock::now() + 3s);
    REQUIRE(live.window->session().liveness() == Liveness::unreachable);
    CHECK(live.log.shown());
    live.mouse(QEvent::MouseMove);
    CHECK(live.log.shown());

    live.server.system.push(heartbeat);
    REQUIRE(wait_until([&] { return live.window->session().liveness() == Liveness::active; }));
    live.mouse(QEvent::MouseMove);
    CHECK_FALSE(live.log.shown());
    CHECK(live.received().size() == 2);
}

TEST_CASE("View > Host Pointer holds three exclusive states, Shown When Apart checked",
          "[pointer][window]") {
    PointerWindow live;
    QMenu* menu = live.host_pointer_menu(*live.window);
    REQUIRE(menu);
    QStringList texts;
    for (QAction* action : menu->actions()) {
        texts << action->text().remove(QLatin1Char('&'));
        CHECK(action->isCheckable());
        CHECK(action->shortcut().isEmpty());
        REQUIRE(action->actionGroup());
        CHECK(action->actionGroup()->isExclusive());
    }
    CHECK(texts == QStringList{QStringLiteral("Hidden"), QStringLiteral("Shown When Apart"),
                               QStringLiteral("Shown")});
    CHECK(live.host_pointer_state(*live.window, QStringLiteral("Shown When Apart"))->isChecked());
}

TEST_CASE("Shown wins over the status, Hidden hides apart, and the state is kept",
          "[pointer][window]") {
    PointerWindow live;
    live.hide_cursor();
    QAction* shown = live.host_pointer_state(*live.window, QStringLiteral("Shown"));
    QAction* hidden = live.host_pointer_state(*live.window, QStringLiteral("Hidden"));
    REQUIRE(shown);
    REQUIRE(hidden);
    shown->trigger();
    CHECK(live.log.shown());
    CHECK(live.settings.host_pointer_state() == HostPointerState::shown);
    // Apart: the guest's pointer held back.
    live.host_pointer_state(*live.window, QStringLiteral("Shown When Apart"))->trigger();
    CHECK_FALSE(live.log.shown());
    live.server.pointers.push(following(true));
    REQUIRE(wait_until([&] { return live.log.shown(); }));
    hidden->trigger();
    CHECK_FALSE(live.log.shown());
    CHECK(live.settings.host_pointer_state() == HostPointerState::hidden);
    // The next window opens with it.
    MainWindow another(QRhiWidget::Api::OpenGL, nullptr, &live.settings);
    CHECK(live.host_pointer_state(another, QStringLiteral("Hidden"))->isChecked());
    CHECK_FALSE(
        live.host_pointer_state(another, QStringLiteral("Shown When Apart"))->isChecked());
}

namespace {

bool shows_legend(MainWindow& window) {
    auto* mode = window.findChild<PeripheralsSidebar*>();
    REQUIRE(mode);
    for (QLabel* label : mode->findChildren<QLabel*>()) {
        if (label->text() == QStringLiteral("Execute: click. Move: middle button. Cancel: right-click") &&
            label->isVisibleTo(mode)) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("The Peripherals entry carries the button legend while the device is the window's",
          "[pointer][window]") {
    PointerWindow live;
    REQUIRE(wait_until([&] { return shows_legend(*live.window); }));
    live.window->session().disconnect_from_server();
    CHECK(wait_until([&] { return !shows_legend(*live.window); }));
}

TEST_CASE("Without a pointing device there is no button legend", "[pointer][window]") {
    PointerWindow live(false);
    CHECK_FALSE(shows_legend(*live.window));
}

TEST_CASE("With no pointing device the display leaves the mouse alone", "[pointer][window]") {
    PointerWindow live(false);
    live.mouse(QEvent::MouseMove);
    live.drag(Qt::NoModifier);
    CHECK_FALSE(live.display().takes_mouse());
    CHECK(live.log.hidden.empty());
    CHECK(live.received().empty());
    CHECK(live.server.pointers.streams_finished == 0);
}
