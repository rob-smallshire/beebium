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


// Telling apart saved machines of one name by their folders (#337): pure,
// so the macOS client can match it case for case.

#include "app/MachineDistinction.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace beebium::linux_client;

namespace {

const QString HOME = QStringLiteral("/home/ada");

QStringList folders(std::initializer_list<const char*> dirpaths) {
    QStringList list;
    for (const char* dirpath : dirpaths) {
        list << QString::fromUtf8(dirpath);
    }
    return distinguishing_folders(list, HOME);
}

}  // namespace

TEST_CASE("Machines in different folders are told apart by the folder's name",
          "[distinction]") {
    CHECK(folders({"/home/ada/Games/Master 128.beebium-machine",
                   "/home/ada/Work/Master 128.beebium-machine"}) ==
          QStringList({QStringLiteral("Games"), QStringLiteral("Work")}));
}

TEST_CASE("The home folder reads as a tilde", "[distinction]") {
    CHECK(folders({"/home/ada/Master 128.beebium-machine",
                   "/home/ada/Games/Master 128.beebium-machine"}) ==
          QStringList({QStringLiteral("~"), QStringLiteral("Games")}));
}

TEST_CASE("Folders of one name are told apart by as many more as it takes", "[distinction]") {
    CHECK(folders({"/home/ada/a/x/M.beebium-machine", "/home/ada/b/x/M.beebium-machine"}) ==
          QStringList({QStringLiteral("a/x"), QStringLiteral("b/x")}));
    // Each takes only as many as it needs.
    CHECK(folders({"/home/ada/a/x/M.beebium-machine", "/home/ada/b/x/M.beebium-machine",
                   "/home/ada/y/M.beebium-machine"}) ==
          QStringList({QStringLiteral("a/x"), QStringLiteral("b/x"), QStringLiteral("y")}));
    // Running out under home ends in the tilde.
    CHECK(folders({"/home/ada/x/M.beebium-machine", "/home/ada/b/x/M.beebium-machine"}) ==
          QStringList({QStringLiteral("~/x"), QStringLiteral("b/x")}));
}

TEST_CASE("A folder outside home, reaching the root, reads as absolute", "[distinction]") {
    CHECK(folders({"/home/ada/x/M.beebium-machine", "/mnt/x/M.beebium-machine"}) ==
          QStringList({QStringLiteral("~/x"), QStringLiteral("/mnt/x")}));
    CHECK(folders({"/M.beebium-machine", "/home/ada/M.beebium-machine"}) ==
          QStringList({QStringLiteral("/"), QStringLiteral("~")}));
}

TEST_CASE("A home of a longer name is not home", "[distinction]") {
    CHECK(folders({"/home/adaline/M.beebium-machine", "/home/ada/M.beebium-machine"}) ==
          QStringList({QStringLiteral("adaline"), QStringLiteral("~")}));
}

TEST_CASE("Trailing slashes and dots in a path change nothing", "[distinction]") {
    CHECK(folders({"/home/ada/Games/./M.beebium-machine/", "/home/ada/Work/M.beebium-machine"}) ==
          QStringList({QStringLiteral("Games"), QStringLiteral("Work")}));
}

TEST_CASE("Only machines whose names clash show a folder", "[distinction]") {
    const QStringList names{QStringLiteral("Master 128"), QStringLiteral("Elite"),
                            QStringLiteral("Master 128"), QStringLiteral("Repton")};
    const QStringList dirpaths{QStringLiteral("/home/ada/Games/Master 128.beebium-machine"),
                               QStringLiteral("/home/ada/Games/Elite.beebium-machine"),
                               QStringLiteral("/home/ada/Work/Master 128.beebium-machine"),
                               QStringLiteral("/home/ada/Work/Repton.beebium-machine")};
    CHECK(name_clash_folders(names, dirpaths, HOME) ==
          QStringList({QStringLiteral("Games"), QString(), QStringLiteral("Work"), QString()}));
}

TEST_CASE("A machine with no directory clashes with nothing", "[distinction]") {
    // A transient machine and a saved one of one name keep their plain names.
    const QStringList names{QStringLiteral("Model B"), QStringLiteral("Model B")};
    CHECK(name_clash_folders(names, {QString(), QStringLiteral("/home/ada/Model B.beebium-machine")},
                             HOME) == QStringList({QString(), QString()}));
    // Two transients likewise.
    CHECK(name_clash_folders(names, {QString(), QString()}, HOME) ==
          QStringList({QString(), QString()}));
}

TEST_CASE("Names clash only when they are the same, case and all", "[distinction]") {
    const QStringList names{QStringLiteral("Elite"), QStringLiteral("elite")};
    CHECK(name_clash_folders(names,
                             {QStringLiteral("/home/ada/a/Elite.beebium-machine"),
                              QStringLiteral("/home/ada/b/elite.beebium-machine")},
                             HOME) == QStringList({QString(), QString()}));
}
