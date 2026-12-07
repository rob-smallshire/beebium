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

// Screen text selection in a machine window (client specification 6.5):
// a chord drag over the picture freezes it and holds the screen, the
// held still stands in for the stream, and Escape or a new connection
// let it go.

#include "app/ClientSettings.hpp"
#include "app/DisplayWidget.hpp"
#include "app/MachineSession.hpp"
#include "app/MainWindow.hpp"

#include "FakeBeebiumServer.hpp"
#include "FakeHostPointer.hpp"
#include "WaitUntil.hpp"

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

DecodedFrame picture(std::uint32_t width) {
    DecodedFrame frame;
    frame.width = width;
    frame.height = 256;
    frame.display_width = 640;
    frame.display_height = 256;
    frame.regions = {{0, 256, width}};
    frame.pixels.assign(std::size_t{width} * 256 * 4, '\x10');
    return frame;
}

void send_mouse(QWidget* widget, QEvent::Type type, QPointF point, Qt::KeyboardModifiers modifiers) {
    const Qt::MouseButtons buttons =
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(Qt::LeftButton);
    QMouseEvent event(type, point, widget->mapToGlobal(point), Qt::LeftButton, buttons, modifiers);
    QCoreApplication::sendEvent(widget, &event);
}

QMenu* edit_menu(MainWindow& window) {
    for (QAction* action : window.menuBar()->actions()) {
        if (action->text().remove(QLatin1Char('&')) == QStringLiteral("Edit")) {
            return action->menu();
        }
    }
    return nullptr;
}

QStringList titles(const QMenu* menu) {
    QStringList out;
    for (const QAction* action : menu->actions()) {
        // The title alone: a shortcut shown as written follows a tab.
        out << (action->isSeparator() ? QStringLiteral("-")
                                      : action->text().section(QLatin1Char('\t'), 0, 0).remove(
                                            QLatin1Char('&')));
    }
    return out;
}

void script_text(FakeServer& server, const char* text) {
    std::lock_guard lock(server.video.screen_mutex);
    server.video.reading.set_supported(true);
    server.video.reading.set_text(text);
}

void connect_window(MainWindow& window, FakeServer& server) {
    window.show();
    window.connect_to(server.endpoint());
    REQUIRE(wait_until([&] { return window.session().connected(); }));
}

}  // namespace

TEST_CASE("A frozen display shows a still in place of the stream until it resumes",
          "[selection][window]") {
    MainWindow window(QRhiWidget::Api::OpenGL);
    DisplayWidget& display = window.display();
    CHECK_FALSE(display.live_content());
    display.freeze();
    CHECK(display.frozen());
    display.show_still(picture(320));
    REQUIRE(display.live_content());
    CHECK(display.live_content()->width == 320);
    display.resume();
    CHECK_FALSE(display.frozen());
}

TEST_CASE("An Alt drag with no picture yet starts no selection", "[selection][window]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    connect_window(window, server);
    DisplayWidget& display = window.display();
    const QPointF centre(display.width() / 2.0, display.height() / 2.0);
    send_mouse(&display, QEvent::MouseButtonPress, centre, Qt::AltModifier);
    CHECK_FALSE(display.frozen());
    CHECK(server.video.holds == 0);
}

TEST_CASE("An Alt drag holds the screen; Escape releases it and the stream resumes",
          "[selection][window]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    connect_window(window, server);
    DisplayWidget& display = window.display();
    display.show_still(picture(640));
    const QPointF centre(display.width() / 2.0, display.height() / 2.0);
    send_mouse(&display, QEvent::MouseButtonPress, centre, Qt::AltModifier);
    CHECK(display.frozen());
    auto* overlay = display.findChild<QWidget*>(QStringLiteral("selectionOverlay"));
    REQUIRE(overlay);
    CHECK(overlay->isVisible());
    CHECK(overlay->testAttribute(Qt::WA_TransparentForMouseEvents));
    CHECK(overlay->geometry() == display.rect());
    REQUIRE(wait_until([&] { return server.video.holds == 1; }));
    send_mouse(&display, QEvent::MouseMove, centre + QPointF(40, 20),
               Qt::AltModifier);
    send_mouse(&display, QEvent::MouseButtonRelease, centre + QPointF(40, 20),
               Qt::AltModifier);
    // Still frozen once the button is up: the selection stays.
    CHECK(display.frozen());
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier, 1 + 8, 0, 0);
    QCoreApplication::sendEvent(&display, &escape);
    CHECK_FALSE(display.frozen());
    CHECK_FALSE(overlay->isVisible());
    REQUIRE(wait_until([&] {
        std::lock_guard lock(server.video.screen_mutex);
        return server.video.released == std::vector<std::uint64_t>{42};
    }));
}

TEST_CASE("Connecting afresh ends a selection", "[selection][window]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    connect_window(window, server);
    DisplayWidget& display = window.display();
    display.show_still(picture(640));
    const QPointF centre(display.width() / 2.0, display.height() / 2.0);
    send_mouse(&display, QEvent::MouseButtonPress, centre, Qt::AltModifier);
    REQUIRE(display.frozen());
    window.connect_to(server.endpoint());
    CHECK_FALSE(display.frozen());
}

