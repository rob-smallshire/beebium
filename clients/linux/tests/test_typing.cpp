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

// Typing (client specification 7.3, 7.5): the guest_ready edge that syncs
// the lock latches, and pasting as server-queued typing.

#include "app/ConnectionRecovery.hpp"
#include "app/DisplayWidget.hpp"
#include "app/KeyboardInput.hpp"
#include "app/MachineSession.hpp"
#include "app/MainWindow.hpp"
#include "app/SessionTyping.hpp"

#include "FakeBeebiumServer.hpp"

#include <QAction>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

std::shared_ptr<grpc::Channel> channel_to(const FakeServer& server) {
    return grpc::CreateChannel(server.endpoint().toStdString(), grpc::InsecureChannelCredentials());
}

struct Typing {
    FakeServer server;
    SessionTyping typing;
    std::optional<PasteOutcome> outcome;
    int ready_edges = 0;
    Typing() {
        QObject::connect(&typing, &SessionTyping::paste_finished,
                         [this](const PasteOutcome& o) { outcome = o; });
        QObject::connect(&typing, &SessionTyping::guest_ready_rose, [this] { ++ready_edges; });
        typing.start(channel_to(server));
        REQUIRE(wait_until([&] { return server.keyboard.typing_watchers == 1; }));
    }
    ~Typing() { typing.stop(); }
};

}  // namespace

TEST_CASE("The guest's readiness is an edge, told once per boot or reset", "[typing][locks]") {
    Typing t;
    t.server.keyboard.push_typing(typing_status(false, 0));
    t.server.keyboard.push_typing(typing_status(true, 0));
    t.server.keyboard.push_typing(typing_status(true, 0));
    REQUIRE(wait_until([&] { return t.typing.guest_ready(); }));
    CHECK(t.ready_edges == 1);
    // A reset clears it; the next readiness is the next edge.
    t.server.keyboard.push_typing(typing_status(false, 0));
    t.server.keyboard.push_typing(typing_status(true, 0));
    REQUIRE(wait_until([&] { return t.ready_edges == 2; }));
}

TEST_CASE("A paste is typed by the server and done when it says the queue drained",
          "[typing][paste]") {
    Typing t;
    t.typing.paste(QStringLiteral("10 PRINT \"HELLO\"\n20 GOTO 10\n"));
    CHECK(t.typing.pasting());
    REQUIRE(wait_until([&] {
        std::lock_guard lock(t.server.keyboard.typing_mutex);
        return !t.server.keyboard.typed.empty();
    }));
    {
        std::lock_guard lock(t.server.keyboard.typing_mutex);
        CHECK(t.server.keyboard.typed.front() == "10 PRINT \"HELLO\"\n20 GOTO 10\n");
    }
    t.server.keyboard.push_typing(typing_status(true, 20));
    t.server.keyboard.push_typing(typing_status(true, 3));
    // No timeout of the client's own: still pasting until the server says so.
    CHECK_FALSE(wait_until([&] { return t.outcome.has_value(); }, std::chrono::milliseconds(300)));
    t.server.keyboard.push_typing(typing_status(true, 0));
    REQUIRE(wait_until([&] { return t.outcome.has_value(); }));
    CHECK(t.outcome->result == PasteOutcome::Result::typed);
    CHECK_FALSE(t.typing.pasting());
}

TEST_CASE("A paste typed before the server answered is finished at once", "[typing][paste]") {
    Typing t;
    t.server.keyboard.typed_at_once = true;
    t.typing.paste(QStringLiteral("OK"));
    // No status follows: the answer itself says nothing is left to type.
    REQUIRE(wait_until([&] { return t.outcome.has_value(); }));
    CHECK(t.outcome->result == PasteOutcome::Result::typed);
    CHECK_FALSE(t.typing.pasting());
}

TEST_CASE("A paste the server refuses says why, in its words", "[typing][paste]") {
    Typing t;
    {
        std::lock_guard lock(t.server.keyboard.typing_mutex);
        t.server.keyboard.refuse = "\xE2\x82\xAC";  // a euro sign
    }
    t.typing.paste(QString::fromUtf8("price: \xE2\x82\xAC" "5"));
    REQUIRE(wait_until([&] { return t.outcome.has_value(); }));
    CHECK(t.outcome->result == PasteOutcome::Result::refused);
    CHECK(t.outcome->message.contains(QStringLiteral("cannot type")));
}

TEST_CASE("Cancel drops what is still to type", "[typing][paste]") {
    Typing t;
    t.typing.paste(QStringLiteral("a long program"));
    t.server.keyboard.push_typing(typing_status(true, 9));
    REQUIRE(wait_until([&] { return t.typing.pending_characters() == 9; }));
    t.typing.cancel_paste();
    REQUIRE(wait_until([&] { return t.outcome.has_value(); }));
    CHECK(t.outcome->result == PasteOutcome::Result::cancelled);
    CHECK(t.outcome->count == 7);
    CHECK(t.server.keyboard.clears == 1);
}

TEST_CASE("A reset during a paste is told, with what it discarded", "[typing][paste]") {
    Typing t;
    t.typing.paste(QStringLiteral("typed into a reset"));
    t.server.keyboard.push_typing(typing_status(true, 10));
    t.server.keyboard.push_typing(typing_status(false, 0, 10));
    REQUIRE(wait_until([&] { return t.outcome.has_value(); }));
    CHECK(t.outcome->result == PasteOutcome::Result::cut_short_by_reset);
    CHECK(t.outcome->count == 10);
}

