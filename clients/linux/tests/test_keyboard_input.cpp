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

// Qt key events into the keyboard path: the physical identity from the
// native scan code, host modifiers from tracking, characters, auto-repeat,
// the built-in mappings, and release on demand.

#include "app/KeyboardInput.hpp"

#include "SampleKeyTable.hpp"
#include "WaitUntil.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <tuple>

using namespace beebium::linux_client;
using beebium::linux_client::testing::sample_key_table;
using beebium::linux_client::testing::wait_until;
using namespace std::chrono_literals;

namespace {

// XKB keycodes: evdev + 8.
constexpr quint32 XKB_A = 30 + 8;
constexpr quint32 XKB_M = 50 + 8;
constexpr quint32 XKB_LEFT_SHIFT = 42 + 8;
constexpr quint32 XKB_LEFT_ALT = 56 + 8;
constexpr quint32 XKB_F11 = 87 + 8;
constexpr quint32 XKB_F12 = 88 + 8;
constexpr quint32 XKB_PAUSE = 119 + 8;
constexpr quint32 XKB_CAPS_LOCK = 58 + 8;
constexpr quint32 XKB_H = 35 + 8;
constexpr quint32 XKB_LEFT_CONTROL = 29 + 8;
constexpr quint32 XKB_LEFT_META = 125 + 8;
constexpr quint32 XKB_RIGHT_ALT = 100 + 8;
constexpr quint32 XKB_DIGIT_4 = 5 + 8;
constexpr quint32 XKB_F = 33 + 8;

QKeyEvent press(int key, quint32 scan_code, const QString& text = {},
                Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool auto_repeat = false) {
    return QKeyEvent(QEvent::KeyPress, key, modifiers, scan_code, 0, 0, text, auto_repeat);
}

QKeyEvent release(int key, quint32 scan_code, const QString& text = {},
                  Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    return QKeyEvent(QEvent::KeyRelease, key, modifiers, scan_code, 0, 0, text);
}

struct Wire {
    std::vector<WireEvent> events;
    KeyboardInput::Sender sender() {
        return [this](const std::vector<WireEvent>& sent) {
            events.insert(events.end(), sent.begin(), sent.end());
        };
    }
};

}  // namespace

TEST_CASE("A Qt key event names its physical key by W3C code", "[keyboard][qt]") {
    const auto host = host_key_from_event(press(Qt::Key_A, XKB_A, QStringLiteral("a")), 0);
    REQUIRE(host);
    CHECK(host->code == "KeyA");
    CHECK(host->evdev == 30u);
    CHECK(host->text == "a");
    CHECK(host->modifiers == 0);
}

TEST_CASE("Under CTRL the character comes from the key, not the text", "[keyboard][qt]") {
    // Qt reports Ctrl+M as "\r"; the key is M.
    const auto event = press(Qt::Key_M, XKB_M, QStringLiteral("\r"), Qt::ControlModifier);
    CHECK(host_key_from_event(event, MODIFIER_CONTROL)->text == "m");
    CHECK(host_key_from_event(event, MODIFIER_CONTROL | MODIFIER_SHIFT)->text == "M");
}

TEST_CASE("An event with no native scan code has no physical identity", "[keyboard][qt]") {
    CHECK_FALSE(host_key_from_event(press(Qt::Key_A, 0, QStringLiteral("a")), 0).has_value());
}

TEST_CASE("The built-in mappings are compiled in", "[keyboard][qt]") {
    for (const char* name :
         {"Logical", "Arcadians", "Boffin", "Planetoid", "Snapper", "Thrust"}) {
        INFO(name);
        CHECK(built_in_mapping(QString::fromLatin1(name)).has_value());
    }
    CHECK_FALSE(built_in_mapping(QStringLiteral("Nonesuch")).has_value());
    KeyboardInput input;
    CHECK(input.mapping().name == "Logical");
}

TEST_CASE("Typing reaches the wire, and auto-repeat does not", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());

    CHECK(input.key_press(press(Qt::Key_A, XKB_A, QStringLiteral("a"))));
    CHECK(input.key_press(press(Qt::Key_A, XKB_A, QStringLiteral("a"), Qt::NoModifier, true)));
    CHECK(input.key_release(release(Qt::Key_A, XKB_A, QStringLiteral("a"))));
    CHECK(wire.events ==
          std::vector<WireEvent>{{WireAction::key_down, 0x41}, {WireAction::key_up, 0x41}});
}

