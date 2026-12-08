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


#include "app/MachineDistinction.hpp"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace beebium::linux_client {

namespace {

// A parent folder as the components a suffix is taken from: home's own
// path is the one component "~"; otherwise the path's names, absolute.
struct Folder {
    QStringList components;
    bool absolute = false;  // not under home: the whole reads from "/"
};

Folder folder_of(const QString& machine_dirpath, const QString& home_dirpath) {
    const QString parent = QFileInfo(QDir::cleanPath(machine_dirpath)).path();
    const QString home = QDir::cleanPath(home_dirpath);
    Folder folder;
    if (!home.isEmpty() && home != QStringLiteral("/") &&
        (parent == home || parent.startsWith(home + QLatin1Char('/')))) {
        folder.components << QStringLiteral("~");
        folder.components << parent.mid(home.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    } else {
        folder.components = parent.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        folder.absolute = parent.startsWith(QLatin1Char('/'));
    }
    return folder;
}

// The last `depth` components, or the whole when there are no more.
QString suffix(const Folder& folder, qsizetype depth) {
    const qsizetype count = folder.components.size();
    if (depth >= count) {
        const QString whole = folder.components.join(QLatin1Char('/'));
        return folder.absolute ? QLatin1Char('/') + whole : whole;
    }
    return folder.components.mid(count - depth).join(QLatin1Char('/'));
}

}  // namespace

QStringList distinguishing_folders(const QStringList& machine_dirpaths,
                                   const QString& home_dirpath) {
    std::vector<Folder> folders;
    qsizetype deepest = 1;
    for (const QString& dirpath : machine_dirpaths) {
        folders.push_back(folder_of(dirpath, home_dirpath));
        deepest = std::max(deepest, folders.back().components.size());
    }
    QStringList out;
    for (std::size_t i = 0; i < folders.size(); ++i) {
        QString chosen = suffix(folders[i], deepest);
        for (qsizetype depth = 1; depth <= deepest; ++depth) {
            const QString mine = suffix(folders[i], depth);
            bool unique = true;
            for (std::size_t j = 0; j < folders.size() && unique; ++j) {
                unique = j == i || suffix(folders[j], depth) != mine;
            }
            if (unique) {
                chosen = mine;
                break;
            }
        }
        out << chosen;
    }
    return out;
}

QStringList name_clash_folders(const QStringList& names, const QStringList& machine_dirpaths,
                               const QString& home_dirpath) {
    QStringList out;
    for (qsizetype i = 0; i < names.size(); ++i) {
        out << QString();
    }
    for (qsizetype i = 0; i < names.size(); ++i) {
        if (machine_dirpaths.value(i).isEmpty() || !out[i].isEmpty()) {
            continue;
        }
        std::vector<qsizetype> group;
        QStringList dirpaths;
        for (qsizetype j = 0; j < names.size(); ++j) {
            if (names[j] == names[i] && !machine_dirpaths.value(j).isEmpty()) {
                group.push_back(j);
                dirpaths << machine_dirpaths[j];
            }
        }
        if (group.size() < 2) {
            continue;
        }
        const QStringList folders = distinguishing_folders(dirpaths, home_dirpath);
        for (std::size_t k = 0; k < group.size(); ++k) {
            out[group[k]] = folders[static_cast<qsizetype>(k)];
        }
    }
    return out;
}

}  // namespace beebium::linux_client
