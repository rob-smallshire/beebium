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

#ifndef BEEBIUM_LINUX_APP_SELECTION_INPUT_HPP
#define BEEBIUM_LINUX_APP_SELECTION_INPUT_HPP

#include "app/SelectionCoordinator.hpp"
#include "keyboard/MappingFile.hpp"

#include <Qt>

#include <functional>

class QKeyEvent;
class QMouseEvent;

namespace beebium::linux_client {

class KeyboardInput;

// The display's mouse and keys as a screen text selection reads them
// (client specification 6.5). A plain drag is the machine's (a pointing
// device), so a selection starts on a drag with Alt or Meta held. Desktops
// differ over which of the two drags moves the window, and the window never
// sees the one its desktop takes, so either is the base (#343). Shift
// qualifies anywhere, Alt and Meta together columns, Shift winning; Ctrl
// qualifies nothing. The modifiers are read afresh from
// each event, never remembered from presses and releases, so a release
// that went elsewhere cannot leave a qualifier behind. Once the drag has
// begun the modifiers are the selection's and never reach the machine.
// Escape or a plain click ends it.

HostModifiers host_modifiers(Qt::KeyboardModifiers modifiers);

// The modifiers held once this key event has happened: a modifier key's
// own flag set by its press and cleared by its release, whatever the
// platform put in the event; any other key's as the event carries them.
Qt::KeyboardModifiers live_modifiers(const QKeyEvent& event);

// Whether a drag with these modifiers starts a selection.
bool starts_selection(HostModifiers held);

Interpretation interpretation_for(HostModifiers held);

// In Select Screen Text (#343) a plain drag selects, so the qualifiers
// shift by one: none for rows, Shift for anywhere, Alt or Meta for columns,
// Shift winning, as the copies' own modifiers read.
Interpretation text_mode_interpretation_for(HostModifiers held);

class SelectionInput {
public:
    using Presentation = std::function<ScreenPresentation()>;

    SelectionInput(SelectionCoordinator& coordinator, KeyboardInput& keyboard,
                   Presentation presentation);

    // Each true when the event was the selection's, and goes no further.
    bool mouse_press(const QMouseEvent& event);
    bool mouse_move(const QMouseEvent& event);
    bool mouse_release(const QMouseEvent& event);
    bool key_press(const QKeyEvent& event);
    bool key_release(const QKeyEvent& event);

    bool dragging() const { return dragging_; }

    // Edit > Select Screen Text (#343): while on, every left drag over the
    // display selects, any other button and every key are nobody's, and
    // Escape ends the mode with its selection. Entering it lets go of the
    // keys the machine holds. Switched off, a selection stays to be copied.
    void set_text_mode(bool on);
    bool text_mode() const { return text_mode_; }
    // The mode ended of its own accord (Escape), not by set_text_mode.
    void on_text_mode_ended(std::function<void()> ended) { text_mode_ended_ = std::move(ended); }

private:
    void requalify(Qt::KeyboardModifiers held);
    Interpretation interpretation(HostModifiers held) const;

    SelectionCoordinator& coordinator_;
    KeyboardInput& keyboard_;
    Presentation presentation_;
    bool dragging_ = false;
    bool text_mode_ = false;
    std::function<void()> text_mode_ended_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_SELECTION_INPUT_HPP