TEST_CASE("Host modifiers come from the keys tracked as down, not the event's flags",
          "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());

    // Alt+F11 is Shift Lock under Logical on Linux. The F11 event's own
    // flags claim nothing.
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT));
    CHECK(input.held_modifiers() == MODIFIER_ALT);
    CHECK(input.key_press(press(Qt::Key_F11, XKB_F11)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_down, 0x50}});
    input.key_release(release(Qt::Key_F11, XKB_F11));
    input.key_release(release(Qt::Key_Alt, XKB_LEFT_ALT));
    CHECK(input.held_modifiers() == 0);

    // And flags claiming Ctrl with no Ctrl key down are not believed: F12 is
    // plain Break, with no CTRL.
    wire.events.clear();
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12, {}, Qt::ControlModifier)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::break_down, 0}});
}

TEST_CASE("A Ctrl+Alt chord is the window's, and the machine is left holding nothing",
          "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    // CTRL reaches the machine as it goes down, before the Alt and the H
    // that make it a chord.
    input.key_press(press(Qt::Key_Control, XKB_LEFT_CONTROL));
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT));
    REQUIRE_FALSE(input.held_keys().empty());
    const QKeyEvent h = press(Qt::Key_H, XKB_H, QStringLiteral("h"),
                              Qt::ControlModifier | Qt::AltModifier);
    CHECK(input.window_chord(h));
    CHECK_FALSE(input.takes(h));
    wire.events.clear();
    CHECK_FALSE(input.key_press(h));
    CHECK(wire.events.empty());  // no H for the machine
    // Given to the window: CTRL comes up at once.
    input.yield_to_window();
    CHECK(input.held_keys().empty());
    CHECK_FALSE(wire.events.empty());
    // Still held, the chord is the window's again.
    CHECK(input.window_chord(h));
    // And their own key-ups later send nothing more.
    wire.events.clear();
    input.key_release(release(Qt::Key_Alt, XKB_LEFT_ALT));
    input.key_release(release(Qt::Key_Control, XKB_LEFT_CONTROL));
    CHECK(wire.events.empty());
}

TEST_CASE("A host gesture's modifiers are tracked but never reach the machine",
          "[keyboard][qt][selection]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    CHECK(input.track_host_modifier(press(Qt::Key_Shift, XKB_LEFT_SHIFT)));
    CHECK(input.track_host_modifier(press(Qt::Key_Alt, XKB_LEFT_ALT)));
    CHECK(input.held_modifiers() == (MODIFIER_SHIFT | MODIFIER_ALT));
    CHECK(wire.events.empty());
    CHECK(input.held_keys().empty());
    CHECK(input.track_host_modifier(release(Qt::Key_Shift, XKB_LEFT_SHIFT)));
    CHECK(input.held_modifiers() == MODIFIER_ALT);
    CHECK(wire.events.empty());
    // Anything but a modifier is not the gesture's.
    CHECK_FALSE(input.track_host_modifier(press(Qt::Key_A, XKB_A, QStringLiteral("a"))));
    CHECK(input.held_modifiers() == MODIFIER_ALT);
}

TEST_CASE("A Meta chord is the window's: the machine has no Meta key", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Meta, XKB_LEFT_META));
    CHECK(wire.events.empty());
    for (const auto modifiers : {Qt::KeyboardModifiers(Qt::MetaModifier),
                                 Qt::MetaModifier | Qt::ShiftModifier}) {
        const QKeyEvent h = press(Qt::Key_H, XKB_H, QStringLiteral("h"), modifiers);
        CHECK(input.window_chord(h));
        CHECK_FALSE(input.takes(h));
        CHECK_FALSE(input.key_press(h));
    }
    CHECK(wire.events.empty());
}

TEST_CASE("Alt or Meta on the event itself makes a window chord, tracked or not",
          "[keyboard][qt][issue264]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    // No Meta or Alt press seen: the event's own modifiers still decide.
    for (const auto modifiers : {Qt::KeyboardModifiers(Qt::MetaModifier),
                                 Qt::ControlModifier | Qt::AltModifier}) {
        const QKeyEvent h = press(Qt::Key_H, XKB_H, QStringLiteral("h"), modifiers);
        CHECK(input.window_chord(h));
        CHECK_FALSE(input.takes(h));
        CHECK_FALSE(input.key_press(h));
    }
    CHECK(wire.events.empty());
}

