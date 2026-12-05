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

#include "app/ClientSettings.hpp"

#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

using namespace beebium::linux_client;

TEST_CASE("Remembered connections persist across runs, most recent first",
          "[settings]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        settings.remember_connection({"localhost", 48875});
        settings.remember_connection({"host-a.local", 48875});
        settings.remember_connection({"localhost", 48875});
    }
    ClientSettings reopened(filepath);
    const auto recents = reopened.recent_connections();
    REQUIRE(recents.size() == 2);
    CHECK(recents[0] == Endpoint{"localhost", 48875});
    CHECK(recents[1] == Endpoint{"host-a.local", 48875});
}

TEST_CASE("The recents are capped", "[settings]") {
    QTemporaryDir directory;
    ClientSettings settings(directory.filePath(QStringLiteral("Beebium.conf")));
    for (int port = 1; port <= 15; ++port) {
        settings.remember_connection({"host", static_cast<std::uint16_t>(port)});
    }
    const auto recents = settings.recent_connections();
    CHECK(recents.size() == ClientSettings::RECENT_CONNECTIONS_CAP);
    CHECK(recents.front().port == 15);
}

TEST_CASE("An entry that no longer parses is skipped", "[settings]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        QSettings raw(filepath, QSettings::IniFormat);
        raw.setValue(QStringLiteral("connections/recent"),
                     QStringList{QStringLiteral("good:48875"), QStringLiteral("bad:0")});
    }
    ClientSettings settings(filepath);
    REQUIRE(settings.recent_connections().size() == 1);
}

TEST_CASE("Saved machines are remembered most recent first, by one path each",
          "[settings][machines]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        settings.remember_machine(QStringLiteral("/home/u/Elite.beebium-machine"));
        settings.remember_machine(QStringLiteral("/home/u/Repton.beebium-machine"));
        // The same machine by another spelling of its path.
        settings.remember_machine(QStringLiteral("/home/u/./Elite.beebium-machine/"));
    }
    ClientSettings reopened(filepath);
    CHECK(reopened.recent_machines() ==
          QStringList{QStringLiteral("/home/u/Elite.beebium-machine"),
                      QStringLiteral("/home/u/Repton.beebium-machine")});
}

TEST_CASE("A saved machine can be forgotten, or all of them", "[settings][machines]") {
    QTemporaryDir directory;
    ClientSettings settings(directory.filePath(QStringLiteral("Beebium.conf")));
    settings.remember_machine(QStringLiteral("/m/A.beebium-machine"));
    settings.remember_machine(QStringLiteral("/m/B.beebium-machine"));
    settings.forget_machine(QStringLiteral("/m/A.beebium-machine/"));
    CHECK(settings.recent_machines() == QStringList{QStringLiteral("/m/B.beebium-machine")});
    settings.clear_machines();
    CHECK(settings.recent_machines().isEmpty());
}

TEST_CASE("The recent saved machines are capped", "[settings][machines]") {
    QTemporaryDir directory;
    ClientSettings settings(directory.filePath(QStringLiteral("Beebium.conf")));
    for (std::size_t i = 0; i < ClientSettings::RECENT_MACHINES_CAP + 5; ++i) {
        settings.remember_machine(QStringLiteral("/m/%1.beebium-machine").arg(i));
    }
    CHECK(static_cast<std::size_t>(settings.recent_machines().size()) ==
          ClientSettings::RECENT_MACHINES_CAP);
    CHECK(settings.recent_machines().front() ==
          QStringLiteral("/m/%1.beebium-machine").arg(ClientSettings::RECENT_MACHINES_CAP + 4));
}

TEST_CASE("Recent discs are kept newest first, one per path, ten at most",
          "[settings][discs]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        for (int i = 0; i < 12; ++i) {
            settings.remember_disc(QStringLiteral("/d/%1.ssd").arg(i));
        }
        settings.remember_disc(QStringLiteral("/d/./5.ssd"));  // again, by another spelling
    }
    ClientSettings reopened(filepath);
    const QStringList discs = reopened.recent_discs();
    CHECK(static_cast<std::size_t>(discs.size()) == ClientSettings::RECENT_DISCS_CAP);
    CHECK(discs.front() == QStringLiteral("/d/5.ssd"));
    CHECK(discs.count(QStringLiteral("/d/5.ssd")) == 1);
    CHECK(discs[1] == QStringLiteral("/d/11.ssd"));
    reopened.clear_discs();
    CHECK(reopened.recent_discs().isEmpty());
}

TEST_CASE("Recent tapes are kept apart from discs, newest first, one per path, ten at most",
          "[settings][tapes]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        settings.remember_disc(QStringLiteral("/d/Elite.ssd"));
        for (int i = 0; i < 12; ++i) {
            settings.remember_tape(QStringLiteral("/t/%1.uef").arg(i));
        }
        settings.remember_tape(QStringLiteral("/t/./5.uef"));  // again, by another spelling
    }
    ClientSettings reopened(filepath);
    const QStringList tapes = reopened.recent_tapes();
    CHECK(static_cast<std::size_t>(tapes.size()) == ClientSettings::RECENT_TAPES_CAP);
    CHECK(tapes.front() == QStringLiteral("/t/5.uef"));
    CHECK(tapes.count(QStringLiteral("/t/5.uef")) == 1);
    CHECK(tapes[1] == QStringLiteral("/t/11.uef"));
    CHECK(reopened.recent_discs() == QStringList{QStringLiteral("/d/Elite.ssd")});
    reopened.clear_tapes();
    CHECK(reopened.recent_tapes().isEmpty());
    CHECK(reopened.recent_discs().size() == 1);
}

