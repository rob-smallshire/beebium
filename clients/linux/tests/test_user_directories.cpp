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

// The client's own trees in the suite's per-user root (#374), and the folding
// of the trees an earlier client made under the capitalised name.

#include "app/ClientSettings.hpp"
#include "app/MappingCatalogue.hpp"
#include "app/UserDirectories.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using namespace beebium::linux_client;

namespace {

// Sets an environment variable for one scope, and puts back what was there.
class ScopedEnv {
public:
    ScopedEnv(const char* name, const QString& value) : name_(name), saved_(qgetenv(name)) {
        if (value.isNull()) {
            qunsetenv(name_);
        } else {
            qputenv(name_, value.toLocal8Bit());
        }
    }
    ~ScopedEnv() {
        if (saved_.isNull()) {
            qunsetenv(name_);
        } else {
            qputenv(name_, saved_);
        }
    }
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    const char* name_;
    QByteArray saved_;
};

// A home with its own config and cache roots, and no override.
struct Home {
    QTemporaryDir dir;
    QString config_dirpath = dir.filePath(QStringLiteral("config"));
    QString cache_dirpath = dir.filePath(QStringLiteral("cache"));
    ScopedEnv config_env{"XDG_CONFIG_HOME", config_dirpath};
    ScopedEnv cache_env{"XDG_CACHE_HOME", cache_dirpath};
    ScopedEnv user_env{"BEEBIUM_USER_DIRPATH", QString()};

