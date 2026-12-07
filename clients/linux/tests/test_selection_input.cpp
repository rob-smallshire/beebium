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

// The display's mouse and keys as a screen text selection reads them
// (client specification 6.5): the chord that starts one, the qualifiers
// that choose its interpretation during the drag and after, the
// modifiers kept from the machine, and Escape or a plain click to end it.

#include "app/KeyboardInput.hpp"
#include "app/SelectionInput.hpp"

#include "SampleKeyTable.hpp"
#include "SelectionFakes.hpp"

#include <QKeyEvent>
#include <QMouseEvent>

#include <catch2/catch_test_macros.hpp>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

constexpr quint32 XKB_LEFT_SHIFT = 42 + 8;
constexpr quint32 XKB_LEFT_ALT = 56 + 8;
constexpr quint32 XKB_ESCAPE = 1 + 8;
constexpr quint32 XKB_A = 30 + 8;

QMouseEvent mouse(QEvent::Type type, ViewPoint point, Qt::KeyboardModifiers modifiers,
                  Qt::MouseButton button = Qt::LeftButton) {
    const QPointF position(point.x, point.y);
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : button;
    return QMouseEvent(type, position, position, position, button, buttons, modifiers);
}

QKeyEvent key(QEvent::Type type, int qt_key, quint32 scan_code,
              Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    return QKeyEvent(type, qt_key, modifiers, scan_code, 0, 0);
}

struct Wire {
    std::vector<WireEvent> events;
    KeyboardInput::Sender sender() {
        return [this](const std::vector<WireEvent>& sent) {
            events.insert(events.end(), sent.begin(), sent.end());
        };
    }
};

struct Rig {
    Fakes fakes;
    Wire wire;
    KeyboardInput keyboard;
    std::unique_ptr<SelectionCoordinator> coordinator;
    std::unique_ptr<SelectionInput> input;

    Rig() {
        keyboard.attach(sample_key_table(), wire.sender());
        SelectionServices services = fakes.services();
        services.release_machine_keys = [this] {
            ++fakes.keys_released;
            keyboard.yield_to_window();
        };
        coordinator = std::make_unique<SelectionCoordinator>(std::move(services));
        input = std::make_unique<SelectionInput>(*coordinator, keyboard, [] { return filling(); });
    }
};

constexpr quint32 XKB_LEFT_META = 125 + 8;

}  // namespace

TEST_CASE("Alt or Meta starts a selection, whatever else is held; nothing else does",
          "[selection][input]") {
    CHECK(starts_selection(MODIFIER_ALT));
    CHECK(starts_selection(MODIFIER_META));
    CHECK(starts_selection(MODIFIER_ALT | MODIFIER_META));
    CHECK(starts_selection(MODIFIER_ALT | MODIFIER_SHIFT));
    CHECK(starts_selection(MODIFIER_SHIFT | MODIFIER_META));
    CHECK_FALSE(starts_selection(0));
    CHECK_FALSE(starts_selection(MODIFIER_CONTROL));
    CHECK_FALSE(starts_selection(MODIFIER_SHIFT));
    CHECK_FALSE(starts_selection(MODIFIER_CONTROL | MODIFIER_SHIFT));
}

TEST_CASE("Shift qualifies anywhere, Alt and Meta together columns, Shift winning",
          "[selection][input]") {
    CHECK(interpretation_for(0) == Interpretation::rows);
    CHECK(interpretation_for(MODIFIER_ALT) == Interpretation::rows);
    CHECK(interpretation_for(MODIFIER_META) == Interpretation::rows);
    CHECK(interpretation_for(MODIFIER_CONTROL) == Interpretation::rows);
    CHECK(interpretation_for(MODIFIER_ALT | MODIFIER_META) == Interpretation::columns);
    CHECK(interpretation_for(MODIFIER_SHIFT) == Interpretation::anywhere);
    CHECK(interpretation_for(MODIFIER_ALT | MODIFIER_SHIFT) == Interpretation::anywhere);
    CHECK(interpretation_for(MODIFIER_META | MODIFIER_SHIFT) == Interpretation::anywhere);
    CHECK(interpretation_for(MODIFIER_ALT | MODIFIER_SHIFT | MODIFIER_META) ==
          Interpretation::anywhere);
}

