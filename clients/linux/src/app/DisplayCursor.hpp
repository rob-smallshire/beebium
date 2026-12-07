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

#ifndef BEEBIUM_LINUX_APP_DISPLAY_CURSOR_HPP
#define BEEBIUM_LINUX_APP_DISPLAY_CURSOR_HPP

#include "app/HostPointer.hpp"

#include <memory>

namespace beebium::linux_client {

// The one owner of the host cursor over a machine window's display. Each
// reason to hide it says so for itself, and it shows only when none does.
class DisplayCursor {
public:
    // Without one the cursor is left alone, as in every test that gives no
    // fake.
    void set_host_pointer(std::unique_ptr<HostPointer> host_pointer);

    // Immersive mode, with the mouse at rest (client specification 6.4).
    void hide_for_rest(bool hide);

    // The guest's own pointer is under the host's (15).
    void hide_for_guest(bool hide);

    bool hidden() const { return resting_ || guests_; }

    // Select Screen Text is on (#343): the I-beam, wherever it shows.
    void set_text_cursor(bool on);

private:
    void apply();

    std::unique_ptr<HostPointer> host_pointer_;
    bool resting_ = false;
    bool guests_ = false;
    bool applied_ = false;
    bool text_ = false;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_DISPLAY_CURSOR_HPP