    QString config(const QString& relative) const { return QDir(config_dirpath).filePath(relative); }
    QString cache(const QString& relative) const { return QDir(cache_dirpath).filePath(relative); }
};

void write(const QString& filepath, const QByteArray& content) {
    QDir().mkpath(QFileInfo(filepath).path());
    QFile file(filepath);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray read(const QString& filepath) {
    QFile file(filepath);
    REQUIRE(file.open(QIODevice::ReadOnly));
    return file.readAll();
}

}  // namespace

TEST_CASE("The client's files are its own tree in the suite root, in lower case",
          "[user-directories]") {
    Home h;
    CHECK(suite_config_dirpath() == h.config(QStringLiteral("beebium")));
    CHECK(client_config_dirpath() == h.config(QStringLiteral("beebium/clients/gui")));
    CHECK(client_cache_dirpath() == h.cache(QStringLiteral("beebium/clients/gui")));
    CHECK(settings_filepath() == h.config(QStringLiteral("beebium/clients/gui/settings.conf")));
    CHECK(user_mappings_dirpath() ==
          h.config(QStringLiteral("beebium/clients/gui/keyboard-mappings")));
}

TEST_CASE("Without XDG variables the trees are under the home folder", "[user-directories]") {
    QTemporaryDir home;
    ScopedEnv home_env("HOME", home.path());
    ScopedEnv config("XDG_CONFIG_HOME", QString());
    ScopedEnv cache("XDG_CACHE_HOME", QString());
    ScopedEnv user("BEEBIUM_USER_DIRPATH", QString());
    CHECK(suite_config_dirpath() == QDir(home.path()).filePath(QStringLiteral(".config/beebium")));
    CHECK(client_cache_dirpath() ==
          QDir(home.path()).filePath(QStringLiteral(".cache/beebium/clients/gui")));
}

TEST_CASE("BEEBIUM_USER_DIRPATH replaces the whole suite root, as for the server",
          "[user-directories]") {
    Home h;
    const QString elsewhere = h.dir.filePath(QStringLiteral("elsewhere"));
    ScopedEnv user("BEEBIUM_USER_DIRPATH", elsewhere);
    CHECK(suite_config_dirpath() == elsewhere);
    CHECK(settings_filepath() == QDir(elsewhere).filePath(QStringLiteral("clients/gui/settings.conf")));
}

TEST_CASE("The settings are read from and written to settings.conf in the client's tree",
          "[user-directories][settings]") {
    Home h;
    {
        ClientSettings settings;
        settings.remember_connection({"localhost", 48875});
    }
    CHECK(QFileInfo::exists(h.config(QStringLiteral("beebium/clients/gui/settings.conf"))));
    ClientSettings reopened;
    REQUIRE(reopened.recent_connections().size() == 1);
}

TEST_CASE("The old capitalised trees are folded into the client's own",
          "[user-directories][coalesce]") {
    Home h;
    write(h.config(QStringLiteral("Beebium/Beebium.conf")), "[connections]\n");
    write(h.config(QStringLiteral("Beebium/keyboard-mappings/Mine.json")), "mine");
    write(h.cache(QStringLiteral("Beebium/servers/one.log")), "log");
    write(h.cache(QStringLiteral("Beebium/thumbnails/a.png")), "png");

    coalesce_user_directories();

    CHECK(read(h.config(QStringLiteral("beebium/clients/gui/settings.conf"))) == "[connections]\n");
    CHECK(read(h.config(QStringLiteral("beebium/clients/gui/keyboard-mappings/Mine.json"))) == "mine");
    CHECK(read(h.cache(QStringLiteral("beebium/clients/gui/servers/one.log"))) == "log");
    CHECK(read(h.cache(QStringLiteral("beebium/clients/gui/thumbnails/a.png"))) == "png");
    // Emptied, so gone.
    CHECK_FALSE(QFileInfo::exists(h.config(QStringLiteral("Beebium"))));
    CHECK_FALSE(QFileInfo::exists(h.cache(QStringLiteral("Beebium"))));
}

TEST_CASE("A file already at the new name wins, and the old one stays where it is",
          "[user-directories][coalesce]") {
    Home h;
    write(h.config(QStringLiteral("Beebium/Beebium.conf")), "old");
    write(h.config(QStringLiteral("beebium/clients/gui/settings.conf")), "new");
    write(h.config(QStringLiteral("Beebium/keyboard-mappings/Mine.json")), "old mine");
    write(h.config(QStringLiteral("beebium/clients/gui/keyboard-mappings/Mine.json")), "new mine");
    write(h.config(QStringLiteral("Beebium/keyboard-mappings/Other.json")), "other");

    coalesce_user_directories();

    CHECK(read(h.config(QStringLiteral("beebium/clients/gui/settings.conf"))) == "new");
    CHECK(read(h.config(QStringLiteral("Beebium/Beebium.conf"))) == "old");
    CHECK(read(h.config(QStringLiteral("beebium/clients/gui/keyboard-mappings/Mine.json"))) == "new mine");
    CHECK(read(h.config(QStringLiteral("Beebium/keyboard-mappings/Mine.json"))) == "old mine");
    CHECK(read(h.config(QStringLiteral("beebium/clients/gui/keyboard-mappings/Other.json"))) == "other");
    CHECK_FALSE(QFileInfo::exists(h.config(QStringLiteral("Beebium/keyboard-mappings/Other.json"))));
}

TEST_CASE("Nothing in the old tree but the client's own files is moved or removed",
          "[user-directories][coalesce]") {
    Home h;
    write(h.config(QStringLiteral("Beebium/Beebium.conf")), "conf");
    write(h.config(QStringLiteral("Beebium/notes.txt")), "notes");

    coalesce_user_directories();

    CHECK(read(h.config(QStringLiteral("beebium/clients/gui/settings.conf"))) == "conf");
    CHECK(read(h.config(QStringLiteral("Beebium/notes.txt"))) == "notes");
    CHECK_FALSE(QFileInfo::exists(h.config(QStringLiteral("beebium/clients/gui/notes.txt"))));
}

TEST_CASE("Where the two spellings are one directory nothing is done",
          "[user-directories][coalesce]") {
    Home h;
    // A case-insensitive filesystem, as a link: both names reach one folder.
    write(h.config(QStringLiteral("beebium/Beebium.conf")), "conf");
    std::filesystem::create_directory_symlink("beebium",
                                              h.config(QStringLiteral("Beebium")).toStdString());
    write(h.cache(QStringLiteral("beebium/clients/gui/servers/one.log")), "log");
    std::filesystem::create_directory_symlink("beebium",
                                              h.cache(QStringLiteral("Beebium")).toStdString());

    coalesce_user_directories();

    CHECK(read(h.config(QStringLiteral("beebium/Beebium.conf"))) == "conf");
    CHECK_FALSE(QFileInfo::exists(h.config(QStringLiteral("beebium/clients/gui/settings.conf"))));
    CHECK(read(h.cache(QStringLiteral("beebium/clients/gui/servers/one.log"))) == "log");
    CHECK(QFileInfo(h.config(QStringLiteral("Beebium"))).isSymLink());
}

TEST_CASE("With BEEBIUM_USER_DIRPATH set the user's own old tree is left alone",
          "[user-directories][coalesce]") {
    Home h;
    const QString elsewhere = h.dir.filePath(QStringLiteral("elsewhere"));
    ScopedEnv user("BEEBIUM_USER_DIRPATH", elsewhere);
    write(h.config(QStringLiteral("Beebium/Beebium.conf")), "conf");

    coalesce_user_directories();

    CHECK(read(h.config(QStringLiteral("Beebium/Beebium.conf"))) == "conf");
    CHECK_FALSE(QFileInfo::exists(QDir(elsewhere).filePath(QStringLiteral("clients/gui/settings.conf"))));
}
