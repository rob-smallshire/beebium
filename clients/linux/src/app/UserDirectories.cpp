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

#include "app/UserDirectories.hpp"

#include <QDir>
#include <QtGlobal>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <vector>

namespace beebium::linux_client {

namespace {

namespace fs = std::filesystem;

// $<variable>, else ~/<fallback>: an XDG base directory.
QString xdg_root(const char* variable, const QString& fallback) {
    const QString root = qEnvironmentVariable(variable);
    return root.isEmpty() ? QDir::home().filePath(fallback) : root;
}

QString config_root() {
    return xdg_root("XDG_CONFIG_HOME", QStringLiteral(".config"));
}

QString cache_root() {
    return xdg_root("XDG_CACHE_HOME", QStringLiteral(".cache"));
}

fs::path path_of(const QString& dirpath) {
    return fs::path(dirpath.toStdString());
}

// Whether the two names reach one directory, as on a case-insensitive
// filesystem; false when either is missing.
bool same_directory(const fs::path& a, const fs::path& b) {
    std::error_code error;
    return fs::equivalent(a, b, error) && !error;
}

// Moves one file to its new name unless something is there already.
void fold_file(const fs::path& old_filepath, const fs::path& new_filepath) {
    std::error_code error;
    if (!fs::exists(fs::symlink_status(old_filepath, error))) {
        return;
    }
    if (fs::exists(fs::symlink_status(new_filepath, error))) {
        std::fprintf(stderr, "beebium: kept %s, since %s already exists\n",
                     old_filepath.string().c_str(), new_filepath.string().c_str());
        return;
    }
    fs::create_directories(new_filepath.parent_path(), error);
    fs::rename(old_filepath, new_filepath, error);
    if (error) {
        std::fprintf(stderr, "beebium: kept %s, not moved to %s: %s\n",
                     old_filepath.string().c_str(), new_filepath.string().c_str(),
                     error.message().c_str());
        return;
    }
    std::fprintf(stderr, "beebium: moved %s to %s\n", old_filepath.string().c_str(),
                 new_filepath.string().c_str());
}

// Removes the directory and those under it that are empty, deepest first;
// a directory with anything left in it stays.
void remove_emptied(const fs::path& dirpath) {
    std::error_code error;
    if (!fs::is_directory(fs::symlink_status(dirpath, error))) {
        return;
    }
    std::vector<fs::path> dirpaths{dirpath};
    for (fs::recursive_directory_iterator it(dirpath, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_directory(error) && !it->is_symlink(error)) {
            dirpaths.push_back(it->path());
        }
    }
    std::sort(dirpaths.begin(), dirpaths.end(), [](const fs::path& a, const fs::path& b) {
        return a.native().size() > b.native().size();
    });
    for (const fs::path& candidate : dirpaths) {
        if (fs::is_empty(candidate, error) && !error) {
            fs::remove(candidate, error);
        }
    }
}

// Moves every file under the old directory to the same place under the new.
void fold_tree(const fs::path& old_dirpath, const fs::path& new_dirpath) {
    std::error_code error;
    if (!fs::is_directory(fs::symlink_status(old_dirpath, error))) {
        return;
    }
    std::vector<fs::path> filepaths;
    for (fs::recursive_directory_iterator it(old_dirpath, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_symlink(error) || !it->is_directory(error)) {
            filepaths.push_back(it->path());
        }
    }
    for (const fs::path& filepath : filepaths) {
        fold_file(filepath, new_dirpath / fs::relative(filepath, old_dirpath, error));
    }
    remove_emptied(old_dirpath);
}

}  // namespace

QString suite_config_dirpath() {
    const QString user = qEnvironmentVariable("BEEBIUM_USER_DIRPATH");
    return user.isEmpty() ? QDir(config_root()).filePath(SUITE_DIRNAME) : user;
}

QString client_config_dirpath() {
    return QDir(suite_config_dirpath()).filePath(CLIENTS_DIRNAME + u'/' + CLIENT_DIRNAME);
}

QString client_cache_dirpath() {
    return QDir(cache_root()).filePath(SUITE_DIRNAME + u'/' + CLIENTS_DIRNAME + u'/' +
                                       CLIENT_DIRNAME);
}

QString settings_filepath() {
    return QDir(client_config_dirpath()).filePath(SETTINGS_FILENAME);
}

void coalesce_user_directories() {
    if (!qEnvironmentVariable("BEEBIUM_USER_DIRPATH").isEmpty()) {
        return;  // a tree placed elsewhere, often a test's: the user's own stays
    }
    const fs::path old_config = path_of(QDir(config_root()).filePath(OLD_USER_DIRNAME));
    const fs::path new_config = path_of(client_config_dirpath());
    if (!same_directory(old_config, path_of(suite_config_dirpath()))) {
        fold_file(old_config / OLD_SETTINGS_FILENAME.toStdString(),
                  new_config / SETTINGS_FILENAME.toStdString());
        fold_tree(old_config / KEYBOARD_MAPPINGS_DIRNAME.toStdString(),
                  new_config / KEYBOARD_MAPPINGS_DIRNAME.toStdString());
        remove_emptied(old_config);
    }
    const fs::path old_cache = path_of(QDir(cache_root()).filePath(OLD_CACHE_DIRNAME));
    const fs::path new_cache = path_of(client_cache_dirpath());
    if (!same_directory(old_cache, path_of(QDir(cache_root()).filePath(SUITE_DIRNAME)))) {
        fold_tree(old_cache, new_cache);
    }
}

}  // namespace beebium::linux_client
