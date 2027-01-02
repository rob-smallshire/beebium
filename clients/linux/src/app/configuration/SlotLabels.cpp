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

#include "app/configuration/SlotLabels.hpp"

#include "app/NewMachineDialog.hpp"
#include "app/configuration/SectionWidgets.hpp"

#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>

#include <algorithm>

namespace beebium::linux_client {

using nlohmann::ordered_json;

QString rom_title(NewMachineDialog& dialog, const std::string& image_uri) {
    if (image_uri.empty()) {
        return QObject::tr("ROM (no image)");
    }
    const QString reference = QString::fromStdString(image_uri);
    if (const RomLibraryItem* item = find_rom(dialog.rom_library(), reference)) {
        return item->title;
    }
    // "<id>.<n>.rom", the file name the library gives a set's part n; part 1
    // reads as the set.
    static const QRegularExpression part_pattern(QStringLiteral("^(.+)\\.([1-9][0-9]*)\\.rom$"));
    const QRegularExpressionMatch match = part_pattern.match(reference);
    if (match.hasMatch()) {
        const RomLibraryItem* set = find_rom(dialog.rom_library(), match.captured(1));
        const int part = match.captured(2).toInt();
        if (set && set->is_set() && part <= set->parts) {
            return part == 1 ? set->title : QObject::tr("%1 part %2").arg(set->title).arg(part);
        }
    }
    const RomDescription* rom = dialog.rom_description(image_uri);
    const QString title = rom ? rom->display_title() : QString();
    return title.isEmpty() ? QFileInfo(path_of_uri(image_uri)).fileName() : title;
}

QStringList slot_labels(NewMachineDialog& dialog) {
    QStringList contents;
    for (int slot = 0; slot < SIDEWAYS_SLOTS; ++slot) {
        contents << QObject::tr("Empty");
    }
    const auto slots = dialog.draft().get("/sideways_bank/slots");
    if (slots && slots->is_array()) {
        for (const auto& entry : *slots) {
            const int slot = entry.value("slot", -1);
            if (slot < 0 || slot >= SIDEWAYS_SLOTS) {
                continue;
            }
            const std::string type = entry.value("type", std::string("empty"));
            const auto uri = entry.value("image_uri", ordered_json());
            if (type == "rom") {
                contents[slot] = rom_title(dialog, uri.is_string() ? uri.get<std::string>() : std::string());
            } else if (type == "ram") {
                contents[slot] = QObject::tr("Sideways RAM");
            }
        }
    }
    // A cartridge socket's slot is the cartridge's, whatever it holds.
    if (const auto& schema = dialog.schema()) {
        for (const SchemaSocket& socket : schema->sockets()) {
            if (socket.provided_by_point.empty()) {
                continue;
            }
            for (int slot : socket.slots) {
                if (slot >= 0 && slot < SIDEWAYS_SLOTS) {
                    contents[slot] = QObject::tr("Cartridge");
                }
            }
        }
    }
    QStringList labels;
    for (int slot = 0; slot < SIDEWAYS_SLOTS; ++slot) {
        labels << QStringLiteral("%1: %2").arg(slot).arg(contents[slot]);
    }
    return labels;
}

}  // namespace beebium::linux_client
