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

#ifndef BEEBIUM_LINUX_APP_SHORTCUT_INHIBITION_HPP
#define BEEBIUM_LINUX_APP_SHORTCUT_INHIBITION_HPP

#include <functional>
#include <memory>
#include <string>

namespace beebium::linux_client {

// Holding the desktop's shortcuts back from a machine window (#377): on
// Wayland, a keyboard-shortcuts-inhibit request for the window's surface,
// so Ctrl+F1 and the like reach the machine rather than the desktop.
//
// The rule: an inhibitor is held while the display has the keyboard focus,
// its window is active, the machine is live, and neither Alt nor Meta is
// down. A BBC Micro has no Alt or Meta key, so a chord on either is never
// the machine's: Alt or Meta going down destroys the inhibitor, and the
// desktop sees Alt+Tab and Meta chords as it always does. Both up, and the
// rest still holding, it is requested again. A compositor that turns the
// inhibitor off (its `inactive` event) is not asked again until the
// display regains the focus, the window is activated again, or Alt or
// Meta is let go after being pressed.

// What holding back stands at, as the start-up diagnostic and the Keyboard
// sidebar say it.
enum class InhibitionState {
    not_wayland,  // an X11 session: nothing to ask
    not_offered,  // a Wayland compositor without the protocol (labwc, Weston)
    idle,         // offered, not requested now: the rule does not hold
    requested,    // requested, the compositor not yet answering
    active,       // the compositor holds its shortcuts back
    turned_off,   // the compositor turned it off; asked again on regaining
};

// The sentence for a state, for the diagnostic and the sidebar.
std::string inhibition_sentence(InhibitionState state);

// One inhibitor as requested of the compositor; destroying it destroys the
// request.
class ShortcutInhibitor {
public:
    virtual ~ShortcutInhibitor() = default;
};

// The compositor's answers to one inhibitor, called on the GUI thread.
struct InhibitorEvents {
    std::function<void()> active;
    std::function<void()> inactive;
};

// Makes an inhibitor for the window, or none if it cannot (no surface).
using InhibitorFactory = std::function<std::unique_ptr<ShortcutInhibitor>(InhibitorEvents)>;

// Everything the rule asks of the window, as it is now.
struct InhibitionInputs {
    bool display_focused = false;
    bool window_active = false;
    bool live = false;
    bool host_chord_held = false;  // Alt or Meta down, by the keys the display has seen
};

class ShortcutInhibition {
public:
    // `available`: not_wayland, not_offered, or idle where the compositor
    // offers the protocol; `factory` is used only in the last case.
    ShortcutInhibition(InhibitionState available, InhibitorFactory factory);
    ~ShortcutInhibition();

    ShortcutInhibition(const ShortcutInhibition&) = delete;
    ShortcutInhibition& operator=(const ShortcutInhibition&) = delete;

    // All at once, so the inhibitor is requested or destroyed once for a
    // change of several.
    void set_inputs(const InhibitionInputs& inputs);
    void set_display_focused(bool focused);
    void set_window_active(bool active);
    void set_live(bool live);
    void set_host_chord_held(bool held);

    InhibitionState state() const { return state_; }
    bool holding() const { return static_cast<bool>(inhibitor_); }

    // Told of every change of state.
    void on_state_changed(std::function<void(InhibitionState)> changed) {
        changed_ = std::move(changed);
    }

private:
    void update();
    void set_state(InhibitionState state);
    void compositor_active(unsigned request);
    void compositor_inactive(unsigned request);

    bool offered_;
    InhibitorFactory factory_;
    std::unique_ptr<ShortcutInhibitor> inhibitor_;
    // Each request numbered, so an answer to one already destroyed is
    // not taken for the current one's.
    unsigned request_ = 0;
    InhibitionInputs inputs_;
    bool turned_off_ = false;
    InhibitionState state_;
    std::function<void(InhibitionState)> changed_;
    // Callbacks given to inhibitors check this before touching `this`.
    std::shared_ptr<ShortcutInhibition*> self_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_SHORTCUT_INHIBITION_HPP
