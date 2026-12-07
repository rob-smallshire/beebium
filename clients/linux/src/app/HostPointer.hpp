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

#ifndef BEEBIUM_LINUX_APP_HOST_POINTER_HPP
#define BEEBIUM_LINUX_APP_HOST_POINTER_HPP

namespace beebium::linux_client {

// The host's mouse cursor over a machine window's display: the one way the
// client touches the real one. Its production implementation is built into
// the program and not into the library the tests link
// (SystemHostPointer.cpp), so no test can reach a real cursor.
class HostPointer {
public:
    virtual ~HostPointer() = default;

    // Hidden or shown over the display alone; everywhere else it is always
    // the desktop's.
    virtual void set_hidden(bool hidden) = 0;
    // The text I-beam over the display while Select Screen Text is on
    // (#343), wherever it is shown; hidden wins.
    virtual void set_text_cursor(bool on) = 0;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_HOST_POINTER_HPP
