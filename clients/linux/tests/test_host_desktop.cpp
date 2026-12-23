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

// The host desktop (#376): which family a session is, the display server,
// and the sourced tables of what each family's defaults take.

#include "app/HostDesktop.hpp"

#include "Corpus.hpp"

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <set>
#include <string>

namespace Catch {
template <>
struct StringMaker<QKeyCombination> {
    static std::string convert(QKeyCombination combination) {
        return beebium::linux_client::chord_text(combination).toStdString();
    }
};
template <>
struct StringMaker<std::optional<QKeyCombination>> {
    static std::string convert(const std::optional<QKeyCombination>& combination) {
        return combination ? StringMaker<QKeyCombination>::convert(*combination) : "nothing";
    }
};
}  // namespace Catch

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

DesktopFamily family_of(const char* xdg_current_desktop, const char* desktop_session = "",
                        const char* xdg_session_desktop = "", const char* kde_version = "") {
    return desktop_family(QString::fromLatin1(xdg_current_desktop),
                          QString::fromLatin1(desktop_session),
                          QString::fromLatin1(xdg_session_desktop), QString::fromLatin1(kde_version));
}

QKeyCombination combination(Qt::KeyboardModifiers modifiers, Qt::Key key) {
    return QKeyCombination(modifiers, key);
}

}  // namespace

TEST_CASE("A session's desktop family comes from its XDG and KDE variables", "[desktop]") {
    CHECK(family_of("GNOME") == DesktopFamily::gnome);
    CHECK(family_of("GNOME-Classic:GNOME") == DesktopFamily::gnome);
    CHECK(family_of("ubuntu:GNOME") == DesktopFamily::ubuntu);
    CHECK(family_of("KDE", "plasma", "KDE", "6") == DesktopFamily::plasma_6);
    CHECK(family_of("KDE", "plasma", "KDE", "5") == DesktopFamily::plasma_5);
    CHECK(family_of("KDE") == DesktopFamily::plasma_6);
    CHECK(family_of("X-Cinnamon") == DesktopFamily::cinnamon);
    CHECK(family_of("ubuntu:X-Cinnamon") == DesktopFamily::cinnamon);
    CHECK(family_of("MATE") == DesktopFamily::mate);
    CHECK(family_of("XFCE") == DesktopFamily::xfce);
    CHECK(family_of("labwc:wlroots") == DesktopFamily::labwc);
    CHECK(family_of("labwc:wlroots", "rpd-labwc") == DesktopFamily::raspberry_pi_desktop);
    CHECK(family_of("", "", "rpd-labwc") == DesktopFamily::raspberry_pi_desktop);
    // The Raspberry Pi Desktop's X session: its defaults are not read.
    CHECK(family_of("LXDE-pi-x", "rpd-x") == DesktopFamily::unknown);
    for (const char* other : {"", "sway", "Cinnamonish", "ULTIMATE", "Hyprland"}) {
        INFO(other);
        CHECK(family_of(other) == DesktopFamily::unknown);
    }
}

TEST_CASE("The display server is Qt's platform, else the session type", "[desktop]") {
    CHECK(display_server(QStringLiteral("wayland"), {}) == DisplayServer::wayland);
    CHECK(display_server(QStringLiteral("wayland-egl"), {}) == DisplayServer::wayland);
    CHECK(display_server(QStringLiteral("xcb"), QStringLiteral("wayland")) == DisplayServer::x11);
    CHECK(display_server(QStringLiteral("offscreen"), QStringLiteral("x11")) == DisplayServer::x11);
    CHECK(display_server(QStringLiteral("offscreen"), {}) == DisplayServer::unknown);
}

TEST_CASE("A chord reads as its key on a US layout, Shift made a modifier", "[desktop]") {
    CHECK(chord_combination(u"Alt+~") == combination(Qt::AltModifier | Qt::ShiftModifier,
                                                     Qt::Key_QuoteLeft));
    CHECK(chord_combination(u"Alt+Shift+Backtab") ==
          combination(Qt::AltModifier | Qt::ShiftModifier, Qt::Key_Tab));
    CHECK(chord_combination(u"Meta+*") ==
          combination(Qt::MetaModifier | Qt::ShiftModifier, Qt::Key_8));
    // Modifier order is not significant.
    CHECK(chord_combination(u"Shift+Ctrl+Alt+Left") == chord_combination(u"Ctrl+Alt+Shift+Left"));
    CHECK(chord_combination(u"Ctrl+F12") == combination(Qt::ControlModifier, Qt::Key_F12));
    CHECK_FALSE(chord_combination(u""));
    CHECK_FALSE(chord_combination(u"Ctrl+X, Ctrl+S"));
}

