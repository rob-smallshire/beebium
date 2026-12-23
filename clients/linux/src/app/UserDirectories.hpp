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

#ifndef BEEBIUM_LINUX_APP_USER_DIRECTORIES_HPP
#define BEEBIUM_LINUX_APP_USER_DIRECTORIES_HPP

#include <QString>

namespace beebium::linux_client {

// The suite's per-user root, found as the server finds it
// (user_state_base_dirpath), holds the server's files at its top level and a
// tree per client under clients/; this client writes only its own,
// clients/gui, and its cache is the same path under the XDG cache root
// (#374). The server's files are reached by its RPCs and its CLI, never
// directly. None is named after the Qt application name,
// which is capitalised for the window and the desktop entry.
inline const QString SUITE_DIRNAME = QStringLiteral("beebium");
inline const QString CLIENTS_DIRNAME = QStringLiteral("clients");
inline const QString CLIENT_DIRNAME = QStringLiteral("gui");
inline const QString SETTINGS_FILENAME = QStringLiteral("settings.conf");
inline const QString KEYBOARD_MAPPINGS_DIRNAME = QStringLiteral("keyboard-mappings");
// The names an earlier client used, from the Qt application name.
inline const QString OLD_USER_DIRNAME = QStringLiteral("Beebium");
inline const QString OLD_SETTINGS_FILENAME = QStringLiteral("Beebium.conf");
inline const QString OLD_CACHE_DIRNAME = QStringLiteral("Beebium");

// The suite root: BEEBIUM_USER_DIRPATH, the whole of it, when set; else
// $XDG_CONFIG_HOME/beebium; else ~/.config/beebium.
QString suite_config_dirpath();
// This client's own tree in it: <suite>/clients/gui.
QString client_config_dirpath();
// $XDG_CACHE_HOME/beebium/clients/gui, else ~/.cache/beebium/clients/gui.
QString client_cache_dirpath();
// settings.conf in this client's tree.
QString settings_filepath();

// Before any setting is read: folds the client's files left under the
// capitalised name into this client's own trees. The settings file, the
// keyboard mappings and the whole cache move; a file already at its new name
// wins and the old one stays, logged; anything else stays where it is, and an
// old directory is removed only when emptied. Nothing is done where the old
// name and the suite root are one directory, nor when BEEBIUM_USER_DIRPATH
// places the tree elsewhere.
void coalesce_user_directories();

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_USER_DIRECTORIES_HPP
