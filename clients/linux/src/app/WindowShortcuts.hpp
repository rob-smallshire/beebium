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

#ifndef BEEBIUM_LINUX_APP_WINDOW_SHORTCUTS_HPP
#define BEEBIUM_LINUX_APP_WINDOW_SHORTCUTS_HPP

#include <QKeySequence>
#include <QList>

#include <span>
#include <string>
#include <string_view>
#include <vector>

class QAction;

namespace beebium::linux_client {

// The machine window's shortcuts, as data (#376). The BBC Micro has Ctrl
// and Shift but no Alt or Meta, so every form carries Alt or Meta, none is
// on Ctrl or Shift alone or a bare key, and no two actions share one: the
// keys the machine can be sent stay its own. Each action has a Meta form,
// Meta playing the part of the macOS client's Command, and most another,
// a Ctrl+Alt form, or for the copies of the screen's text an Alt form, the
// selection's base (#343).
//
// The table is Linux's. Another platform supplies its own of this shape
// with forms of its own: Windows cannot rely on the Ctrl+Alt forms, since
// AltGr is Ctrl+Alt there and types a character on many layouts.

// Which of an action's two forms a menu shows, Qt showing only the first.
enum class FormOrder {
    session,    // Meta first on the Raspberry Pi Desktop and labwc, the other elsewhere
    selection,  // Meta first where the window manager takes the Alt drag, Alt elsewhere
    single,     // one form
};

struct WindowShortcut {
    std::string_view id;
    std::string_view meta_form;   // Qt portable text
    std::string_view other_form;  // empty for a single form
    FormOrder order;
};

std::span<const WindowShortcut> window_shortcuts();
// The entry for `id`; every id build_menus asks for is in the table.
const WindowShortcut& window_shortcut(std::string_view id);

// What is wrong with a table, one sentence each: a form without Alt or
// Meta, a bare key, a form that does not parse, a form two actions share,
// an id twice. Empty for a good table; window_shortcuts() is one.
std::vector<std::string> window_shortcut_violations(std::span<const WindowShortcut> table);

// An action's forms, the one the menu shows first, for the given session.
QList<QKeySequence> ordered_forms(const WindowShortcut& shortcut, bool session_meta_first,
                                  bool selection_meta_first);
// Bind `action` to the entry's forms, ordered for this process's session.
void apply_window_shortcut(QAction* action, std::string_view id);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_WINDOW_SHORTCUTS_HPP