TEST_CASE("Every reserved chord is one chord, from a known family, with its source", "[desktop]") {
    std::set<std::string_view> families{"any"};
    for (const DesktopFamily family : known_desktop_families()) {
        families.insert(desktop_family_name(family));
    }
    REQUIRE(reserved_chords().size() > 400);
    for (const ReservedChord& chord : reserved_chords()) {
        INFO(chord.family << " " << chord.chord << " " << chord.what);
        CHECK(families.count(chord.family) == 1);
        CHECK(chord_combination(QString::fromUtf8(chord.chord.data(),
                                                  static_cast<qsizetype>(chord.chord.size()))));
        CHECK_FALSE(chord.what.empty());
        CHECK_FALSE(chord.source.empty());
    }
    // Every known family has its own entries.
    for (const DesktopFamily family : known_desktop_families()) {
        INFO(desktop_family_name(family));
        CHECK(reserved_chords(family).size() > reserved_chords(DesktopFamily::unknown).size());
    }
}

TEST_CASE("Every Linux desktop takes Ctrl+Alt with a function key, to switch consoles",
          "[desktop]") {
    const std::vector<ReservedChord> everywhere = reserved_chords(DesktopFamily::unknown);
    CHECK(everywhere.size() == 12);
    for (const ReservedChord& chord : everywhere) {
        CHECK(chord.family == "any");
        CHECK(chord.chord.substr(0, 9) == "Ctrl+Alt+");
    }
}

TEST_CASE("Each known family's window manager takes one drag modifier, from its defaults",
          "[desktop]") {
    for (const DesktopFamily family : known_desktop_families()) {
        INFO(desktop_family_name(family));
        const auto modifier = reserved_drag_modifier(family);
        REQUIRE(modifier);
        CHECK((*modifier == Qt::AltModifier || *modifier == Qt::MetaModifier));
    }
    CHECK_FALSE(reserved_drag_modifier(DesktopFamily::unknown));
    // The copies show Meta first exactly where the Alt drag is taken (#343).
    for (const DesktopFamily family : known_desktop_families()) {
        INFO(desktop_family_name(family));
        CHECK(selection_meta_first(family) ==
              (family == DesktopFamily::cinnamon || family == DesktopFamily::mate ||
               family == DesktopFamily::xfce));
    }
}

TEST_CASE("Logical's machine chords include its keys with Shift and Ctrl, and Break",
          "[desktop]") {
    const MappingFile logical = corpus_mapping("Logical.json");
    const BbcKeyTable table = catalogues_of(Json::parse(corpus_text("rules.json"))).at("");
    const std::vector<MachineChord> chords = machine_chords(logical, table);
    const auto find = [&](QKeyCombination chord) -> const MachineChord* {
        for (const MachineChord& each : chords) {
            if (each.chord == chord) {
                return &each;
            }
        }
        return nullptr;
    };
    const MachineChord* f12 = find(combination(Qt::NoModifier, Qt::Key_F12));
    REQUIRE(f12);
    CHECK(f12->is_break);
    const MachineChord* ctrl_f12 = find(combination(Qt::ControlModifier, Qt::Key_F12));
    REQUIRE(ctrl_f12);
    CHECK(ctrl_f12->bbc == "Ctrl-Break");
    const MachineChord* pause = find(combination(Qt::ShiftModifier, Qt::Key_Pause));
    REQUIRE(pause);
    CHECK(pause->bbc == "Shift-Break");
    // Shift Lock on Alt+F11, the one Alt chord Logical has on Linux.
    const MachineChord* shift_lock = find(combination(Qt::AltModifier, Qt::Key_F11));
    REQUIRE(shift_lock);
    CHECK(shift_lock->bbc == "Shift Lock");
    const MachineChord* ctrl_f1 = find(combination(Qt::ControlModifier, Qt::Key_F1));
    REQUIRE(ctrl_f1);
    CHECK(ctrl_f1->bbc == "f1 with CTRL");
    CHECK(find(combination(Qt::ControlModifier, Qt::Key_A)));
    // Meta is no machine chord's.
    CHECK_FALSE(find(combination(Qt::MetaModifier, Qt::Key_A)));
}

TEST_CASE("The start-up report names the family, the chords it takes, and what for",
          "[desktop]") {
    const MappingFile logical = corpus_mapping("Logical.json");
    const BbcKeyTable table = catalogues_of(Json::parse(corpus_text("rules.json"))).at("");
    const auto report =
        desktop_chord_report(logical, table, DesktopFamily::plasma_6, DisplayServer::wayland);
    REQUIRE(report.size() == 1);  // Break is still on F12 and Pause
    INFO(report[0]);
    CHECK(report[0].rfind("beebium: on plasma-6 under Wayland, the desktop takes ", 0) == 0);
    CHECK(report[0].find("Ctrl+F12 (Ctrl-Break) for Show Desktop") != std::string::npos);
    CHECK(report[0].find("Ctrl+F1 (f1 with CTRL) for Switch to Desktop 1") != std::string::npos);
    // With nothing of the mapping's taken, nothing to say where nothing is known.
    CHECK(desktop_chord_report(logical, table, DesktopFamily::unknown, DisplayServer::x11).empty());
}