TEST_CASE("Changing mapping keeps the host modifiers still held", "[keyboard][qt][issue264]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Meta, XKB_LEFT_META));
    input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT));
    input.set_mapping(*built_in_mapping(QStringLiteral("Thrust")));
    CHECK(input.held_modifiers() == (MODIFIER_META | MODIFIER_SHIFT));
    // Leaving the window still forgets them: their releases will not come.
    input.release_all();
    CHECK(input.held_modifiers() == 0);
}

TEST_CASE("An Alt chord the mapping binds stays the machine's", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    // Alt+F11 is Shift Lock under Logical on Linux.
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT));
    CHECK_FALSE(input.window_chord(press(Qt::Key_F11, XKB_F11, {}, Qt::AltModifier)));
    // Alt+F12 is not bound on Linux, where Break is plain F12: the window's.
    const QKeyEvent f12 = press(Qt::Key_F12, XKB_F12, {}, Qt::AltModifier);
    CHECK(input.window_chord(f12));
    CHECK_FALSE(input.takes(f12));
    CHECK_FALSE(input.key_press(f12));
    CHECK(wire.events.empty());
}

TEST_CASE("A key typed under AltGr is the machine's character, Shift with it",
          "[keyboard][qt][issue381]") {
    // A layout with the pound sign on AltGr+Shift+4: the right Alt is part
    // of the character, never a window modifier, even where the event
    // claims Alt.
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    const Qt::KeyboardModifiers alt_gr = Qt::AltModifier | Qt::GroupSwitchModifier;
    CHECK_FALSE(input.key_press(press(Qt::Key_AltGr, XKB_RIGHT_ALT, {}, alt_gr)));
    CHECK(input.key_press(
        press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, alt_gr | Qt::ShiftModifier)));
    const QKeyEvent pound = press(Qt::Key_sterling, XKB_DIGIT_4, QStringLiteral("\u00a3"),
                                  alt_gr | Qt::ShiftModifier);
    CHECK_FALSE(input.window_chord(pound));
    CHECK(input.takes(pound));
    CHECK(input.key_press(pound));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_down, 0x00},
                                                {WireAction::key_down, 0x28}});
    // Every key up in turn leaves nothing held on the machine.
    wire.events.clear();
    input.key_release(release(Qt::Key_sterling, XKB_DIGIT_4, QStringLiteral("\u00a3"),
                              alt_gr | Qt::ShiftModifier));
    input.key_release(release(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, alt_gr | Qt::ShiftModifier));
    input.key_release(release(Qt::Key_AltGr, XKB_RIGHT_ALT, {}, alt_gr));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_up, 0x28},
                                                {WireAction::key_up, 0x00}});
    CHECK(input.held_keys().empty());
    CHECK(input.held_modifiers() == 0);
}

TEST_CASE("The left Alt still makes a window chord of a key with no character",
          "[keyboard][qt][issue381]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT, {}, Qt::AltModifier));
    const QKeyEvent four = press(Qt::Key_4, XKB_DIGIT_4, {}, Qt::AltModifier);
    CHECK(input.window_chord(four));
    CHECK_FALSE(input.takes(four));
    CHECK_FALSE(input.key_press(four));
    CHECK(wire.events.empty());
}

TEST_CASE("A key under the right Alt is never a window chord, typed or not",
          "[keyboard][qt][issue381]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_AltGr, XKB_RIGHT_ALT, {}, Qt::AltModifier));
    // Right Alt+F: not the File menu's, and nothing the machine has.
    const QKeyEvent f = press(Qt::Key_F, XKB_F, QStringLiteral("\u0111"), Qt::AltModifier);
    CHECK_FALSE(input.window_chord(f));
    CHECK_FALSE(input.key_press(f));
    // AltGr+4, the euro on a UK layout: the machine has no such character.
    const QKeyEvent euro = press(Qt::Key_4, XKB_DIGIT_4, QStringLiteral("\u20ac"),
                                 Qt::AltModifier);
    CHECK_FALSE(input.window_chord(euro));
    CHECK_FALSE(input.takes(euro));
    CHECK_FALSE(input.key_press(euro));
    CHECK(wire.events.empty());
    // With the left Alt down as well, the chord is the window's again.
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT, {}, Qt::AltModifier));
    CHECK(input.window_chord(f));
}