TEST_CASE("The copies sit directly beneath Paste, then the Mode 7 choice",
          "[selection][window][menu]") {
    MainWindow window(QRhiWidget::Api::OpenGL);
    QMenu* edit = edit_menu(window);
    REQUIRE(edit);
    const QStringList items = titles(edit);
    REQUIRE(items.size() >= 7);
    CHECK(items.mid(0, 7) == QStringList({QStringLiteral("Paste"), QStringLiteral("Copy"),
                                          QStringLiteral("Copy as Columns"),
                                          QStringLiteral("Copy Text from Graphics"),
                                          QStringLiteral("Select Screen Text"), QStringLiteral("-"),
                                          QStringLiteral("Mode 7 Copies As")}));
    const auto* copy = window.findChild<QAction*>(QStringLiteral("copy"));
    const auto* columns = window.findChild<QAction*>(QStringLiteral("copyAsColumns"));
    const auto* graphics = window.findChild<QAction*>(QStringLiteral("copyTextFromGraphics"));
    REQUIRE(copy);
    REQUIRE(columns);
    REQUIRE(graphics);
    CHECK(copy->shortcuts() == QList<QKeySequence>{QKeySequence(QStringLiteral("Alt+C")),
                                                   QKeySequence(QStringLiteral("Meta+C"))});
    CHECK(columns->shortcuts() == QList<QKeySequence>{QKeySequence(QStringLiteral("Alt+Meta+C"))});
    CHECK(graphics->shortcuts() ==
          QList<QKeySequence>{QKeySequence(QStringLiteral("Alt+Shift+C")),
                              QKeySequence(QStringLiteral("Meta+Shift+C"))});
    // Labels only.
    for (const QAction* action : {copy, columns, graphics}) {
        CHECK(action->statusTip().isEmpty());
        CHECK(action->whatsThis().isEmpty());
    }
    // Nothing to copy from until connected.
    CHECK_FALSE(copy->isEnabled());
    const auto* mode7 = edit->findChild<QMenu*>(QStringLiteral("mode7CopiesAs"));
    REQUIRE(mode7);
    CHECK(titles(mode7) ==
          QStringList({QStringLiteral("Character Codes"), QStringLiteral("Displayed Characters")}));
    CHECK(mode7->actions().at(0)->isChecked());
}

TEST_CASE("Copy with no selection puts the whole screen on the clipboard",
          "[selection][window][copy]") {
    FakeServer server;
    script_text(server, "BBC Computer 32K");
    MainWindow window(QRhiWidget::Api::OpenGL);
    connect_window(window, server);
    auto* copy = window.findChild<QAction*>(QStringLiteral("copy"));
    REQUIRE(copy);
    REQUIRE(wait_until([&] { return copy->isEnabled(); }));
    QGuiApplication::clipboard()->clear();
    copy->trigger();
    REQUIRE(wait_until([] {
        return QGuiApplication::clipboard()->text() == QStringLiteral("BBC Computer 32K");
    }));
    std::lock_guard lock(server.video.screen_mutex);
    REQUIRE(server.video.text_requests.size() == 1);
    CHECK_FALSE(server.video.text_requests[0].has_region());
    CHECK(server.video.text_requests[0].search() == beebium::SCREEN_TEXT_SEARCH_ALIGNED);
    CHECK(server.video.text_requests[0].characters() == beebium::SCREEN_TEXT_CHARACTERS_CODES);
}

TEST_CASE("The Mode 7 choice is kept, shared by windows, and read at each copy",
          "[selection][window][mode7]") {
    QTemporaryDir directory;
    ClientSettings settings(directory.filePath(QStringLiteral("Beebium.conf")));
    FakeServer server;
    script_text(server, "10 PRINT");
    MainWindow window(QRhiWidget::Api::OpenGL, nullptr, &settings);
    MainWindow other(QRhiWidget::Api::OpenGL, nullptr, &settings);
    connect_window(window, server);
    auto* mode7 = edit_menu(window)->findChild<QMenu*>(QStringLiteral("mode7CopiesAs"));
    REQUIRE(mode7);
    mode7->actions().at(1)->trigger();
    CHECK(settings.mode7_characters() == Mode7Characters::displayed);
    // The other window's menu shows it as it opens.
    QMenu* other_edit = edit_menu(other);
    Q_EMIT other_edit->aboutToShow();
    CHECK(other_edit->findChild<QMenu*>(QStringLiteral("mode7CopiesAs"))->actions().at(1)->isChecked());

    auto* graphics = window.findChild<QAction*>(QStringLiteral("copyTextFromGraphics"));
    REQUIRE(wait_until([&] { return graphics->isEnabled(); }));
    graphics->trigger();
    REQUIRE(wait_until([&] {
        std::lock_guard lock(server.video.screen_mutex);
        return !server.video.text_requests.empty();
    }));
    {
        std::lock_guard lock(server.video.screen_mutex);
        CHECK(server.video.text_requests.back().characters() ==
              beebium::SCREEN_TEXT_CHARACTERS_DISPLAYED);
        CHECK(server.video.text_requests.back().search() == beebium::SCREEN_TEXT_SEARCH_ANYWHERE);
    }
    // Changed back from elsewhere: the next copy follows at once.
    settings.set_mode7_characters(Mode7Characters::codes);
    graphics->trigger();
    REQUIRE(wait_until([&] {
        std::lock_guard lock(server.video.screen_mutex);
        return server.video.text_requests.size() == 2;
    }));
    std::lock_guard lock(server.video.screen_mutex);
    CHECK(server.video.text_requests.back().characters() == beebium::SCREEN_TEXT_CHARACTERS_CODES);
}

