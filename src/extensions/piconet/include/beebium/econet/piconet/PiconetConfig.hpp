// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#pragma once

#include "beebium/econet/piconet/Constants.hpp"

#include <chrono>
#include <cstdint>
#include <string>

namespace beebium::piconet {

// Configuration for the Piconet backend, populated from CLI args or preset
// JSON before the backend is constructed. Lives in its own header so that
// ServerMain and PresetLoader can reference the type without pulling in
// PiconetBackend's heavier transitive includes (thread, atomic, termios).
struct PiconetConfig {
    std::string  device_path;                       // POSIX device path, e.g. /dev/tty.usbmodem101
    std::uint8_t initial_station = DEFAULT_STATION; // Station to send to the device at startup

    // How long a transmission may take, once the adapter has nothing before it
    // to finish, before its TX_RESULT is taken to be lost. Longer than the
    // firmware's slowest answer, 24.4s (see FourWayHandshake's
    // DELIVERY_REPORT_TIMEOUT), and shorter than that timeout, so that a lost
    // result is out of the way before the guest is told and tries again.
    std::chrono::milliseconds result_timeout{25000};
};

}  // namespace beebium::piconet
