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

#include "app/DisplayCursor.hpp"

#include <utility>

namespace beebium::linux_client {

void DisplayCursor::set_host_pointer(std::unique_ptr<HostPointer> host_pointer) {
    host_pointer_ = std::move(host_pointer);
    applied_ = false;
    apply();
    if (host_pointer_ && text_) {
        host_pointer_->set_text_cursor(true);
    }
}

void DisplayCursor::set_text_cursor(bool on) {
    if (on == text_) {
        return;
    }
    text_ = on;
    if (host_pointer_) {
        host_pointer_->set_text_cursor(on);
    }
}

void DisplayCursor::hide_for_rest(bool hide) {
    resting_ = hide;
    apply();
}

void DisplayCursor::hide_for_guest(bool hide) {
    guests_ = hide;
    apply();
}

void DisplayCursor::apply() {
    if (host_pointer_ && hidden() != applied_) {
        applied_ = hidden();
        host_pointer_->set_hidden(applied_);
    }
}

}  // namespace beebium::linux_client