// --- Edit > Select Screen Text (#343) -------------------------------------------------

namespace {

void send_key(QWidget* widget, QEvent::Type type, int key, quint32 scan_code, const QString& text = {}) {
    QKeyEvent event(type, key, Qt::NoModifier, scan_code, 0, 0, text);
    QCoreApplication::sendEvent(widget, &event);
}

}  // namespace

TEST_CASE("Select Screen Text: a plain drag selects, no key reaches the machine, a copy leaves it "
          "on and Escape ends it",
          "[selection][window][mode]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    HostPointerLog cursor;
    window.set_host_pointer(cursor.host_pointer());
    connect_window(window, server);
    REQUIRE(wait_until([&] { return window.display().keyboard().attached(); }));
    DisplayWidget& display = window.display();
    auto* mode = window.findChild<QAction*>(QStringLiteral("selectScreenText"));
    REQUIRE(mode);
    CHECK(mode->isCheckable());
    CHECK_FALSE(mode->isChecked());
    REQUIRE(wait_until([&] { return mode->isEnabled(); }));
    auto* label = window.findChild<QLabel*>(QStringLiteral("selectingScreenText"));
    REQUIRE(label);
    CHECK_FALSE(label->isVisibleTo(&window));

    mode->trigger();
    CHECK(mode->isChecked());
    CHECK(label->isVisibleTo(&window));
    REQUIRE_FALSE(cursor.text.empty());
    CHECK(cursor.text.back());

    display.show_still(picture(640));
    const QPointF centre(display.width() / 2.0, display.height() / 2.0);
    send_mouse(&display, QEvent::MouseButtonPress, centre, Qt::NoModifier);
    CHECK(display.frozen());
    REQUIRE(wait_until([&] { return server.video.holds == 1; }));
    send_mouse(&display, QEvent::MouseMove, centre + QPointF(40, 20), Qt::NoModifier);
    send_mouse(&display, QEvent::MouseButtonRelease, centre + QPointF(40, 20), Qt::NoModifier);
    CHECK(display.frozen());

    // A key typed in the mode is nobody's.
    send_key(&display, QEvent::KeyPress, Qt::Key_H, 35 + 8, QStringLiteral("h"));
    send_key(&display, QEvent::KeyRelease, Qt::Key_H, 35 + 8, QStringLiteral("h"));
    wait_until([] { return false; }, 150ms);
    {
        std::lock_guard lock(server.keyboard.keys_mutex);
        CHECK(server.keyboard.keys_down.empty());
    }

    // A copy leaves it on, for the next piece.
    window.findChild<QAction*>(QStringLiteral("copy"))->trigger();
    CHECK(mode->isChecked());

    send_key(&display, QEvent::KeyPress, Qt::Key_Escape, 1 + 8);
    CHECK_FALSE(mode->isChecked());
    CHECK_FALSE(display.frozen());
    CHECK_FALSE(label->isVisibleTo(&window));
    CHECK_FALSE(cursor.text.back());
    // A plain drag is the machine's again: nothing is held.
    send_mouse(&display, QEvent::MouseButtonPress, centre, Qt::NoModifier);
    CHECK_FALSE(display.frozen());
    send_mouse(&display, QEvent::MouseButtonRelease, centre, Qt::NoModifier);
}

TEST_CASE("Select Screen Text is ended by its command again, and is not remembered",
          "[selection][window][mode]") {
    QTemporaryDir directory;
    FakeServer server;
    {
        MainWindow window(QRhiWidget::Api::OpenGL);
        connect_window(window, server);
        auto* mode = window.findChild<QAction*>(QStringLiteral("selectScreenText"));
        REQUIRE(mode);
        REQUIRE(wait_until([&] { return mode->isEnabled(); }));
        mode->trigger();
        CHECK(mode->isChecked());
        mode->trigger();
        CHECK_FALSE(mode->isChecked());
        mode->trigger();
        REQUIRE(mode->isChecked());
    }
    MainWindow again(QRhiWidget::Api::OpenGL);
    auto* mode = again.findChild<QAction*>(QStringLiteral("selectScreenText"));
    REQUIRE(mode);
    CHECK_FALSE(mode->isChecked());
}