TEST_CASE("A modifier key's own event counts it down on press and up on release",
          "[selection][input]") {
    // Platforms differ over whether a modifier key's event carries its own
    // flag; the key itself decides.
    CHECK(live_modifiers(key(QEvent::KeyPress, Qt::Key_Meta, XKB_LEFT_META)) == Qt::MetaModifier);
    CHECK(live_modifiers(key(QEvent::KeyPress, Qt::Key_Meta, XKB_LEFT_META, Qt::MetaModifier)) ==
          Qt::MetaModifier);
    CHECK(live_modifiers(key(QEvent::KeyRelease, Qt::Key_Meta, XKB_LEFT_META, Qt::MetaModifier)) ==
          Qt::NoModifier);
    CHECK(live_modifiers(key(QEvent::KeyRelease, Qt::Key_Shift, XKB_LEFT_SHIFT,
                             Qt::ShiftModifier | Qt::AltModifier)) == Qt::AltModifier);
    CHECK(live_modifiers(key(QEvent::KeyPress, Qt::Key_Super_L, XKB_LEFT_META)) ==
          Qt::MetaModifier);
    // Any other key: as the event says.
    CHECK(live_modifiers(key(QEvent::KeyPress, Qt::Key_A, XKB_A, Qt::AltModifier)) ==
          Qt::AltModifier);
}

TEST_CASE("A plain drag is the machine's, and so is a Ctrl or Shift drag", "[selection][input]") {
    Rig rig;
    for (const Qt::KeyboardModifiers modifiers :
         {Qt::KeyboardModifiers(Qt::NoModifier), Qt::KeyboardModifiers(Qt::ControlModifier),
          Qt::KeyboardModifiers(Qt::ShiftModifier)}) {
        CHECK_FALSE(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.5, 0.5), modifiers)));
    }
    CHECK_FALSE(rig.coordinator->selecting());
    CHECK_FALSE(rig.input->mouse_move(mouse(QEvent::MouseMove, at(0.6, 0.6), Qt::NoModifier)));
}

TEST_CASE("A Meta drag selects as an Alt drag does, where the desktop leaves it free (#343)",
          "[selection][input]") {
    Rig rig;
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::MetaModifier)));
    CHECK(rig.coordinator->selecting());
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.input->mouse_move(
        mouse(QEvent::MouseMove, at(0.5, 0.5), Qt::MetaModifier | Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::anywhere);
    CHECK(rig.input->mouse_move(
        mouse(QEvent::MouseMove, at(0.6, 0.6), Qt::MetaModifier | Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::columns);
    CHECK(rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.6, 0.6), Qt::MetaModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    // Nothing reached the machine.
    CHECK(rig.wire.events.empty());
}

TEST_CASE("An Alt drag selects rows; Meta beside it columns, Shift anywhere, as held now",
          "[selection][input]") {
    Rig rig;
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier)));
    CHECK(rig.coordinator->selecting());
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.input->mouse_move(
        mouse(QEvent::MouseMove, at(0.5, 0.5), Qt::AltModifier | Qt::MetaModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::columns);
    CHECK(rig.input->mouse_move(mouse(QEvent::MouseMove, at(0.6, 0.6),
                                      Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::anywhere);
    CHECK(rig.coordinator->focus().x > rig.coordinator->anchor().x);
    CHECK(rig.input->mouse_move(mouse(QEvent::MouseMove, at(0.7, 0.7), Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
}

TEST_CASE("An Alt drag with Meta from the start selects columns", "[selection][input]") {
    Rig rig;
    CHECK(rig.input->mouse_press(
        mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier | Qt::MetaModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::columns);
}

TEST_CASE("A drag outside the picture starts nothing and is the machine's", "[selection][input]") {
    Rig rig;
    rig.input = std::make_unique<SelectionInput>(*rig.coordinator, rig.keyboard,
                                                 [] { return filling(2000, 1000); });
    CHECK_FALSE(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, {10, 500}, Qt::AltModifier)));
    CHECK_FALSE(rig.coordinator->selecting());
}

TEST_CASE("Beginning lets go of the SHIFT that reached the machine before Alt",
          "[selection][input]") {
    Rig rig;
    rig.keyboard.key_press(key(QEvent::KeyPress, Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier));
    REQUIRE_FALSE(rig.keyboard.held_keys().empty());
    rig.input->mouse_press(
        mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier | Qt::ShiftModifier));
    CHECK(rig.keyboard.held_keys().empty());
    CHECK(rig.fakes.keys_released == 1);
}

TEST_CASE("After release the qualifiers held now preview the reading, Alt none",
          "[selection][input]") {
    Rig rig;
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier));
    rig.input->mouse_move(mouse(QEvent::MouseMove, at(0.6, 0.6), Qt::AltModifier));
    CHECK(rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.6, 0.6), Qt::AltModifier)));
    CHECK(rig.coordinator->selecting());
    rig.fakes.drain();
    rig.wire.events.clear();

    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Alt, XKB_LEFT_ALT, Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    // Meta alone is the base, as Alt is: rows.
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Meta, XKB_LEFT_META, Qt::MetaModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Alt, XKB_LEFT_ALT, Qt::MetaModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::columns);
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Shift, XKB_LEFT_SHIFT,
                                   Qt::MetaModifier | Qt::AltModifier | Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::anywhere);
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Shift, XKB_LEFT_SHIFT,
                                     Qt::MetaModifier | Qt::AltModifier | Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::columns);
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Alt, XKB_LEFT_ALT,
                                     Qt::MetaModifier | Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Meta, XKB_LEFT_META, Qt::MetaModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    // Alt tapped: still rows, both ways.
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Alt, XKB_LEFT_ALT, Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Alt, XKB_LEFT_ALT, Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    // None of it reached the machine.
    CHECK(rig.wire.events.empty());
}