TEST_CASE("With Alt held, Shift and Ctrl are the host's and never reach the machine",
          "[keyboard][qt][selection]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT, {}, Qt::AltModifier));
    CHECK_FALSE(input.key_press(
        press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::AltModifier | Qt::ShiftModifier)));
    CHECK_FALSE(input.takes(
        press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::AltModifier | Qt::ShiftModifier)));
    CHECK_FALSE(input.key_press(
        press(Qt::Key_Control, XKB_LEFT_CONTROL, {}, Qt::AltModifier | Qt::ControlModifier)));
    CHECK(input.held_modifiers() == (MODIFIER_ALT | MODIFIER_SHIFT | MODIFIER_CONTROL));
    CHECK(wire.events.empty());
    CHECK(input.held_keys().empty());
    // Their key-ups send nothing either.
    CHECK_FALSE(input.key_release(release(Qt::Key_Control, XKB_LEFT_CONTROL, {}, Qt::AltModifier)));
    CHECK_FALSE(input.key_release(release(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::AltModifier)));
    CHECK(wire.events.empty());
    // A key the mapping binds with Alt is still the machine's: Alt+F11 is
    // Shift Lock under Logical on Linux.
    CHECK(input.key_press(press(Qt::Key_F11, XKB_F11, {}, Qt::AltModifier)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_down, 0x50}});
    input.key_release(release(Qt::Key_F11, XKB_F11, {}, Qt::AltModifier));
    input.key_release(release(Qt::Key_Alt, XKB_LEFT_ALT));
    // Alt up, Shift is the machine's again.
    wire.events.clear();
    CHECK(input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::ShiftModifier)));
    CHECK_FALSE(wire.events.empty());
}

TEST_CASE("With Meta held, a Shift or Ctrl going down is the host chord's and never the machine's",
          "[keyboard][qt][issue379]") {
    // frontend-modifier-keys.md R11: Meta is the host's shortcut modifier,
    // and a Shift or Ctrl fresh down under it is part of a host chord.
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Meta, XKB_LEFT_META, {}, Qt::MetaModifier));
    const QKeyEvent shift =
        press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::MetaModifier | Qt::ShiftModifier);
    CHECK_FALSE(input.takes(shift));
    CHECK_FALSE(input.key_press(shift));
    CHECK_FALSE(input.key_press(
        press(Qt::Key_Control, XKB_LEFT_CONTROL, {}, Qt::MetaModifier | Qt::ControlModifier)));
    CHECK(input.held_modifiers() == (MODIFIER_META | MODIFIER_SHIFT | MODIFIER_CONTROL));
    // The chord's key is the window's, and nothing yields to it.
    const QKeyEvent h = press(Qt::Key_H, XKB_H, QStringLiteral("H"),
                              Qt::MetaModifier | Qt::ShiftModifier | Qt::ControlModifier);
    CHECK_FALSE(input.key_press(h));
    input.yield_to_window();
    // Their key-ups send nothing either (R8).
    CHECK_FALSE(input.key_release(release(Qt::Key_Control, XKB_LEFT_CONTROL, {}, Qt::MetaModifier)));
    CHECK_FALSE(input.key_release(release(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::MetaModifier)));
    CHECK(wire.events.empty());
    CHECK(input.held_keys().empty());
    input.key_release(release(Qt::Key_Meta, XKB_LEFT_META));
    // Meta up, Shift is the machine's again.
    CHECK(input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::ShiftModifier)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_down, 0}});
}

TEST_CASE("A Ctrl already down when Meta arrives keeps its state and gets its own up",
          "[keyboard][qt][issue379]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    CHECK(input.key_press(press(Qt::Key_Control, XKB_LEFT_CONTROL)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_down, 1}});
    wire.events.clear();
    input.key_press(press(Qt::Key_Meta, XKB_LEFT_META, {}, Qt::ControlModifier));
    input.key_release(release(Qt::Key_Meta, XKB_LEFT_META, {}, Qt::ControlModifier));
    CHECK(wire.events.empty());
    CHECK(input.key_release(release(Qt::Key_Control, XKB_LEFT_CONTROL)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_up, 1}});
}

