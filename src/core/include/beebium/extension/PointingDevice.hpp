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

#ifndef BEEBIUM_EXTENSION_POINTING_DEVICE_HPP
#define BEEBIUM_EXTENSION_POINTING_DEVICE_HPP

#include "Export.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace beebium {

struct PointingDeviceButton {
    std::string_view id;            // stable 7-bit ASCII, fixed by the device: "execute"
    std::string_view display_name;  // "Execute"
};

// The counts a pointing device has yet to pass to the guest, per axis.
struct PointerCounts {
    int32_t x;
    int32_t y;
};

// A mouse or a tracker ball: something that reports motion, not position, and
// has buttons. Unlike a Controller, whose controls are absolute values, it is
// moved by a number of counts, positive to the right and upwards.
//
// Every member is called on gRPC threads; the device keeps what they set in
// atomics for its port seam (UserPortDevice) to read on the emulation thread.
struct BEEBIUM_EXT_API PointingDevice {
    virtual ~PointingDevice() = default;

    // The extension instance id, as PeripheralExtensionService names it.
    virtual std::string_view device_id() const = 0;
    // What a user calls it: "AMX Mouse".
    virtual std::string_view display_name() const = 0;
    // Every button, in the device's order, left to right.
    virtual std::span<const PointingDeviceButton> buttons() const = 0;

    // Move by this many counts. Motion the device cannot keep up with is
    // dropped, not saved for later.
    virtual void move(int32_t dx_counts, int32_t dy_counts) = 0;

    // Throws std::invalid_argument, with a sentence naming the id, for a
    // button the device does not have.
    virtual void set_button(std::string_view id, bool pressed) = 0;

    virtual PointerCounts owed() const = 0;
    // The most counts an axis passes to the guest in a second.
    virtual double counts_per_second() const = 0;
};

}  // namespace beebium

#endif  // BEEBIUM_EXTENSION_POINTING_DEVICE_HPP