TEST_CASE("A qualifier whose release went elsewhere ends with the next event",
          "[selection][input]") {
    Rig rig;
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier));
    rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.6, 0.6), Qt::AltModifier));
    CHECK(rig.input->key_press(
        key(QEvent::KeyPress, Qt::Key_Meta, XKB_LEFT_META, Qt::AltModifier | Qt::MetaModifier)));
    REQUIRE(rig.coordinator->interpretation() == Interpretation::columns);
    // Alt's and Meta's releases were never seen; the next key's flags say
    // they are up.
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::anywhere);
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
}

TEST_CASE("Other keys still reach the machine during a selection", "[selection][input]") {
    Rig rig;
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier));
    CHECK_FALSE(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_A, XKB_A)));
}

TEST_CASE("Escape ends the selection and never reaches the machine", "[selection][input]") {
    Rig rig;
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier));
    rig.fakes.drain();
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Escape, XKB_ESCAPE)));
    CHECK_FALSE(rig.coordinator->selecting());
    CHECK(rig.fakes.released == std::vector<std::uint64_t>{42});
    CHECK(rig.fakes.resumed == 1);
    // With no selection, Escape is the machine's again.
    CHECK_FALSE(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Escape, XKB_ESCAPE)));
}

TEST_CASE("A plain click ends the selection and is not the machine's", "[selection][input]") {
    Rig rig;
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier));
    rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.2, 0.2), Qt::AltModifier));
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.5, 0.5), Qt::NoModifier)));
    CHECK_FALSE(rig.coordinator->selecting());
    // The next plain click is the machine's.
    CHECK_FALSE(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.5, 0.5), Qt::NoModifier)));
}

TEST_CASE("A second Alt drag starts afresh", "[selection][input]") {
    Rig rig;
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::AltModifier));
    rig.fakes.drain();
    rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.3, 0.3), Qt::AltModifier));
    rig.fakes.next_hold = 43;
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.6, 0.6), Qt::AltModifier)));
    rig.fakes.drain();
    CHECK(rig.fakes.released == std::vector<std::uint64_t>{42});
    CHECK(rig.coordinator->hold_id() == std::uint64_t{43});
}

// --- Edit > Select Screen Text (#343) -------------------------------------------------

TEST_CASE("In Select Screen Text no qualifier is needed: Shift anywhere, Alt or Meta columns",
          "[selection][input][mode]") {
    CHECK(text_mode_interpretation_for(0) == Interpretation::rows);
    CHECK(text_mode_interpretation_for(MODIFIER_CONTROL) == Interpretation::rows);
    CHECK(text_mode_interpretation_for(MODIFIER_SHIFT) == Interpretation::anywhere);
    CHECK(text_mode_interpretation_for(MODIFIER_ALT) == Interpretation::columns);
    CHECK(text_mode_interpretation_for(MODIFIER_META) == Interpretation::columns);
    CHECK(text_mode_interpretation_for(MODIFIER_ALT | MODIFIER_META) == Interpretation::columns);
    CHECK(text_mode_interpretation_for(MODIFIER_META | MODIFIER_SHIFT) == Interpretation::anywhere);
}