TEST_CASE("Shift+F12 is Shift+Break and Ctrl+F12 Ctrl+Break, and Pause as F12",
          "[keyboard][qt][break]") {
    // The machine must have SHIFT down when Break comes, or a disc does not
    // boot; CTRL with Break is the machine's hard reset. The PC's Pause/Break
    // key is Break as well as F12 (#378), with the same modifiers.
    const auto held_at_break = [](const std::vector<WireEvent>& events, std::uint32_t ik) {
        bool held = false;
        for (const WireEvent& event : events) {
            if (event.action == WireAction::key_down && event.ik_number == ik) {
                held = true;
            } else if (event.action == WireAction::key_up && event.ik_number == ik) {
                held = false;
            } else if (event.action == WireAction::break_down) {
                return held;
            }
        }
        return false;
    };
    for (const auto& [break_key, break_code] :
         {std::pair{Qt::Key_F12, XKB_F12}, std::pair{Qt::Key_Pause, XKB_PAUSE}}) {
        CAPTURE(break_code);
        {
            Wire wire;
            KeyboardInput input;  // Logical
            input.attach(sample_key_table(), wire.sender());
            CHECK(input.key_press(press(break_key, break_code)));
            CHECK(wire.events == std::vector<WireEvent>{{WireAction::break_down, 0}});
            wire.events.clear();
            input.key_release(release(break_key, break_code));
            CHECK(wire.events == std::vector<WireEvent>{{WireAction::break_up, 0}});
        }
        for (const auto& [key, scan_code, modifier, ik] :
             {std::tuple{Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier, 0U},
              std::tuple{Qt::Key_Control, XKB_LEFT_CONTROL, Qt::ControlModifier, 1U}}) {
            Wire wire;
            KeyboardInput input;
            input.attach(sample_key_table(), wire.sender());
            input.key_press(press(key, scan_code));
            CHECK(input.key_press(press(break_key, break_code, {}, modifier)));
            INFO(wire.events.size() << " events");
            CHECK(held_at_break(wire.events, ik));
            wire.events.clear();
            input.key_release(release(break_key, break_code, {}, modifier));
            CHECK(wire.events == std::vector<WireEvent>{{WireAction::break_up, 0}});
        }
    }
}

TEST_CASE("A Shift held back under Alt goes down with a key the mapping binds with Alt",
          "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT, {}, Qt::NoModifier));
    input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::AltModifier));
    // Held back while it might be the selection's.
    CHECK(wire.events.empty());
    CHECK(input.key_press(press(Qt::Key_F11, XKB_F11, {}, Qt::ShiftModifier | Qt::AltModifier)));
    CHECK(wire.events.front() == WireEvent{WireAction::key_down, 0});
    CHECK(wire.events.back() == WireEvent{WireAction::key_down, 0x50});
    // And let go on the machine with the key.
    wire.events.clear();
    input.key_release(release(Qt::Key_F11, XKB_F11, {}, Qt::ShiftModifier | Qt::AltModifier));
    input.key_release(release(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::AltModifier));
    CHECK(std::count(wire.events.begin(), wire.events.end(), WireEvent{WireAction::key_up, 0}) == 1);
    CHECK(input.held_keys().empty());
}

TEST_CASE("Ctrl and Shift chords without Alt or Meta are the machine's", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Control, XKB_LEFT_CONTROL));
    const QKeyEvent ctrl_h = press(Qt::Key_H, XKB_H, QStringLiteral("h"), Qt::ControlModifier);
    CHECK_FALSE(input.window_chord(ctrl_h));
    CHECK(input.takes(ctrl_h));
    // Ctrl+Shift+H, once Show Beebium's, is typing now.
    input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT));
    const QKeyEvent ctrl_shift_h = press(Qt::Key_H, XKB_H, QStringLiteral("H"),
                                         Qt::ControlModifier | Qt::ShiftModifier);
    CHECK_FALSE(input.window_chord(ctrl_shift_h));
    CHECK(input.takes(ctrl_shift_h));
}

TEST_CASE("Only the user's own presses count as reaching for the machine", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    int presses = 0;
    input.on_user_press([&] { ++presses; });
    input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT));
    CHECK(presses == 1);
    input.press_break();
    CHECK(presses == 2);
    // What the client sends of its own accord is not the user's.
    input.release_break();
    input.release_all();
    input.press_named_key("caps-lock-sync", "Caps Lock");
    input.release_named_key("caps-lock-sync", "Caps Lock");
    CHECK(presses == 2);
    // Nor is a key the machine does not take.
    input.key_press(press(Qt::Key_F12, XKB_F12, {}, Qt::AltModifier));
    CHECK(presses == 2);
}

