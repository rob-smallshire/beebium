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

// Desktop palettes the client is checked against (#324): Raspberry Pi OS's
// dark theme as qt6ct gives it, and a GNOME-style dark Fusion palette.

#ifndef BEEBIUM_LINUX_TESTS_THEME_PALETTES_HPP
#define BEEBIUM_LINUX_TESTS_THEME_PALETTES_HPP

#include <QColor>
#include <QPalette>
#include <QStringList>

#include <array>
#include <cstddef>
#include <stdexcept>

namespace beebium::linux_client::testing {

// qt6ct's colour scheme order: one colour per role, as its .conf lists them.
inline constexpr std::array<QPalette::ColorRole, 22> QT6CT_ROLES{
    QPalette::WindowText, QPalette::Button,         QPalette::Light,         QPalette::Midlight,
    QPalette::Dark,       QPalette::Mid,            QPalette::Text,          QPalette::BrightText,
    QPalette::ButtonText, QPalette::Base,           QPalette::Window,        QPalette::Shadow,
    QPalette::Highlight,  QPalette::HighlightedText, QPalette::Link,         QPalette::LinkVisited,
    QPalette::AlternateBase, QPalette::NoRole,      QPalette::ToolTipBase,   QPalette::ToolTipText,
    QPalette::PlaceholderText, QPalette::Accent};

inline void set_group(QPalette& palette, QPalette::ColorGroup group, const char* colours) {
    const QStringList names = QString::fromLatin1(colours).split(QStringLiteral(", "));
    if (names.size() != static_cast<qsizetype>(QT6CT_ROLES.size())) {
        throw std::invalid_argument("a qt6ct colour group lists one colour per role");
    }
    for (std::size_t i = 0; i < QT6CT_ROLES.size(); ++i) {
        palette.setColor(group, QT6CT_ROLES[i], QColor::fromString(names[static_cast<qsizetype>(i)]));
    }
}

// Raspberry Pi OS's PiXonyx scheme (~/.config/qt6ct/colors/pixonyx.conf).
inline QPalette pixonyx() {
    QPalette palette;
    set_group(palette, QPalette::Active,
              "#ffe5e5e5, #ff4d4e4f, #ffdcdcdc, #ff5e5c5b, #ff646464, #ffe1e1e1, #ffe5e5e5, #ff0a0a0a, "
              "#ffe5e5e5, #ff505050, #ff424344, #ffe7e4e0, #ff76747C, #ffF6F5F4, #ff0986d3, #ffa70b06, "
              "#ff505050, #ffffffff, #ff787878, #ffffffff, #80000000, #ff76747C");
    set_group(palette, QPalette::Disabled,
              "#ffe0e0e0, #ff474849, #ffdcdcdc, #ff5e5c5b, #ff646464, #ffe1e1e1, #ff747170, #ffffffff, "
              "#ff747170, #ff505050, #ff424344, #ffe7e4e0, #ff76747C, #ffF6F5F4, #ff0986d3, #ffa70b06, "
              "#ff505050, #ffffffff, #ff787878, #ffffffff, #80000000, #ff76747C");
    set_group(palette, QPalette::Inactive,
              "#ff747170, #ff424344, #ffdcdcdc, #ff5e5c5b, #ff646464, #ffe1e1e1, #ffe5e5e5, #ff323232, "
              "#ff747170, #ff505050, #ff424344, #ffe7e4e0, #ff505050, #ffe5e5e5, #ff0986d3, #ffa70b06, "
              "#ff505050, #ffffffff, #ff787878, #ffffffff, #80000000, #ff76747C");
    return palette;
}

// Fusion with a dark surface, its other roles derived as Qt derives them,
// Adwaita-dark's blue for selection.
inline QPalette gnome_dark() {
    QPalette palette(QColor(0x35, 0x35, 0x35), QColor(0x2d, 0x2d, 0x2d));
    palette.setColor(QPalette::Base, QColor(0x1e, 0x1e, 0x1e));
    palette.setColor(QPalette::AlternateBase, QColor(0x26, 0x26, 0x26));
    palette.setColor(QPalette::Highlight, QColor(0x35, 0x84, 0xe4));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::ToolTipBase, QColor(0x1e, 0x1e, 0x1e));
    palette.setColor(QPalette::ToolTipText, Qt::white);
    return palette;
}

}  // namespace beebium::linux_client::testing

#endif  // BEEBIUM_LINUX_TESTS_THEME_PALETTES_HPP
