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

// The machine window's shortcuts against the keys the machine is sent and
// the chords each desktop takes (#376):
//  1. no form of the window's is on a key a shipped mapping binds with Alt
//     or Meta, since such a key is the machine's whole (window_chord);
//  2. on every desktop family each action keeps a form the desktop leaves
//     free, and the selection a drag base;
//  3. a report of the machine chords each family takes, which fails only
//     if a family takes every chord a mapping gives Break.

#include "app/HostDesktop.hpp"
#include "app/WindowShortcuts.hpp"

#include "Corpus.hpp"

#include <beebium/KeyboardMapping.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

constexpr const char* MAPPING_FILENAMES[] = {"Logical.json",   "Arcadians.json", "Boffin.json",
                                             "Planetoid.json", "Snapper.json",   "Thrust.json"};

QString text_of(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::vector<std::string_view> forms_of(const WindowShortcut& shortcut) {
    std::vector<std::string_view> forms{shortcut.meta_form};
    if (!shortcut.other_form.empty()) {
        forms.push_back(shortcut.other_form);
    }
    return forms;
}

std::string utf8_of(char32_t codepoint) {
    std::string text;
    if (codepoint == 0) {
        return text;
    }
    if (codepoint < 0x80) {
        text += static_cast<char>(codepoint);
    } else if (codepoint < 0x800) {
        text += static_cast<char>(0xC0 | (codepoint >> 6));
        text += static_cast<char>(0x80 | (codepoint & 0x3F));
    } else {
        text += static_cast<char>(0xE0 | (codepoint >> 12));
        text += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (codepoint & 0x3F));
    }
    return text;
}

// Every key a machine may offer: the server's own table, a Master 128's
// keypad included (src/core/src/KeyboardMapping.cpp).
BbcKeyTable widest_catalogue() {
    std::vector<BbcKeyEntry> entries;
    for (const beebium::KeyMapping& key : beebium::get_all_mappings()) {
        entries.push_back({utf8_of(key.codepoint), key.ik_number, key.needs_shift, key.name});
    }
    return BbcKeyTable(entries);
}

std::string modifiers_text(HostModifiers modifiers) {
    std::string text;
    for (const auto& [bit, name] : {std::pair{MODIFIER_SHIFT, "Shift"},
                                    std::pair{MODIFIER_CONTROL, "Control"},
                                    std::pair{MODIFIER_ALT, "Alt"}, std::pair{MODIFIER_META, "Meta"}}) {
        if (modifiers & bit) {
            text += text.empty() ? name : std::string("+") + name;
        }
    }
    return text.empty() ? "none" : text;
}

}  // namespace

TEST_CASE("The window's shortcut table keeps its invariants", "[shortcuts][consistency]") {
    const std::vector<std::string> violations = window_shortcut_violations(window_shortcuts());
    for (const std::string& violation : violations) {
        UNSCOPED_INFO(violation);
    }
    CHECK(violations.empty());
    CHECK(window_shortcuts().size() >= 24);
}

TEST_CASE("A table that breaks the invariants is told so", "[shortcuts][consistency]") {
    using enum FormOrder;
    const WindowShortcut bad[] = {
        {"plain", "S", "", single},
        {"ctrl", "Ctrl+Shift+S", "Meta+S", session},
        {"twice", "Meta+S", "Alt+Meta+Q", session},
        {"twice", "Alt+Meta+Z", "", single},
        {"orders", "Meta+O", "", session},
    };
    const std::vector<std::string> violations = window_shortcut_violations(bad);
    const auto said = [&](const std::string& text) {
        return std::any_of(violations.begin(), violations.end(),
                           [&](const std::string& each) { return each == text; });
    };
    CHECK(said("plain S is a bare key."));
    CHECK(said("ctrl Ctrl+Shift+S has neither Alt nor Meta, so the machine could be sent it."));
    CHECK(said("twice Meta+S is also ctrl Meta+S."));
    CHECK(said("The id twice is in the table twice."));
    CHECK(said("orders has one form but is not ordered as such."));
    CHECK(violations.size() == 5);
}