TEST_CASE("Releasing everything forgets the host modifiers too", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Alt, XKB_LEFT_ALT));
    input.release_all();
    CHECK(input.held_modifiers() == 0);
}

TEST_CASE("Detaching releases what is held and sends nothing after", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Shift, XKB_LEFT_SHIFT, {}, Qt::ShiftModifier));
    input.detach();
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::key_down, BBC_SHIFT_IK},
                                                {WireAction::key_up, BBC_SHIFT_IK}});

    wire.events.clear();
    CHECK_FALSE(input.key_press(press(Qt::Key_A, XKB_A, QStringLiteral("a"))));
    CHECK(wire.events.empty());
}

namespace {

std::vector<WireEvent> caps_syncs(const std::vector<WireEvent>& events) {
    std::vector<WireEvent> syncs;
    for (const auto& event : events) {
        if (event.action == WireAction::caps_lock_sync) {
            syncs.push_back(event);
        }
    }
    return syncs;
}

}  // namespace

TEST_CASE("Syncing sends the host Caps Lock state when the mapping asks",
          "[keyboard][qt][caps-lock]") {
    Wire wire;
    KeyboardInput input;  // Logical: synchronizeCapsLock on
    input.attach(sample_key_table(), wire.sender());
    input.set_host_caps_lock([] { return std::optional<bool>(false); });
    input.sync_caps_lock();
    const auto syncs = caps_syncs(wire.events);
    REQUIRE(syncs.size() == 1);
    CHECK_FALSE(syncs[0].caps_lock_on);
}

TEST_CASE("Syncing does nothing when the host state is unknown or sync is off",
          "[keyboard][qt][caps-lock]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.sync_caps_lock();  // no host reader
    input.set_host_caps_lock([] { return std::optional<bool>(); });
    input.sync_caps_lock();  // unknown
    CHECK(caps_syncs(wire.events).empty());

    input.set_host_caps_lock([] { return std::optional<bool>(true); });
    input.set_mapping(*built_in_mapping(QStringLiteral("Thrust")));  // sync off
    input.sync_caps_lock();
    CHECK(caps_syncs(wire.events).empty());
}

TEST_CASE("Choosing a synchronising mapping is a sync point", "[keyboard][qt][caps-lock]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.set_host_caps_lock([] { return std::optional<bool>(true); });
    input.set_mapping(*built_in_mapping(QStringLiteral("Logical")));
    CHECK(caps_syncs(wire.events).size() == 1);
}

TEST_CASE("A synchronised host Caps Lock key is a toggle, not a held key",
          "[keyboard][qt][caps-lock]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    int pressed = 0;
    input.set_caps_lock_pressed([&] { ++pressed; });
    CHECK(input.key_press(press(Qt::Key_CapsLock, XKB_CAPS_LOCK)));
    input.key_release(release(Qt::Key_CapsLock, XKB_CAPS_LOCK));
    CHECK(pressed == 1);
    CHECK(wire.events.empty());
    CHECK(input.held_keys().empty());
}

TEST_CASE("Unsynchronised, the host Caps Lock key resolves like any other",
          "[keyboard][qt][caps-lock]") {
    Wire wire;
    KeyboardInput input;
    input.set_mapping(*built_in_mapping(QStringLiteral("Thrust")));
    input.attach(sample_key_table(), wire.sender());
    int pressed = 0;
    input.set_caps_lock_pressed([&] { ++pressed; });
    // Thrust names no CapsLock entry and maps no characters: ignored.
    CHECK_FALSE(input.key_press(press(Qt::Key_CapsLock, XKB_CAPS_LOCK)));
    CHECK(pressed == 0);
}

TEST_CASE("A BBC key goes down and up by its catalogue name, in the one held set",
          "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    CHECK_FALSE(input.press_named_key("led", "Shift Lock"));  // detached
    input.attach(sample_key_table(), wire.sender());
    CHECK(input.press_named_key("led", "Shift Lock"));
    CHECK(input.held_keys().is_held("led:Shift Lock"));
    input.release_named_key("led", "Shift Lock");
    CHECK_FALSE(input.press_named_key("led", "Nonesuch"));
    REQUIRE(wire.events.size() == 2);
    CHECK(wire.events[0] == WireEvent{WireAction::key_down, 0x50, false});
    CHECK(wire.events[1] == WireEvent{WireAction::key_up, 0x50, false});
}

