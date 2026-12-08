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


#ifndef BEEBIUM_LINUX_APP_MACHINE_DISTINCTION_HPP
#define BEEBIUM_LINUX_APP_MACHINE_DISTINCTION_HPP

#include <QString>
#include <QStringList>

namespace beebium::linux_client {

// Telling apart saved machines of one name (#337). A machine's name is its
// directory's, so two of one name differ in the folders that hold them.

// For each machine directory, the shortest trailing part of its parent
// folder's path that no other directory's parent ends in at the same depth,
// as a desktop's recent documents tell clashing names apart: "Games" against
// "Work", "a/x" against "b/x". The home folder reads "~" ("~", "~/Games"),
// any other path reaching the root reads as absolute ("/mnt/x"). Two that
// share a parent both show it whole.
QStringList distinguishing_folders(const QStringList& machine_dirpaths,
                                   const QString& home_dirpath);

// For each machine, its distinguishing folder among the others of its name,
// or empty when its name is its own. A machine with no directory (a
// transient one, its dirpath empty) clashes with nothing and shows nothing.
QStringList name_clash_folders(const QStringList& names, const QStringList& machine_dirpaths,
                               const QString& home_dirpath);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_MACHINE_DISTINCTION_HPP
