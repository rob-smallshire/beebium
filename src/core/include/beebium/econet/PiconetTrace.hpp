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

// The timed trace of an Econet reached through a Piconet, on stderr when the
// environment variable BEEBIUM_PICONET_TRACE is set. PiconetBackend writes to it
// from the plugin, FourWayHandshake and Mc6854 from the server; those two serve
// AUN as well, and are traced there too. Each record is one line,
//
//     piconet-trace 2027-01-01T15:17:03.123456Z <what happened>
//
// with the time of the event itself, which may be earlier than the line's place
// in the output: several threads write here.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <string>
#include <string_view>

namespace beebium::piconet_trace {

using Clock = std::chrono::system_clock;

inline bool enabled() {
    static const bool on = std::getenv("BEEBIUM_PICONET_TRACE") != nullptr;
    return on;
}

// UTC, to the microsecond.
inline std::string timestamp(Clock::time_point when) {
    const auto since_epoch =
        std::chrono::duration_cast<std::chrono::microseconds>(when.time_since_epoch()).count();
    const auto seconds = static_cast<std::time_t>(since_epoch / 1000000);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    char date[32];
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &utc);
    char micros[16];
    std::snprintf(micros, sizeof(micros), ".%06dZ", static_cast<int>(since_epoch % 1000000));
    return std::string(date) + micros;
}

// Written in one piece, so that records from different threads do not mix.
inline void record(Clock::time_point when, std::string_view what) {
    std::string line = "piconet-trace " + timestamp(when) + " ";
    line.append(what).append("\n");
    std::cerr << line;
}

// "0.254": a station as its network and its number.
inline std::string station(std::uint8_t net, std::uint8_t stn) {
    return std::to_string(net) + "." + std::to_string(stn);
}

// "0x99"
inline std::string hex(std::uint8_t value) {
    char text[8];
    std::snprintf(text, sizeof(text), "0x%02x", static_cast<unsigned>(value));
    return text;
}

}  // namespace beebium::piconet_trace