TEST_CASE("Focus lost during a tap's hold releases the tapped key (R10)", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    REQUIRE(input.press_named_key("led", "Shift Lock"));
    input.release_all();  // focus lost before the hold ends
    REQUIRE(wire.events.size() == 2);
    CHECK(wire.events[1] == WireEvent{WireAction::key_up, 0x50, false});
    // The hold's own release, when it comes, sends nothing more (R8).
    input.release_named_key("led", "Shift Lock");
    CHECK(wire.events.size() == 2);
}

TEST_CASE("Break by name keeps its own release message", "[keyboard][qt]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    REQUIRE(input.press_named_key("led", "Break"));
    input.release_named_key("led", "Break");
    REQUIRE(wire.events.size() == 2);
    CHECK(wire.events[0].action == WireAction::break_down);
    CHECK(wire.events[1].action == WireAction::break_up);
}

namespace {
constexpr quint32 XKB_ESCAPE = 1 + 8;
}  // namespace

TEST_CASE("A switched-off key reaches nothing, and rings the bell", "[keyboard][qt][switches]") {
    Wire wire;
    KeyboardInput input;  // Logical
    input.attach(sample_key_table(), wire.sender());
    int rung = 0;
    input.on_switched_off_press([&] { ++rung; });
    CHECK(input.switchable_keys() ==
          std::vector<std::pair<std::string, bool>>{{"Break", false}, {"Escape", false}});
    input.set_key_switched_off("Escape", true);
    CHECK(input.switchable_keys()[1].second);
    const QKeyEvent escape = press(Qt::Key_Escape, XKB_ESCAPE);
    // Still the machine's key, so not the window's; it does nothing.
    CHECK(input.takes(escape));
    CHECK(input.key_press(escape));
    CHECK(wire.events.empty());
    CHECK(input.held_keys().empty());
    CHECK(rung == 1);
    input.key_release(release(Qt::Key_Escape, XKB_ESCAPE));
    CHECK(wire.events.empty());
}

TEST_CASE("A key held as it is switched off releases as usual", "[keyboard][qt][switches]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.key_press(press(Qt::Key_Escape, XKB_ESCAPE));
    REQUIRE_FALSE(input.held_keys().empty());
    const auto pressed = wire.events.size();
    input.set_key_switched_off("Escape", true);
    input.key_release(release(Qt::Key_Escape, XKB_ESCAPE));
    CHECK(wire.events.size() > pressed);
    CHECK(input.held_keys().empty());
}

TEST_CASE("Another mapping starts the switches again from its own defaults", "[keyboard][qt][switches]") {
    KeyboardInput input;
    input.set_key_switched_off("Escape", true);
    input.set_mapping(*built_in_mapping(QStringLiteral("Logical")));
    CHECK(input.switchable_keys() ==
          std::vector<std::pair<std::string, bool>>{{"Break", false}, {"Escape", false}});
    input.set_mapping(*built_in_mapping(QStringLiteral("Planetoid")));
    CHECK(input.switchable_keys() == std::vector<std::pair<std::string, bool>>{{"Break", false}});
}

// --- Break's hold (#339) ------------------------------------------------------------

namespace {

std::size_t count_of(const std::vector<WireEvent>& events, WireAction action) {
    return static_cast<std::size_t>(std::count_if(
        events.begin(), events.end(), [action](const WireEvent& event) { return event.action == action; }));
}

void settle(std::chrono::milliseconds time) {
    wait_until([] { return false; }, time);
}

}  // namespace

TEST_CASE("Break's key let go inside the hold sends nothing", "[keyboard][qt][break][hold]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.set_break_hold(200ms);
    int presses = 0;
    input.on_user_press([&] { ++presses; });
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12)));
    CHECK(input.key_release(release(Qt::Key_F12, XKB_F12)));
    settle(300ms);
    CHECK(wire.events.empty());
    CHECK(presses == 0);
    CHECK(input.held_keys().empty());
}