TEST_CASE("A recent tape is forgotten by any spelling of its path, the rest kept in order",
          "[settings][tapes]") {
    QTemporaryDir directory;
    ClientSettings settings(directory.filePath(QStringLiteral("Beebium.conf")));
    settings.remember_tape(QStringLiteral("/t/a.uef"));
    settings.remember_tape(QStringLiteral("/t/b.uef"));
    settings.remember_tape(QStringLiteral("/t/c.uef"));
    settings.forget_tape(QStringLiteral("/t/./b.uef"));
    CHECK(settings.recent_tapes() == QStringList{QStringLiteral("/t/c.uef"), QStringLiteral("/t/a.uef")});
    settings.forget_tape(QStringLiteral("/t/never.uef"));
    CHECK(settings.recent_tapes().size() == 2);
}

TEST_CASE("Video defaults for new windows persist across runs: style, pixels, boxing colour",
          "[settings][video]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        CHECK(settings.video_defaults() == VideoSettings{});
        VideoSettings chosen;
        chosen.style = DisplayStyle::debug;
        chosen.pixels = PixelShape::crisp;
        chosen.boxing = Rgb{200, 10, 20};
        chosen.edge_margin_percent = 9;  // per window, never a default
        settings.set_video_defaults(chosen);
    }
    ClientSettings reopened(filepath);
    const VideoSettings defaults = reopened.video_defaults();
    CHECK(defaults.style == DisplayStyle::debug);
    CHECK(defaults.pixels == PixelShape::crisp);
    CHECK(defaults.boxing == Rgb{200, 10, 20});
    CHECK(defaults.edge_margin_percent == VideoSettings{}.edge_margin_percent);
    CHECK(defaults.edge_margin_colour == VideoSettings{}.edge_margin_colour);
    CHECK(reopened.store().value(QStringLiteral("video/defaultStyle")).toString() ==
          QStringLiteral("debug"));
    CHECK(reopened.store().value(QStringLiteral("video/defaultPixels")).toString() ==
          QStringLiteral("crisp"));
    CHECK(reopened.store().value(QStringLiteral("video/defaultBoxingColour")).toString() ==
          QStringLiteral("#c80a14"));
}

TEST_CASE("Video defaults that no longer read fall back to the built-in ones",
          "[settings][video]") {
    QTemporaryDir directory;
    ClientSettings settings(directory.filePath(QStringLiteral("Beebium.conf")));
    settings.store().setValue(QStringLiteral("video/defaultStyle"), QStringLiteral("sepia"));
    settings.store().setValue(QStringLiteral("video/defaultPixels"), 7);
    settings.store().setValue(QStringLiteral("video/defaultBoxingColour"), QStringLiteral("blue-ish"));
    CHECK(settings.video_defaults() == VideoSettings{});
}

TEST_CASE("Mode 7 copies as character codes until displayed characters are chosen, across runs",
          "[settings][screen-text]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        CHECK(settings.mode7_characters() == Mode7Characters::codes);
        settings.set_mode7_characters(Mode7Characters::displayed);
        CHECK(settings.mode7_characters() == Mode7Characters::displayed);
    }
    ClientSettings again(filepath);
    CHECK(again.mode7_characters() == Mode7Characters::displayed);
    again.set_mode7_characters(Mode7Characters::codes);
    CHECK(again.mode7_characters() == Mode7Characters::codes);
    // A value no longer understood is the default.
    again.store().setValue(QStringLiteral("screenText/mode7Characters"), QStringLiteral("semaphore"));
    CHECK(again.mode7_characters() == Mode7Characters::codes);
}

TEST_CASE("The host pointer's state is kept across runs, Shown When Apart by default",
          "[settings][pointer]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    {
        ClientSettings settings(filepath);
        CHECK(settings.host_pointer_state() == HostPointerState::shown_when_apart);
        settings.set_host_pointer_state(HostPointerState::hidden);
    }
    CHECK(ClientSettings(filepath).host_pointer_state() == HostPointerState::hidden);
    {
        ClientSettings settings(filepath);
        settings.set_host_pointer_state(HostPointerState::shown);
    }
    CHECK(ClientSettings(filepath).host_pointer_state() == HostPointerState::shown);
    // A value no longer understood is the default.
    ClientSettings again(filepath);
    again.store().setValue(QStringLiteral("view/hostPointer"), QStringLiteral("translucent"));
    CHECK(again.host_pointer_state() == HostPointerState::shown_when_apart);
}

TEST_CASE("The old Show Host Pointer checkmark becomes a state once", "[settings][pointer]") {
    QTemporaryDir directory;
    const QString filepath = directory.filePath(QStringLiteral("Beebium.conf"));
    const QString old_key = QStringLiteral("view/showHostPointer");
    {
        ClientSettings settings(filepath);
        settings.store().setValue(old_key, true);
        CHECK(settings.host_pointer_state() == HostPointerState::shown);
        CHECK_FALSE(settings.store().contains(old_key));
    }
    {
        ClientSettings settings(filepath);
        CHECK(settings.host_pointer_state() == HostPointerState::shown);
        // Once moved, the old key is not read again.
        settings.set_host_pointer_state(HostPointerState::hidden);
        settings.store().setValue(old_key, true);
        CHECK(settings.host_pointer_state() == HostPointerState::hidden);
    }
    {
        ClientSettings unchecked(directory.filePath(QStringLiteral("Unchecked.conf")));
        unchecked.store().setValue(old_key, false);
        CHECK(unchecked.host_pointer_state() == HostPointerState::shown_when_apart);
        CHECK_FALSE(unchecked.store().contains(old_key));
    }
}
