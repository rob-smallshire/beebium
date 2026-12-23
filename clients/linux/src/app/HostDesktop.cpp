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

#include "app/HostDesktop.hpp"

#include "keyboard/EvdevCodes.hpp"
#include "keyboard/KeyResolver.hpp"

#include <QFileInfo>
#include <QGuiApplication>
#include <QKeySequence>
#include <QStringList>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <utility>

namespace beebium::linux_client {

namespace {

QString environment(const char* name) {
    const char* value = std::getenv(name);
    return value ? QString::fromLocal8Bit(value) : QString();
}

QStringList desktop_names(const QString& xdg_current_desktop) {
    return xdg_current_desktop.split(QLatin1Char(':'), Qt::SkipEmptyParts);
}

bool names_include(const QStringList& names, const char* name) {
    return std::any_of(names.begin(), names.end(), [name](const QString& each) {
        return each.compare(QLatin1String(name), Qt::CaseInsensitive) == 0;
    });
}

constexpr DesktopFamily KNOWN_FAMILIES[] = {
    DesktopFamily::gnome,    DesktopFamily::ubuntu, DesktopFamily::plasma_5,
    DesktopFamily::plasma_6, DesktopFamily::cinnamon, DesktopFamily::mate,
    DesktopFamily::xfce,     DesktopFamily::labwc,  DesktopFamily::raspberry_pi_desktop,
};

// The window managers' drag modifiers, from their defaults.
constexpr ReservedDrag RESERVED_DRAGS[] = {
    {DesktopFamily::gnome, Qt::MetaModifier,
     "gsettings-desktop-schemas 50.0-1ubuntu2 org.gnome.desktop.wm.preferences "
     "mouse-button-modifier '<Super>'"},
    {DesktopFamily::ubuntu, Qt::MetaModifier,
     "gsettings-desktop-schemas 50.0-1ubuntu2 org.gnome.desktop.wm.preferences "
     "mouse-button-modifier '<Super>'"},
    {DesktopFamily::plasma_5, Qt::MetaModifier,
     "kwin 5.24.7-0ubuntu0.2 src/kwin.kcfg CommandAllKey Meta"},
    {DesktopFamily::plasma_6, Qt::MetaModifier,
     "kwin 6.6.7-0ubuntu0.1 src/kwin.kcfg CommandAllKey Meta"},
    {DesktopFamily::cinnamon, Qt::AltModifier,
     "cinnamon-desktop-data 6.4.2-1 org.cinnamon.desktop.wm.preferences "
     "mouse-button-modifier '<Alt>'"},
    {DesktopFamily::mate, Qt::AltModifier,
     "marco-common 1.26.2-4.1build1 org.mate.Marco.general mouse-button-modifier '<Alt>'"},
    {DesktopFamily::xfce, Qt::AltModifier,
     "xfwm4 4.20.0-1build1 /usr/share/xfwm4/defaults easy_click=Alt"},
    {DesktopFamily::labwc, Qt::MetaModifier,
     "labwc 0.9.3-1 include/config/default-bindings.h mousebind W-Left Drag Move"},
    {DesktopFamily::raspberry_pi_desktop, Qt::MetaModifier,
     "labwc 0.20.2-1~bpo13+1 (archive.raspberrypi.com) rc.xml.all mousebind W-Left Drag Move"},
};

// A shifted symbol on a US layout and the key it is on.
constexpr std::pair<Qt::Key, Qt::Key> US_SHIFTED[] = {
    {Qt::Key_AsciiTilde, Qt::Key_QuoteLeft}, {Qt::Key_Exclam, Qt::Key_1},
    {Qt::Key_At, Qt::Key_2},                 {Qt::Key_NumberSign, Qt::Key_3},
    {Qt::Key_Dollar, Qt::Key_4},             {Qt::Key_Percent, Qt::Key_5},
    {Qt::Key_AsciiCircum, Qt::Key_6},        {Qt::Key_Ampersand, Qt::Key_7},
    {Qt::Key_Asterisk, Qt::Key_8},           {Qt::Key_ParenLeft, Qt::Key_9},
    {Qt::Key_ParenRight, Qt::Key_0},         {Qt::Key_Underscore, Qt::Key_Minus},
    {Qt::Key_Plus, Qt::Key_Equal},           {Qt::Key_BraceLeft, Qt::Key_BracketLeft},
    {Qt::Key_BraceRight, Qt::Key_BracketRight}, {Qt::Key_Bar, Qt::Key_Backslash},
    {Qt::Key_Colon, Qt::Key_Semicolon},      {Qt::Key_QuoteDbl, Qt::Key_Apostrophe},
    {Qt::Key_Less, Qt::Key_Comma},           {Qt::Key_Greater, Qt::Key_Period},
    {Qt::Key_Question, Qt::Key_Slash},       {Qt::Key_Backtab, Qt::Key_Tab},
};

// A PC key by W3C code: its Qt key and, for a key that types, the
// characters a US layout gives it, unshifted and shifted.
struct UsKey {
    std::string_view code;
    Qt::Key key;
    std::string_view text;
    std::string_view shifted_text;
};

constexpr UsKey US_KEYS[] = {
    {"Backquote", Qt::Key_QuoteLeft, "`", "~"},   {"Digit1", Qt::Key_1, "1", "!"},
    {"Digit2", Qt::Key_2, "2", "@"},              {"Digit3", Qt::Key_3, "3", "#"},
    {"Digit4", Qt::Key_4, "4", "$"},              {"Digit5", Qt::Key_5, "5", "%"},
    {"Digit6", Qt::Key_6, "6", "^"},              {"Digit7", Qt::Key_7, "7", "&"},
    {"Digit8", Qt::Key_8, "8", "*"},              {"Digit9", Qt::Key_9, "9", "("},
    {"Digit0", Qt::Key_0, "0", ")"},              {"Minus", Qt::Key_Minus, "-", "_"},
    {"Equal", Qt::Key_Equal, "=", "+"},           {"BracketLeft", Qt::Key_BracketLeft, "[", "{"},
    {"BracketRight", Qt::Key_BracketRight, "]", "}"}, {"Backslash", Qt::Key_Backslash, "\\", "|"},
    {"IntlBackslash", Qt::Key_Backslash, "\\", "|"}, {"Semicolon", Qt::Key_Semicolon, ";", ":"},
    {"Quote", Qt::Key_Apostrophe, "'", "\""},      {"Comma", Qt::Key_Comma, ",", "<"},
    {"Period", Qt::Key_Period, ".", ">"},         {"Slash", Qt::Key_Slash, "/", "?"},
    {"Space", Qt::Key_Space, " ", " "},           {"Escape", Qt::Key_Escape, "", ""},
    {"Backspace", Qt::Key_Backspace, "", ""},     {"Tab", Qt::Key_Tab, "", ""},
    {"Enter", Qt::Key_Return, "", ""},            {"CapsLock", Qt::Key_CapsLock, "", ""},
    {"F1", Qt::Key_F1, "", ""},                   {"F2", Qt::Key_F2, "", ""},
    {"F3", Qt::Key_F3, "", ""},                   {"F4", Qt::Key_F4, "", ""},
    {"F5", Qt::Key_F5, "", ""},                   {"F6", Qt::Key_F6, "", ""},
    {"F7", Qt::Key_F7, "", ""},                   {"F8", Qt::Key_F8, "", ""},
    {"F9", Qt::Key_F9, "", ""},                   {"F10", Qt::Key_F10, "", ""},
    {"F11", Qt::Key_F11, "", ""},                 {"F12", Qt::Key_F12, "", ""},
    {"PrintScreen", Qt::Key_Print, "", ""},       {"Pause", Qt::Key_Pause, "", ""},
    {"Insert", Qt::Key_Insert, "", ""},           {"Delete", Qt::Key_Delete, "", ""},
    {"Home", Qt::Key_Home, "", ""},               {"End", Qt::Key_End, "", ""},
    {"PageUp", Qt::Key_PageUp, "", ""},           {"PageDown", Qt::Key_PageDown, "", ""},
    {"ArrowUp", Qt::Key_Up, "", ""},              {"ArrowDown", Qt::Key_Down, "", ""},
    {"ArrowLeft", Qt::Key_Left, "", ""},          {"ArrowRight", Qt::Key_Right, "", ""},
    {"ContextMenu", Qt::Key_Menu, "", ""},
};

std::optional<UsKey> us_key(std::string_view code) {
    if (code.size() == 4 && code.substr(0, 3) == "Key" && code[3] >= 'A' && code[3] <= 'Z') {
        static const std::string letters = "abcdefghijklmnopqrstuvwxyz";
        static const std::string capitals = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        const std::size_t index = static_cast<std::size_t>(code[3] - 'A');
        return UsKey{code, static_cast<Qt::Key>(Qt::Key_A + static_cast<int>(index)),
                     std::string_view(letters).substr(index, 1),
                     std::string_view(capitals).substr(index, 1)};
    }
    for (const UsKey& key : US_KEYS) {
        if (key.code == code) {
            return key;
        }
    }
    return std::nullopt;  // a modifier, or a keypad key
}

Qt::KeyboardModifiers qt_modifiers(HostModifiers modifiers) {
    Qt::KeyboardModifiers qt;
    if (modifiers & MODIFIER_SHIFT) {
        qt |= Qt::ShiftModifier;
    }
    if (modifiers & MODIFIER_CONTROL) {
        qt |= Qt::ControlModifier;
    }
    if (modifiers & MODIFIER_ALT) {
        qt |= Qt::AltModifier;
    }
    if (modifiers & MODIFIER_META) {
        qt |= Qt::MetaModifier;
    }
    return qt;
}

std::string with_modifiers(const std::string& key, bool shift, bool ctrl) {
    std::string held;
    if (shift) {
        held += "SHIFT";
    }
    if (ctrl) {
        held += held.empty() ? "CTRL" : " and CTRL";
    }
    return held.empty() ? key : key + " with " + held;
}

std::string break_name(HostModifiers modifiers) {
    std::string name = "Break";
    if (modifiers & MODIFIER_SHIFT) {
        name = "Shift-" + name;
    }
    if (modifiers & MODIFIER_CONTROL) {
        name = "Ctrl-" + name;
    }
    return name;
}

}  // namespace

DisplayServer display_server(const QString& platform_name, const QString& xdg_session_type) {
    if (platform_name.startsWith(QStringLiteral("wayland"))) {
        return DisplayServer::wayland;
    }
    if (platform_name == QStringLiteral("xcb")) {
        return DisplayServer::x11;
    }
    if (xdg_session_type == QStringLiteral("wayland")) {
        return DisplayServer::wayland;
    }
    if (xdg_session_type == QStringLiteral("x11")) {
        return DisplayServer::x11;
    }
    return DisplayServer::unknown;
}

DisplayServer display_server() {
    return display_server(QGuiApplication::platformName(), environment("XDG_SESSION_TYPE"));
}

std::string_view display_server_name(DisplayServer server) {
    switch (server) {
    case DisplayServer::x11:
        return "X11";
    case DisplayServer::wayland:
        return "Wayland";
    case DisplayServer::unknown:
        break;
    }
    return "an unknown display server";
}

std::span<const DesktopFamily> known_desktop_families() {
    return KNOWN_FAMILIES;
}

std::string_view desktop_family_name(DesktopFamily family) {
    switch (family) {
    case DesktopFamily::gnome:
        return "gnome";
    case DesktopFamily::ubuntu:
        return "ubuntu";
    case DesktopFamily::plasma_5:
        return "plasma-5";
    case DesktopFamily::plasma_6:
        return "plasma-6";
    case DesktopFamily::cinnamon:
        return "cinnamon";
    case DesktopFamily::mate:
        return "mate";
    case DesktopFamily::xfce:
        return "xfce";
    case DesktopFamily::labwc:
        return "labwc";
    case DesktopFamily::raspberry_pi_desktop:
        return "raspberry-pi-desktop";
    case DesktopFamily::unknown:
        break;
    }
    return "unknown";
}

DesktopFamily desktop_family(const QString& xdg_current_desktop, const QString& desktop_session,
                             const QString& xdg_session_desktop,
                             const QString& kde_session_version) {
    for (const QString& session : {desktop_session, xdg_session_desktop}) {
        if (session == QStringLiteral("rpd-labwc")) {
            return DesktopFamily::raspberry_pi_desktop;
        }
        if (session.startsWith(QStringLiteral("rpd-"))) {
            return DesktopFamily::unknown;  // rpd-x: its defaults are not read
        }
    }
    const QStringList names = desktop_names(xdg_current_desktop);
    if (names_include(names, "X-Cinnamon")) {
        return DesktopFamily::cinnamon;
    }
    if (names_include(names, "MATE")) {
        return DesktopFamily::mate;
    }
    if (names_include(names, "XFCE")) {
        return DesktopFamily::xfce;
    }
    if (names_include(names, "KDE")) {
        return kde_session_version == QStringLiteral("5") ? DesktopFamily::plasma_5
                                                           : DesktopFamily::plasma_6;
    }
    if (names_include(names, "GNOME")) {
        return names_include(names, "ubuntu") ? DesktopFamily::ubuntu : DesktopFamily::gnome;
    }
    if (names_include(names, "labwc")) {
        return DesktopFamily::labwc;
    }
    return DesktopFamily::unknown;
}

DesktopFamily desktop_family() {
    return desktop_family(environment("XDG_CURRENT_DESKTOP"), environment("DESKTOP_SESSION"),
                          environment("XDG_SESSION_DESKTOP"), environment("KDE_SESSION_VERSION"));
}

bool raspberry_pi_desktop_session(const QString& desktop_session,
                                  const QString& xdg_session_desktop,
                                  const QString& xdg_current_desktop,
                                  bool rpd_session_installed) {
    const QString prefix = QStringLiteral("rpd-");
    if (desktop_session.startsWith(prefix) || xdg_session_desktop.startsWith(prefix)) {
        return true;
    }
    // XDG_CURRENT_DESKTOP is a colon-separated list, labwc's "labwc:wlroots".
    const QStringList names = desktop_names(xdg_current_desktop);
    if (names_include(names, "labwc") || names_include(names, "wlroots")) {
        return true;
    }
    // Outside any session, as over ssh: the desktop this machine runs.
    return desktop_session.isEmpty() && xdg_session_desktop.isEmpty() &&
           xdg_current_desktop.isEmpty() && rpd_session_installed;
}

bool raspberry_pi_desktop_session() {
    return raspberry_pi_desktop_session(
        environment("DESKTOP_SESSION"), environment("XDG_SESSION_DESKTOP"),
        environment("XDG_CURRENT_DESKTOP"),
        QFileInfo::exists(QStringLiteral("/usr/share/wayland-sessions/rpd-labwc.desktop")) ||
            QFileInfo::exists(QStringLiteral("/usr/share/xsessions/rpd-x.desktop")));
}

std::vector<ReservedChord> reserved_chords(DesktopFamily family) {
    std::vector<ReservedChord> chords;
    for (const ReservedChord& chord : reserved_chords()) {
        if (chord.family == "any" ||
            (family != DesktopFamily::unknown && chord.family == desktop_family_name(family))) {
            chords.push_back(chord);
        }
    }
    return chords;
}

std::span<const ReservedDrag> reserved_drags() {
    return RESERVED_DRAGS;
}

std::optional<Qt::KeyboardModifier> reserved_drag_modifier(DesktopFamily family) {
    for (const ReservedDrag& drag : RESERVED_DRAGS) {
        if (drag.family == family) {
            return drag.modifier;
        }
    }
    return std::nullopt;
}

bool selection_meta_first(DesktopFamily family) {
    return reserved_drag_modifier(family) == Qt::AltModifier;
}

bool selection_meta_first(const QString& xdg_current_desktop) {
    return selection_meta_first(desktop_family(xdg_current_desktop, {}, {}, {}));
}

bool selection_meta_first() {
    return selection_meta_first(desktop_family());
}

std::optional<QKeyCombination> chord_combination(QStringView portable_text) {
    const QKeySequence sequence =
        QKeySequence::fromString(portable_text.toString(), QKeySequence::PortableText);
    if (sequence.count() != 1 || sequence[0].key() == Qt::Key_unknown) {
        return std::nullopt;
    }
    Qt::KeyboardModifiers modifiers = sequence[0].keyboardModifiers();
    Qt::Key key = sequence[0].key();
    for (const auto& [shifted, base] : US_SHIFTED) {
        if (key == shifted) {
            key = base;
            modifiers |= Qt::ShiftModifier;
        }
    }
    return QKeyCombination(modifiers, key);
}

QString chord_text(QKeyCombination combination) {
    return QKeySequence(combination).toString(QKeySequence::PortableText);
}

std::vector<MachineChord> machine_chords(const MappingFile& mapping, const BbcKeyTable& table) {
    std::vector<MachineChord> chords;
    for (std::uint32_t evdev = 0; evdev < 256; ++evdev) {
        const std::string_view code = w3c_code_for_evdev(evdev);
        const std::optional<UsKey> key = code.empty() ? std::nullopt : us_key(code);
        if (!key) {
            continue;
        }
        std::set<HostModifiers> held{0, MODIFIER_SHIFT, MODIFIER_CONTROL,
                                     MODIFIER_SHIFT | MODIFIER_CONTROL};
        for (const MappingEntry& entry : mapping.keys) {
            if (entry.applies && entry.code && *entry.code == code) {
                held.insert(entry.with);
            }
        }
        for (const HostModifiers modifiers : held) {
            HostKey host;
            host.code = std::string(code);
            host.evdev = evdev;
            host.modifiers = modifiers;
            host.text = std::string((modifiers & MODIFIER_SHIFT) ? key->shifted_text : key->text);
            const std::optional<ResolvedKey> resolved = resolve_key(mapping, table, host);
            if (!resolved || resolved->role == KeyRole::switched_off) {
                continue;
            }
            MachineChord chord;
            chord.chord = QKeyCombination(qt_modifiers(modifiers), key->key);
            chord.code = std::string(code);
            chord.modifiers = modifiers;
            chord.is_break = resolved->role == KeyRole::break_key;
            if (chord.is_break) {
                chord.bbc = break_name(modifiers);
            } else {
                const std::string name = table.name_by_ik(resolved->ik_number)
                                             .value_or(std::to_string(resolved->ik_number));
                // The BBC's own SHIFT and CTRL follow the host's unless the
                // entry or the character says otherwise.
                chord.bbc = with_modifiers(name, resolved->bbc_shift ||
                                                     (!resolved->from_character_mapping &&
                                                      (modifiers & MODIFIER_SHIFT)),
                                           resolved->bbc_ctrl || (modifiers & MODIFIER_CONTROL));
            }
            chords.push_back(std::move(chord));
        }
    }
    return chords;
}

std::vector<LostChord> lost_chords(const std::vector<MachineChord>& chords, DesktopFamily family) {
    std::vector<LostChord> lost;
    const std::vector<ReservedChord> reserved = reserved_chords(family);
    for (const MachineChord& chord : chords) {
        for (const ReservedChord& taken : reserved) {
            if (chord_combination(QString::fromUtf8(taken.chord.data(),
                                                    static_cast<qsizetype>(taken.chord.size()))) ==
                chord.chord) {
                lost.push_back({chord, taken});
                break;
            }
        }
    }
    return lost;
}

std::vector<std::string> desktop_chord_report(const MappingFile& mapping, const BbcKeyTable& table,
                                              DesktopFamily family, DisplayServer server) {
    const std::vector<MachineChord> chords = machine_chords(mapping, table);
    const std::vector<LostChord> lost = lost_chords(chords, family);
    std::string where = "beebium: on " + std::string(desktop_family_name(family)) + " under " +
                        std::string(display_server_name(server));
    if (lost.empty()) {
        if (family == DesktopFamily::unknown) {
            return {};
        }
        return {where + ", the desktop takes none of the chords the " + mapping.name +
                " mapping gives the machine"};
    }
    std::string line = where + ", the desktop takes " + std::to_string(lost.size()) +
                       " of the chords the " + mapping.name + " mapping gives the machine:";
    for (std::size_t i = 0; i < lost.size(); ++i) {
        const LostChord& each = lost[i];
        line += (i == 0 ? " " : "; ") + chord_text(each.machine.chord).toStdString() + " (" +
                each.machine.bbc + ") for " + std::string(each.reserved.what);
    }
    std::vector<std::string> report{line};
    const bool any_break = std::any_of(chords.begin(), chords.end(),
                                       [](const MachineChord& chord) { return chord.is_break; });
    const bool break_left =
        std::any_of(chords.begin(), chords.end(), [&](const MachineChord& chord) {
            return chord.is_break &&
                   std::none_of(lost.begin(), lost.end(), [&](const LostChord& taken) {
                       return taken.machine.chord == chord.chord;
                   });
        });
    if (any_break && !break_left) {
        report.push_back(where + ", the desktop takes every chord the " + mapping.name +
                         " mapping gives Break: Break cannot be pressed from the keyboard");
    }
    return report;
}

}  // namespace beebium::linux_client