TEST_CASE("Break's key held past the hold asserts Break once, released with the key",
          "[keyboard][qt][break][hold]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.set_break_hold(50ms);
    int presses = 0;
    input.on_user_press([&] { ++presses; });
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12)));
    CHECK(wire.events.empty());
    REQUIRE(wait_until([&] { return !wire.events.empty(); }, 1000ms));
    // The host key's auto-repeat changes nothing.
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12, {}, Qt::NoModifier, true)));
    settle(150ms);
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::break_down, 0}});
    CHECK(presses == 1);
    CHECK(input.key_release(release(Qt::Key_F12, XKB_F12)));
    CHECK(wire.events ==
          std::vector<WireEvent>{{WireAction::break_down, 0}, {WireAction::break_up, 0}});
}

TEST_CASE("A repeat of Break's key inside the hold neither fires nor restarts it",
          "[keyboard][qt][break][hold]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.set_break_hold(150ms);
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12)));
    settle(50ms);
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12, {}, Qt::NoModifier, true)));
    CHECK(wire.events.empty());
    // Fired at the hold from the first press, not from the repeat.
    REQUIRE(wait_until([&] { return !wire.events.empty(); }, 1000ms));
    CHECK(count_of(wire.events, WireAction::break_down) == 1);
    input.key_release(release(Qt::Key_F12, XKB_F12));
    CHECK(count_of(wire.events, WireAction::break_up) == 1);
}

TEST_CASE("Ctrl held when the hold elapses gives Ctrl-Break, pressed before F12 or during the hold",
          "[keyboard][qt][break][hold]") {
    const auto ctrl_held_at_break = [](const std::vector<WireEvent>& events) {
        bool ctrl = false;
        for (const WireEvent& event : events) {
            if (event.action == WireAction::key_down && event.ik_number == 1) {
                ctrl = true;
            } else if (event.action == WireAction::key_up && event.ik_number == 1) {
                ctrl = false;
            } else if (event.action == WireAction::break_down) {
                return ctrl;
            }
        }
        return false;
    };
    for (const bool ctrl_first : {true, false}) {
        INFO("Ctrl first: " << ctrl_first);
        Wire wire;
        KeyboardInput input;
        input.attach(sample_key_table(), wire.sender());
        input.set_break_hold(100ms);
        if (ctrl_first) {
            input.key_press(press(Qt::Key_Control, XKB_LEFT_CONTROL));
            CHECK(input.key_press(press(Qt::Key_F12, XKB_F12, {}, Qt::ControlModifier)));
        } else {
            CHECK(input.key_press(press(Qt::Key_F12, XKB_F12)));
            input.key_press(press(Qt::Key_Control, XKB_LEFT_CONTROL));
        }
        REQUIRE(wait_until([&] { return count_of(wire.events, WireAction::break_down) == 1; }, 1000ms));
        CHECK(ctrl_held_at_break(wire.events));
        input.key_release(release(Qt::Key_F12, XKB_F12));
        CHECK(count_of(wire.events, WireAction::break_up) == 1);
    }
}

TEST_CASE("Focus lost inside the hold sends no Break", "[keyboard][qt][break][hold]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.set_break_hold(100ms);
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12)));
    input.release_all();
    settle(200ms);
    CHECK(wire.events.empty());
    // Its release, wherever it goes, sends nothing either.
    input.key_release(release(Qt::Key_F12, XKB_F12));
    CHECK(wire.events.empty());
}

TEST_CASE("With no hold Break goes down at the press, as before", "[keyboard][qt][break][hold]") {
    Wire wire;
    KeyboardInput input;
    input.attach(sample_key_table(), wire.sender());
    input.set_break_hold(0ms);
    CHECK(input.key_press(press(Qt::Key_F12, XKB_F12)));
    CHECK(wire.events == std::vector<WireEvent>{{WireAction::break_down, 0}});
    input.key_release(release(Qt::Key_F12, XKB_F12));
    CHECK(wire.events ==
          std::vector<WireEvent>{{WireAction::break_down, 0}, {WireAction::break_up, 0}});
}

TEST_CASE("The hold comes from BEEBIUM_BREAK_HOLD_MS, none without it or past understanding",
          "[keyboard][break][hold]") {
    CHECK(break_hold_from(nullptr) == 0ms);
    CHECK(break_hold_from("0") == 0ms);
    CHECK(break_hold_from("400") == 400ms);
    CHECK(break_hold_from("") == 0ms);
    CHECK(break_hold_from("soon") == 0ms);
    CHECK(break_hold_from("-5") == 0ms);
    CHECK(break_hold_from("100ms") == 0ms);
}
