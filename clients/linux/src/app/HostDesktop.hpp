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

#ifndef BEEBIUM_LINUX_APP_HOST_DESKTOP_HPP
#define BEEBIUM_LINUX_APP_HOST_DESKTOP_HPP

#include "keyboard/BbcKeyTable.hpp"
#include "keyboard/MappingFile.hpp"

#include <QKeyCombination>
#include <QString>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace beebium::linux_client {

// What the host desktop does with the keyboard before this client sees it
// (#376): the desktop family, the chords its defaults take, and the
// modifier its window manager takes for a drag. The facts are each
// desktop's shipped defaults, read from its packages, each entry carrying
// where it came from; a user's own bindings are not known here.

enum class DisplayServer { unknown, x11, wayland };

// From Qt's platform plugin name ("xcb", "wayland"), else XDG_SESSION_TYPE.
DisplayServer display_server(const QString& platform_name, const QString& xdg_session_type);
// The same, for this process.
DisplayServer display_server();
std::string_view display_server_name(DisplayServer server);

enum class DesktopFamily {
    unknown,  // only the chords every Linux desktop has
    gnome,
    ubuntu,   // GNOME with Ubuntu's overrides
    plasma_5,
    plasma_6,
    cinnamon,
    mate,
    xfce,
    labwc,                 // labwc with its own defaults, not the Raspberry Pi Desktop
    raspberry_pi_desktop,  // rpd-labwc; its X session, rpd-x, is unknown
};

// Every family but unknown.
std::span<const DesktopFamily> known_desktop_families();
// The family's name in the reserved tables: "gnome", "plasma-6", ...
std::string_view desktop_family_name(DesktopFamily family);

// From the session's variables: XDG_CURRENT_DESKTOP (a colon-separated
// list), DESKTOP_SESSION, XDG_SESSION_DESKTOP and KDE_SESSION_VERSION.
DesktopFamily desktop_family(const QString& xdg_current_desktop, const QString& desktop_session,
                             const QString& xdg_session_desktop,
                             const QString& kde_session_version);
// The same, from this process's environment.
DesktopFamily desktop_family();

// Whether the session is the Raspberry Pi Desktop, or another desktop on
// labwc or wlroots, which leave Meta with a letter free: DESKTOP_SESSION or
// XDG_SESSION_DESKTOP starting "rpd-" (rpd-labwc, rpd-x), or
// XDG_CURRENT_DESKTOP naming labwc or wlroots. A process started outside the
// session, over ssh say, sees none of these, so the installed Raspberry Pi
// Desktop session (`rpd_session_installed`) decides then. The menus show an
// action's Meta form first there (Shortcuts.hpp).
bool raspberry_pi_desktop_session(const QString& desktop_session,
                                  const QString& xdg_session_desktop,
                                  const QString& xdg_current_desktop,
                                  bool rpd_session_installed);
// The same, from this process's environment and the installed sessions.
bool raspberry_pi_desktop_session();

// A chord a desktop's defaults take. `chord` is Qt portable text as the
// desktop names it ("Alt+~"); `family` is a family's name or "any", for
// every Linux desktop.
struct ReservedChord {
    std::string_view family;
    std::string_view chord;
    std::string_view what;    // the desktop's own name for the binding
    std::string_view source;  // package and version, and the file or setting
};

// The whole table.
std::span<const ReservedChord> reserved_chords();
// The chords a family takes, those of every desktop included.
std::vector<ReservedChord> reserved_chords(DesktopFamily family);

// The modifier with which a family's window manager takes a pointer drag,
// to move a window: none for unknown.
struct ReservedDrag {
    DesktopFamily family;
    Qt::KeyboardModifier modifier;
    std::string_view source;
};
std::span<const ReservedDrag> reserved_drags();
std::optional<Qt::KeyboardModifier> reserved_drag_modifier(DesktopFamily family);

// Whether the copies of the screen's text show their Meta form first
// (#343): where the window manager takes the Alt drag, so the Meta drag is
// the selection's; elsewhere Alt. Both forms are bound everywhere.
bool selection_meta_first(DesktopFamily family);
// From XDG_CURRENT_DESKTOP alone.
bool selection_meta_first(const QString& xdg_current_desktop);
// The same, for this process's session.
bool selection_meta_first();

// A chord as a key and modifiers, the key as on a US layout with Shift
// made a modifier: "Alt+~" is Alt+Shift+`, "Alt+Shift+Backtab" is
// Alt+Shift+Tab, "Meta+*" is Meta+Shift+8. Keypad keys are left as Qt
// gives them. An empty or multi-chord text gives nullopt.
std::optional<QKeyCombination> chord_combination(QStringView portable_text);
// A chord in Qt portable text, from a combination in that form.
QString chord_text(QKeyCombination combination);

// A chord the machine can receive under a mapping, on this client: a host
// key, by W3C code, with host modifiers, that resolves to a BBC key or to
// Break.
struct MachineChord {
    QKeyCombination chord;  // as chord_combination gives it
    std::string code;       // the W3C code
    HostModifiers modifiers = 0;
    bool is_break = false;
    std::string bbc;        // what the machine gets: "Ctrl-Break", "f1 with CTRL", ...
};

// Every chord the machine receives under `mapping` with `table` as its
// catalogue: each key of a PC keyboard with no modifier, Shift, Ctrl and
// Ctrl+Shift, and with each applying entry's own modifiers, typed on a US
// layout.
std::vector<MachineChord> machine_chords(const MappingFile& mapping, const BbcKeyTable& table);

// A machine chord a family takes, with what the family does with it.
struct LostChord {
    MachineChord machine;
    ReservedChord reserved;
};
std::vector<LostChord> lost_chords(const std::vector<MachineChord>& chords, DesktopFamily family);

// The start-up diagnostic: one line naming the family and display server
// and each chord of the mapping the family takes, and what for; with a
// second line if no Break chord is left. Empty for unknown, or with
// nothing lost.
std::vector<std::string> desktop_chord_report(const MappingFile& mapping, const BbcKeyTable& table,
                                              DesktopFamily family, DisplayServer server);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_HOST_DESKTOP_HPP
