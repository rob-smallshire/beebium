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

#ifndef BEEBIUM_LINUX_APP_HOST_POINTER_STATE_HPP
#define BEEBIUM_LINUX_APP_HOST_POINTER_STATE_HPP

namespace beebium::linux_client {

// View > Host Pointer (client specification 15): whether the host cursor
// shows over the display while the machine has a pointing device.
enum class HostPointerState {
    // Never over the display, the guest's pointer under it or not.
    hidden,
    // Over the display only while the guest's pointer is apart from it.
    shown_when_apart,
    // Always over the display.
    shown,
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_HOST_POINTER_STATE_HPP