TEST_CASE("No window form is on a key a shipped mapping binds with Alt or Meta on Linux",
          "[shortcuts][consistency]") {
    int checked = 0;
    for (const char* filename : MAPPING_FILENAMES) {
        const MappingFile mapping = corpus_mapping(filename);
        const std::vector<MachineChord> chords = machine_chords(mapping, widest_catalogue());
        for (const MappingEntry& entry : mapping.keys) {
            if (!entry.applies || !entry.code || !(entry.with & (MODIFIER_ALT | MODIFIER_META))) {
                continue;
            }
            // The key's own chord, with the entry's modifiers, says which
            // Qt key it is; the window gives all of that key to the machine.
            const MachineChord* bound = nullptr;
            for (const MachineChord& chord : chords) {
                if (chord.code == *entry.code && chord.modifiers == entry.with) {
                    bound = &chord;
                }
            }
            REQUIRE(bound);
            for (const WindowShortcut& shortcut : window_shortcuts()) {
                for (const std::string_view form : forms_of(shortcut)) {
                    const auto combination = chord_combination(text_of(form));
                    INFO(shortcut.id << " " << form << " is on the key " << *entry.code
                                     << " that " << filename << " binds with "
                                     << modifiers_text(entry.with) << " to " << entry.bbc_key);
                    CHECK(combination->key() != bound->chord.key());
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 0);  // Logical's Shift Lock on Alt+F11, at least
}

TEST_CASE("On every desktop family each window action keeps a form the desktop leaves free",
          "[shortcuts][consistency]") {
    for (const DesktopFamily family : known_desktop_families()) {
        const std::vector<ReservedChord> reserved = reserved_chords(family);
        const auto taken_by = [&](std::string_view form) -> const ReservedChord* {
            const auto combination = chord_combination(text_of(form));
            for (const ReservedChord& chord : reserved) {
                if (chord_combination(text_of(chord.chord)) == combination) {
                    return &chord;
                }
            }
            return nullptr;
        };
        for (const WindowShortcut& shortcut : window_shortcuts()) {
            std::string taken;
            bool free = false;
            for (const std::string_view form : forms_of(shortcut)) {
                if (const ReservedChord* chord = taken_by(form)) {
                    taken += std::string(form) + " is " + std::string(chord->what) + " (" +
                             std::string(chord->source) + "); ";
                } else {
                    free = true;
                }
            }
            INFO(desktop_family_name(family) << " takes every form of " << shortcut.id << ": "
                                             << taken);
            CHECK(free);
        }
        // The selection's drag base is Alt or Meta; the window manager takes
        // one at most, and the copies show the other first.
        const auto drag = reserved_drag_modifier(family);
        REQUIRE(drag);
        INFO(desktop_family_name(family));
        CHECK(selection_meta_first(family) == (*drag == Qt::AltModifier));
    }
}

TEST_CASE("What a BBC user loses on each desktop: the machine chords its defaults take",
          "[shortcuts][consistency][report]") {
    const BbcKeyTable table = widest_catalogue();
    std::ostringstream report;
    report << "Machine chords each desktop family's defaults take (#376)\n";
    std::map<std::string, std::set<std::string>> break_takers;  // "mapping chord" -> families
    for (const char* filename : MAPPING_FILENAMES) {
        const MappingFile mapping = corpus_mapping(filename);
        const std::vector<MachineChord> chords = machine_chords(mapping, table);
        std::vector<const MachineChord*> breaks;
        for (const MachineChord& chord : chords) {
            if (chord.is_break) {
                breaks.push_back(&chord);
                break_takers[mapping.name + " " + chord_text(chord.chord).toStdString()];
            }
        }
        REQUIRE_FALSE(breaks.empty());
        report << "\n" << mapping.name << ": " << chords.size() << " machine chords\n";
        for (const DesktopFamily family : known_desktop_families()) {
            const std::vector<LostChord> lost = lost_chords(chords, family);
            report << "  " << desktop_family_name(family) << ": " << lost.size() << " taken\n";
            std::size_t breaks_lost = 0;
            for (const LostChord& each : lost) {
                report << "    " << chord_text(each.machine.chord).toStdString() << " ("
                       << each.machine.bbc << ") is " << each.reserved.what << ", "
                       << each.reserved.source << "\n";
                if (each.machine.is_break) {
                    ++breaks_lost;
                    break_takers[mapping.name + " " +
                                 chord_text(each.machine.chord).toStdString()]
                        .insert(std::string(desktop_family_name(family)));
                }
            }
            INFO(desktop_family_name(family) << " takes every chord " << mapping.name
                                             << " gives Break");
            CHECK(breaks_lost < breaks.size());
        }
    }
    report << "\nBreak chords and the families that take them\n";
    for (const auto& [chord, families] : break_takers) {
        report << "  " << chord << ":";
        if (families.empty()) {
            report << " none";
        }
        for (const std::string& family : families) {
            report << " " << family;
        }
        report << "\n";
    }
    std::cout << report.str();
}
