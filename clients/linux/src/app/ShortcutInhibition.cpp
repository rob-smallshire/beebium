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

#include "app/ShortcutInhibition.hpp"

#include <utility>

namespace beebium::linux_client {

std::string inhibition_sentence(InhibitionState state) {
    switch (state) {
    case InhibitionState::not_wayland:
        return "The desktop's shortcuts come first: this is not a Wayland session, so they "
               "cannot be held back.";
    case InhibitionState::not_offered:
        return "The desktop's shortcuts come first: the compositor does not offer to hold them "
               "back (keyboard-shortcuts-inhibit).";
    case InhibitionState::idle:
        return "The desktop's shortcuts are held back while the display has the keys and "
               "neither Alt nor Meta is down; not now.";
    case InhibitionState::requested:
        return "Asked the compositor to hold the desktop's shortcuts back; no answer yet.";
    case InhibitionState::active:
        return "The desktop's shortcuts are held back while the display has the keys, except "
               "with Alt or Meta.";
    case InhibitionState::turned_off:
        return "The compositor turned holding the desktop's shortcuts back off; it is asked "
               "again when the display regains the keys.";
    }
    return {};
}

ShortcutInhibition::ShortcutInhibition(InhibitionState available, InhibitorFactory factory)
    : offered_(available == InhibitionState::idle),
      factory_(std::move(factory)),
      state_(offered_ ? InhibitionState::idle : available),
      self_(std::make_shared<ShortcutInhibition*>(this)) {}

ShortcutInhibition::~ShortcutInhibition() {
    self_.reset();
    inhibitor_.reset();
}

void ShortcutInhibition::set_inputs(const InhibitionInputs& inputs) {
    // Regained: the focus, the window's activation, or Alt and Meta let go.
    // A compositor that turned the inhibitor off may be asked again.
    if ((inputs.display_focused && !inputs_.display_focused) ||
        (inputs.window_active && !inputs_.window_active) ||
        (!inputs.host_chord_held && inputs_.host_chord_held)) {
        turned_off_ = false;
    }
    inputs_ = inputs;
    update();
}

void ShortcutInhibition::set_display_focused(bool focused) {
    InhibitionInputs inputs = inputs_;
    inputs.display_focused = focused;
    set_inputs(inputs);
}

void ShortcutInhibition::set_window_active(bool active) {
    InhibitionInputs inputs = inputs_;
    inputs.window_active = active;
    set_inputs(inputs);
}

void ShortcutInhibition::set_live(bool live) {
    InhibitionInputs inputs = inputs_;
    inputs.live = live;
    set_inputs(inputs);
}

void ShortcutInhibition::set_host_chord_held(bool held) {
    InhibitionInputs inputs = inputs_;
    inputs.host_chord_held = held;
    set_inputs(inputs);
}

void ShortcutInhibition::update() {
    if (!offered_) {
        return;
    }
    const bool want = inputs_.display_focused && inputs_.window_active && inputs_.live &&
                      !inputs_.host_chord_held && !turned_off_;
    if (want && !inhibitor_) {
        const unsigned request = ++request_;
        std::weak_ptr<ShortcutInhibition*> self = self_;
        InhibitorEvents events;
        events.active = [self, request] {
            if (auto alive = self.lock()) {
                (*alive)->compositor_active(request);
            }
        };
        events.inactive = [self, request] {
            if (auto alive = self.lock()) {
                (*alive)->compositor_inactive(request);
            }
        };
        inhibitor_ = factory_ ? factory_(std::move(events)) : nullptr;
        set_state(inhibitor_ ? InhibitionState::requested : InhibitionState::idle);
        return;
    }
    if (!want) {
        inhibitor_.reset();
        set_state(turned_off_ ? InhibitionState::turned_off : InhibitionState::idle);
    }
}

void ShortcutInhibition::compositor_active(unsigned request) {
    if (request == request_ && inhibitor_) {
        set_state(InhibitionState::active);
    }
}

void ShortcutInhibition::compositor_inactive(unsigned request) {
    if (request != request_ || !inhibitor_) {
        return;
    }
    // Not fought: destroyed, and not asked again until regained.
    turned_off_ = true;
    inhibitor_.reset();
    set_state(InhibitionState::turned_off);
}

void ShortcutInhibition::set_state(InhibitionState state) {
    if (state == state_) {
        return;
    }
    state_ = state;
    if (changed_) {
        changed_(state);
    }
}

}  // namespace beebium::linux_client
