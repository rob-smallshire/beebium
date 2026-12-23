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

// A click on a row of the Keyboard mode's labelled keys taps the BBC key it
// names (#288), through the one held-key set: a matrix key down then up,
// Break down then up, the host Shift and Ctrl held at the click the
// machine's, a Ctrl the keyboard already holds left held, and the keys left
// in the display.

#include "app/ConnectionRecovery.hpp"
#include "app/DisplayWidget.hpp"
#include "app/KeyboardSidebar.hpp"
#include "app/MachineSession.hpp"
#include "app/MainWindow.hpp"
#include "app/Sidebar.hpp"
#include "app/SidebarMode.hpp"

#include "FakeBeebiumServer.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QTreeWidget>
#include <qpa/qwindowsysteminterface.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;
using namespace std::chrono_literals;

namespace {

// The X keycode of the left Ctrl key: evdev 29, plus 8.
constexpr quint32 XKB_CONTROL_LEFT = 29 + 8;

struct LiveWindow {
    FakeServer server;
    MainWindow window{QRhiWidget::Api::OpenGL};
    KeyboardSidebar* keys = nullptr;

    LiveWindow() {
        window.show();
        window.connect_to(server.endpoint());
        REQUIRE(wait_until([&] { return window.session().connected(); }));
        REQUIRE(wait_until([&] { return is_live(window.recovery().verdict()); }));
        REQUIRE(wait_until([&] { return window.display().keyboard().attached(); }));
        window.activateWindow();
        REQUIRE(wait_until([&] { return window.isActiveWindow(); }));
        window.sidebar().set_mode(SidebarMode::keyboard);
        keys = window.findChild<KeyboardSidebar*>();
        REQUIRE(keys);
        REQUIRE(wait_until([&] { return keys->keys_live(); }));
        QApplication::processEvents();
        window.display().setFocus();
        REQUIRE(wait_until([&] { return window.display().hasFocus(); }));
    }
    ~LiveWindow() {
        window.set_quitting(true);
        window.close();
    }

    std::vector<std::string> log() {
        std::lock_guard lock(server.keyboard.keys_mutex);
        return server.keyboard.key_log;
    }

    // The log once it holds `count` entries, and nothing more arrives soon after.
    std::vector<std::string> log_of(std::size_t count) {
        REQUIRE(wait_until([&] { return log().size() >= count; }, 2000ms));
        wait_until([] { return false; }, 150ms);
        return log();
    }

    // A click on the row naming `bbc_key`, as the window system delivers it,
    // with `modifiers` held.
    void click_row(const std::string& bbc_key, Qt::KeyboardModifiers modifiers = {}) {
        const auto& rows = keys->reference_rows();
        int index = -1;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].bbc_key == bbc_key) {
                index = static_cast<int>(i);
                break;
            }
        }
        INFO("the labelled key " << bbc_key);
        REQUIRE(index >= 0);
        QTreeWidget* tree = keys->reference();
        QWidget* viewport = tree->viewport();
        const QPoint at = tree->visualItemRect(tree->topLevelItem(index)).center();
        QWindow* handle = window.windowHandle();
        REQUIRE(handle);
        const QPointF local = viewport->mapTo(&window, at);
        const QPointF global = viewport->mapToGlobal(at);
        QWindowSystemInterface::handleMouseEvent(handle, local, global, Qt::LeftButton,
                                                 Qt::LeftButton, QEvent::MouseButtonPress,
                                                 modifiers);
        QWindowSystemInterface::handleMouseEvent(handle, local, global, Qt::NoButton,
                                                 Qt::LeftButton, QEvent::MouseButtonRelease,
                                                 modifiers);
        QWindowSystemInterface::flushWindowSystemEvents();
        QApplication::processEvents();
    }

    void control_key(QEvent::Type type) {
        QKeyEvent event(type, Qt::Key_Control,
                        type == QEvent::KeyPress ? Qt::ControlModifier : Qt::NoModifier,
                        XKB_CONTROL_LEFT, 0, 0);
        QApplication::sendEvent(&window.display(), &event);
    }
};

using Log = std::vector<std::string>;

}  // namespace

TEST_CASE("A click on the Break row is Break down then up, and the keys stay in the display",
          "[keyboard][reference][window]") {
    LiveWindow live;
    live.click_row("Break");
    CHECK(live.log_of(2) == Log{"break down", "break up"});
    CHECK(live.window.display().hasFocus());
}

TEST_CASE("A click on a matrix key's row is that key down then up",
          "[keyboard][reference][window]") {
    LiveWindow live;
    live.click_row("Copy");
    CHECK(live.log_of(2) == Log{"down 0x69", "up 0x69"});
    CHECK(live.window.display().hasFocus());
}

TEST_CASE("A Ctrl-click with no key held wraps Break in the machine's CTRL",
          "[keyboard][reference][window]") {
    LiveWindow live;
    live.click_row("Break", Qt::ControlModifier);
    CHECK(live.log_of(4) == Log{"down 0x01", "break down", "break up", "up 0x01"});
}

TEST_CASE("A Shift-click wraps Break in the machine's SHIFT", "[keyboard][reference][window]") {
    LiveWindow live;
    live.click_row("Break", Qt::ShiftModifier);
    CHECK(live.log_of(4) == Log{"down 0x00", "break down", "break up", "up 0x00"});
}

TEST_CASE("A Ctrl-click while the keyboard holds Ctrl leaves the keyboard's CTRL held",
          "[keyboard][reference][window]") {
    LiveWindow live;
    live.control_key(QEvent::KeyPress);
    REQUIRE(live.log_of(1) == Log{"down 0x01"});
    live.click_row("Break", Qt::ControlModifier);
    // CTRL stays down across the pulse: the click takes up only what it put down.
    CHECK(live.log_of(3) == Log{"down 0x01", "break down", "break up"});
    live.control_key(QEvent::KeyRelease);
    CHECK(live.log_of(4) == Log{"down 0x01", "break down", "break up", "up 0x01"});
    CHECK(live.window.display().hasFocus());
}
