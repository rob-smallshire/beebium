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

#include "app/WindowShortcuts.hpp"

#include "app/HostDesktop.hpp"

#include <QAction>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

namespace beebium::linux_client {

namespace {

using enum FormOrder;

constexpr WindowShortcut WINDOW_SHORTCUTS[] = {
    // File
    {"save", "Meta+S", "Ctrl+Alt+S", session},
    {"save-as", "Meta+Shift+S", "Ctrl+Alt+Shift+S", session},
    {"close-window", "Meta+W", "Ctrl+Alt+W", session},
    {"quit", "Meta+Q", "Ctrl+Alt+Q", session},
    // Edit. Ctrl+V is the machine's (VDU 22), so Paste carries Alt.
    {"paste", "Meta+Alt+V", "Ctrl+Alt+V", session},
    {"copy", "Meta+C", "Alt+C", selection},
    {"copy-columns", "Alt+Meta+C", "", single},
    {"copy-graphics", "Meta+Shift+C", "Alt+Shift+C", selection},
    {"select-text", "Meta+E", "Ctrl+Alt+E", session},
    {"switch-mapping", "Meta+K", "Ctrl+Alt+K", session},
    // View. Show Sidebar is Control-Command-S on macOS; Ctrl+Alt+S is
    // Save's, so its other form is Ctrl+Alt+0, beside the numbered modes.
    {"status-bar", "Meta+/", "Ctrl+Alt+/", session},
    {"sidebar", "Meta+Alt+S", "Ctrl+Alt+0", session},
    {"mode-1", "Meta+1", "Ctrl+Alt+1", session},
    {"mode-2", "Meta+2", "Ctrl+Alt+2", session},
    {"mode-3", "Meta+3", "Ctrl+Alt+3", session},
    {"mode-4", "Meta+4", "Ctrl+Alt+4", session},
    {"mode-5", "Meta+5", "Ctrl+Alt+5", session},
    {"mode-6", "Meta+6", "Ctrl+Alt+6", session},
    {"mode-7", "Meta+7", "Ctrl+Alt+7", session},
    {"mode-8", "Meta+8", "Ctrl+Alt+8", session},
    {"immersive", "Meta+Shift+F", "Ctrl+Alt+Shift+F", session},
    {"full-screen", "Meta+F", "Ctrl+Alt+F", session},
    // Window
    {"minimize", "Meta+M", "Ctrl+Alt+M", session},
    {"show-home", "Meta+Shift+H", "Ctrl+Alt+H", session},
};

QKeySequence sequence_of(std::string_view form) {
    return QKeySequence::fromString(
        QString::fromUtf8(form.data(), static_cast<qsizetype>(form.size())),
        QKeySequence::PortableText);
}

}  // namespace

std::span<const WindowShortcut> window_shortcuts() {
    return WINDOW_SHORTCUTS;
}

const WindowShortcut& window_shortcut(std::string_view id) {
    for (const WindowShortcut& shortcut : WINDOW_SHORTCUTS) {
        if (shortcut.id == id) {
            return shortcut;
        }
    }
    std::fprintf(stderr, "beebium: no window shortcut %.*s\n", static_cast<int>(id.size()),
                 id.data());
    std::abort();
}

std::vector<std::string> window_shortcut_violations(std::span<const WindowShortcut> table) {
    std::vector<std::string> violations;
    std::set<std::string_view> ids;
    std::map<std::pair<int, int>, std::string> owners;  // combination -> "id form"
    for (const WindowShortcut& shortcut : table) {
        const std::string id(shortcut.id);
        if (!ids.insert(shortcut.id).second) {
            violations.push_back("The id " + id + " is in the table twice.");
        }
        if ((shortcut.order == FormOrder::single) != shortcut.other_form.empty()) {
            violations.push_back(id + " has " + (shortcut.other_form.empty() ? "one form" : "two forms") +
                                 " but is not ordered as such.");
        }
        for (const std::string_view form : {shortcut.meta_form, shortcut.other_form}) {
            if (form.empty()) {
                continue;
            }
            const std::string named = id + " " + std::string(form);
            const QKeySequence sequence = sequence_of(form);
            if (sequence.count() != 1 || sequence[0].key() == Qt::Key_unknown) {
                violations.push_back(named + " is not one chord.");
                continue;
            }
            const Qt::KeyboardModifiers modifiers = sequence[0].keyboardModifiers();
            if (!(modifiers & (Qt::AltModifier | Qt::MetaModifier))) {
                violations.push_back(named + (modifiers ? " has neither Alt nor Meta, so the "
                                                          "machine could be sent it."
                                                        : " is a bare key."));
            }
            const auto combination =
                chord_combination(QString::fromUtf8(form.data(), static_cast<qsizetype>(form.size())));
            const std::pair key{static_cast<int>(combination->keyboardModifiers().toInt()),
                                static_cast<int>(combination->key())};
            const auto [owner, added] = owners.emplace(key, named);
            if (!added) {
                violations.push_back(named + " is also " + owner->second + ".");
            }
        }
    }
    return violations;
}

QList<QKeySequence> ordered_forms(const WindowShortcut& shortcut, bool session_meta_first,
                                  bool selection_meta_first) {
    const QKeySequence meta = sequence_of(shortcut.meta_form);
    if (shortcut.order == FormOrder::single) {
        return {meta};
    }
    const QKeySequence other = sequence_of(shortcut.other_form);
    const bool meta_first =
        shortcut.order == FormOrder::session ? session_meta_first : selection_meta_first;
    return meta_first ? QList<QKeySequence>{meta, other} : QList<QKeySequence>{other, meta};
}

void apply_window_shortcut(QAction* action, std::string_view id) {
    static const bool checked = [] {
        const std::vector<std::string> violations = window_shortcut_violations(WINDOW_SHORTCUTS);
        for (const std::string& violation : violations) {
            std::fprintf(stderr, "beebium: window shortcut table: %s\n", violation.c_str());
        }
        Q_ASSERT(violations.empty());
        return violations.empty();
    }();
    (void)checked;
    static const bool session_meta_first = raspberry_pi_desktop_session();
    static const bool copies_meta_first = selection_meta_first();
    action->setShortcuts(ordered_forms(window_shortcut(id), session_meta_first, copies_meta_first));
}

}  // namespace beebium::linux_client
