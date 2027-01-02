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

#ifndef BEEBIUM_LINUX_APP_CONFIGURATION_SLOT_LABELS_HPP
#define BEEBIUM_LINUX_APP_CONFIGURATION_SLOT_LABELS_HPP

#include <QString>
#include <QStringList>

#include <string>

namespace beebium::linux_client {

class NewMachineDialog;

constexpr int SIDEWAYS_SLOTS = 16;

// A fitted ROM's title as the Memory section shows it: the library's title,
// a set's part, the title from the ROM's header (describe-rom, asked for
// once), else the image's file name.
QString rom_title(NewMachineDialog& dialog, const std::string& image_uri);

// What the draft puts in each of the sixteen sideways slots, as "<n>:
// <contents>" (client specification 5.11): a ROM by its title, RAM by the
// title of the image preloaded into it, else "Sideways RAM", "Cartridge" for
// a cartridge socket's slot that holds nothing, "Empty" for nothing.
QStringList slot_labels(NewMachineDialog& dialog);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_CONFIGURATION_SLOT_LABELS_HPP