TEST_CASE("Paste is offered only while the machine is there to type into",
          "[typing][paste][window]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    QAction* paste = nullptr;
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->text().remove(QLatin1Char('&')) == QStringLiteral("Paste")) {
            paste = action;
        }
    }
    REQUIRE(paste);
    CHECK_FALSE(paste->isEnabled());
    window.show();
    window.connect_to(server.endpoint());
    REQUIRE(wait_until([&] { return paste->isEnabled(); }));
    server.system.push(event(beebium::SERVER_STATUS_SHUTTING_DOWN));
    server.system.push(std::nullopt);
    REQUIRE(wait_until([&] { return !paste->isEnabled(); }));
    window.set_quitting(true);
    window.close();
}

// --- the keyboard of a machine window -----------------------------------------------

TEST_CASE("A server heard from again has the keyboard again, on the same connection",
          "[typing][keyboard][window]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    window.show();
    window.connect_to(server.endpoint());
    KeyboardInput& keyboard = window.display().keyboard();
    REQUIRE(wait_until([&] { return keyboard.attached(); }));

    server.system.push(event(beebium::SERVER_STATUS_READY));
    wait_until([] { return false; }, 100ms);  // the watchdog runs from the first
    window.session().tick_liveness(LivenessTracker::Clock::now() + 3s);
    REQUIRE(window.session().liveness() == Liveness::unreachable);
    CHECK_FALSE(keyboard.attached());

    server.system.push(event(beebium::SERVER_STATUS_READY));
    REQUIRE(wait_until([&] { return window.session().liveness() == Liveness::active; }));
    CHECK(keyboard.attached());
    CHECK(keyboard.press_named_key("test", "h"));
    keyboard.release_named_key("test", "h");
    CHECK(wait_until([&] {
        std::lock_guard lock(server.keyboard.keys_mutex);
        return std::find(server.keyboard.keys_down.begin(), server.keyboard.keys_down.end(),
                         0x54U) != server.keyboard.keys_down.end();
    }, 1000ms));
    window.set_quitting(true);
    window.close();
}

// --- the lock latches in a machine window -------------------------------------------

TEST_CASE("A machine window drives Caps Lock only when the guest is ready, tapping only on "
          "disagreement",
          "[typing][locks][window]") {
    FakeServer server;
    MainWindow window(QRhiWidget::Api::OpenGL);
    // The host's Caps Lock, as the windowing system would report it.
    bool host_caps = true;
    KeyboardInput& keyboard = window.display().keyboard();
    keyboard.set_host_caps_lock([&] { return std::optional<bool>(host_caps); });
    window.show();
    window.connect_to(server.endpoint());
    REQUIRE(wait_until([&] { return window.session().connected(); }));
    REQUIRE(wait_until([&] { return keyboard.attached(); }));
    REQUIRE(wait_until([&] { return server.indicators.subscriptions == 1; }));
    REQUIRE(wait_until([&] { return server.keyboard.typing_watchers == 1; }));
    const auto settle = [] { wait_until([] { return false; }, 150ms); };

    // Connected to a machine still booting: the connection's sync waits for
    // the guest, which reads the keys at its reset.
    settle();
    CHECK(server.keyboard.lock_reads == 0);
    CHECK(server.keyboard.caps_taps == 0);
    // Ready: host on, machine off, one tap.
    server.keyboard.push_typing(typing_status(true, 0));
    REQUIRE(wait_until([&] { return server.keyboard.caps_taps == 1; }));
    CHECK(server.keyboard.caps_lock_on);

    // A reset: the guest is not ready, and its lock LEDs flicker as the MOS
    // re-inits the latches. A key held now would be taken for the reset's
    // filing system selection (#338), so neither the LEDs nor a sync point
    // such as focus drive the latch.
    server.keyboard.push_typing(typing_status(false, 0));
    REQUIRE(wait_until([&] { return !window.session().typing().guest_ready(); }));
    const int reads = server.keyboard.lock_reads;
    server.keyboard.caps_lock_on = false;
    for (const std::uint32_t value : {255U, 0U, 255U, 0U}) {
        server.indicators.push(std::vector<std::pair<std::string, std::uint32_t>>{{"caps-lock-led", value}});
    }
    keyboard.sync_caps_lock();
    settle();
    CHECK(server.keyboard.lock_reads == reads);
    CHECK(server.keyboard.caps_taps == 1);

    // Ready again: the latches read once, the one tap they disagree by.
    server.keyboard.push_typing(typing_status(true, 0));
    REQUIRE(wait_until([&] { return server.keyboard.caps_taps == 2; }));
    settle();
    CHECK(server.keyboard.caps_taps == 2);
    CHECK(server.keyboard.caps_lock_on);

    // The guest's own change of its latch, seen on its LED, is followed, not
    // fought; the next sync point brings it back to the host's.
    server.keyboard.caps_lock_on = false;
    server.indicators.push(std::vector<std::pair<std::string, std::uint32_t>>{{"caps-lock-led", 0}});
    settle();
    CHECK(server.keyboard.caps_taps == 2);
    keyboard.sync_caps_lock();
    REQUIRE(wait_until([&] { return server.keyboard.caps_taps == 3; }));
    CHECK(server.keyboard.caps_lock_on);
    window.set_quitting(true);
    window.close();
}
