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

// The host cursor over the display, and that no test can touch the real one.

#include "app/DisplayCursor.hpp"

#include "FakeHostPointer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

TEST_CASE("The display's cursor is asked only for a change", "[pointer][cursor]") {
    HostPointerLog log;
    DisplayCursor cursor;
    cursor.set_host_pointer(log.host_pointer());
    cursor.hide_for_rest(false);
    CHECK(log.hidden.empty());
    cursor.hide_for_rest(true);
    cursor.hide_for_rest(true);
    cursor.hide_for_rest(false);
    CHECK(log.hidden == std::vector<bool>{true, false});
}

TEST_CASE("A cursor given late is told what is wanted of it", "[pointer][cursor]") {
    HostPointerLog log;
    DisplayCursor cursor;
    cursor.hide_for_rest(true);
    cursor.set_host_pointer(log.host_pointer());
    CHECK(log.hidden == std::vector<bool>{true});
}

TEST_CASE("No test names anything that reaches the real cursor", "[pointer][guard]") {
    // Spelt in halves, so this file is searched like the rest.
    const std::vector<std::string> forbidden{
        std::string("QCursor") + "::setPos",
        std::string("setOverride") + "Cursor",
        std::string("QTest::") + "mouse",
        std::string("system_host") + "_pointer",
        std::string("SystemHost") + "Pointer",
    };
    int searched = 0;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator(BEEBIUM_LINUX_TESTS_DIRPATH)) {
        const std::string extension = entry.path().extension().string();
        if (extension != ".cpp" && extension != ".hpp") {
            continue;
        }
        ++searched;
        std::ifstream file(entry.path());
        std::stringstream text;
        text << file.rdbuf();
        for (const std::string& name : forbidden) {
            INFO(entry.path() << " mentions " << name);
            CHECK(text.str().find(name) == std::string::npos);
        }
    }
    CHECK(searched > 100);
}