TEST_CASE("In Select Screen Text a plain drag selects, and the qualifiers read as the mode's",
          "[selection][input][mode]") {
    Rig rig;
    rig.input->set_text_mode(true);
    CHECK(rig.input->text_mode());
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::NoModifier)));
    CHECK(rig.coordinator->selecting());
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.input->mouse_move(mouse(QEvent::MouseMove, at(0.5, 0.5), Qt::AltModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::columns);
    CHECK(rig.input->mouse_move(mouse(QEvent::MouseMove, at(0.6, 0.6), Qt::ShiftModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::anywhere);
    CHECK(rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.6, 0.6), Qt::NoModifier)));
    CHECK(rig.coordinator->interpretation() == Interpretation::rows);
    CHECK(rig.coordinator->selecting());
    // A plain press starts afresh rather than giving the machine back.
    rig.fakes.drain();
    rig.fakes.next_hold = 43;
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.7, 0.7), Qt::NoModifier)));
    CHECK(rig.coordinator->selecting());
    // Any other button is not the machine's either.
    CHECK(rig.input->mouse_press(
        mouse(QEvent::MouseButtonPress, at(0.7, 0.7), Qt::NoModifier, Qt::RightButton)));
    CHECK(rig.wire.events.empty());
}

TEST_CASE("In Select Screen Text no key reaches the machine", "[selection][input][mode]") {
    Rig rig;
    rig.keyboard.key_press(key(QEvent::KeyPress, Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier));
    REQUIRE_FALSE(rig.keyboard.held_keys().empty());
    // Entering it lets go of what the machine was holding.
    rig.input->set_text_mode(true);
    CHECK(rig.keyboard.held_keys().empty());
    rig.wire.events.clear();
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_A, XKB_A)));
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_A, XKB_A)));
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier)));
    CHECK(rig.input->key_release(key(QEvent::KeyRelease, Qt::Key_Shift, XKB_LEFT_SHIFT, Qt::ShiftModifier)));
    CHECK(rig.wire.events.empty());
    // Left, keys are the machine's again.
    rig.input->set_text_mode(false);
    CHECK_FALSE(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_A, XKB_A)));
}

TEST_CASE("Escape ends Select Screen Text and its selection, and is not the machine's",
          "[selection][input][mode]") {
    Rig rig;
    int ended = 0;
    rig.input->on_text_mode_ended([&] { ++ended; });
    rig.input->set_text_mode(true);
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::NoModifier));
    rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.4, 0.4), Qt::NoModifier));
    rig.fakes.drain();
    CHECK(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Escape, XKB_ESCAPE)));
    CHECK(ended == 1);
    CHECK_FALSE(rig.input->text_mode());
    CHECK_FALSE(rig.coordinator->selecting());
    CHECK(rig.wire.events.empty());
    // With no selection and no mode, Escape is the machine's again.
    CHECK_FALSE(rig.input->key_press(key(QEvent::KeyPress, Qt::Key_Escape, XKB_ESCAPE)));
}

TEST_CASE("Select Screen Text switched off leaves its selection to copy", "[selection][input][mode]") {
    Rig rig;
    int ended = 0;
    rig.input->on_text_mode_ended([&] { ++ended; });
    rig.input->set_text_mode(true);
    rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.2, 0.2), Qt::NoModifier));
    rig.input->mouse_release(mouse(QEvent::MouseButtonRelease, at(0.4, 0.4), Qt::NoModifier));
    rig.input->set_text_mode(false);
    CHECK(ended == 0);  // told only of an end it made itself
    CHECK(rig.coordinator->selecting());
    // A plain click then gives the machine back, as after any selection.
    CHECK(rig.input->mouse_press(mouse(QEvent::MouseButtonPress, at(0.5, 0.5), Qt::NoModifier)));
    CHECK_FALSE(rig.coordinator->selecting());
}
