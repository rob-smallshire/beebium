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

#ifndef BEEBIUM_LINUX_APP_WAYLAND_SHORTCUT_INHIBIT_HPP
#define BEEBIUM_LINUX_APP_WAYLAND_SHORTCUT_INHIBIT_HPP

#include "app/ShortcutInhibition.hpp"

class QWidget;

namespace beebium::linux_client {

// Whether this process can hold the desktop's shortcuts back (#377):
// not_wayland under X11 (or a build without Wayland), not_offered where the
// compositor does not advertise zwp_keyboard_shortcuts_inhibit_manager_v1,
// idle where it does. The global is bound once, on the first call; the GUI
// thread only.
InhibitionState shortcut_inhibition_available();

// Inhibitors for the surface of `widget`'s window, on Qt's seat. None while
// the window has no surface, or where the protocol is not available.
InhibitorFactory wayland_inhibitor_factory(QWidget* widget);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_WAYLAND_SHORTCUT_INHIBIT_HPP
