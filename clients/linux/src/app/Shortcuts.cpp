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

#include "app/Shortcuts.hpp"

#include "app/HostDesktop.hpp"

#include <QAction>

namespace beebium::linux_client {

QList<QKeySequence> session_shortcuts(const QKeySequence& meta_form,
                                      const QKeySequence& other_form, bool meta_first) {
    return meta_first ? QList<QKeySequence>{meta_form, other_form}
                      : QList<QKeySequence>{other_form, meta_form};
}

void set_session_shortcuts(QAction* action, const QKeySequence& meta_form,
                           const QKeySequence& other_form, bool meta_first) {
    action->setShortcuts(session_shortcuts(meta_form, other_form, meta_first));
}

void set_session_shortcuts(QAction* action, const QKeySequence& meta_form,
                           const QKeySequence& other_form) {
    static const bool meta_first = raspberry_pi_desktop_session();
    set_session_shortcuts(action, meta_form, other_form, meta_first);
}

void show_shortcut_as(QAction* action, const QString& shown) {
    // A menu shows the text after a tab as the shortcut, in place of the
    // binding's own rendering.
    const QString text = action->text();
    action->setText(text.left(text.indexOf(QLatin1Char('\t'))) + QLatin1Char('\t') + shown);
}

}  // namespace beebium::linux_client
