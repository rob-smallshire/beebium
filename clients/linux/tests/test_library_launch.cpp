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

// The disc library against a real server (client specification 9.8): a
// beebium-model-b-plus-128k on the Music 5000 preset, whose own library of
// Amplinex discs is all the server lists, the built-in discs hidden. It
// spawns a server and leaves a working copy behind, so it runs only when
// BEEBIUM_LIBRARY_INTEGRATION is set, and keeps everything per-user in a
// temporary directory.

#include "app/ClientSettings.hpp"
#include "app/SessionDiscs.hpp"
#include "app/StorageSidebar.hpp"
#include "servers/ServerLauncher.hpp"

#include "RealServer.hpp"
#include "WaitUntil.hpp"

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QUuid>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

namespace {

const QString AMPLINEX_ID = QStringLiteral("amplinex_001");
const QString AMPLINEX_TITLE = QStringLiteral("Amplinex 001");

QString plus_128k_filepath() {
    const QString model_b = RealServer::executable_filepath();
    if (model_b.isEmpty()) {
        return {};
    }
    const QString filepath =
        QFileInfo(model_b).absoluteDir().filePath(QStringLiteral("beebium-model-b-plus-128k"));
    const QFileInfo info(filepath);
    return info.isFile() && info.isExecutable() ? filepath : QString();
}

QAction* menu_action(QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

}  // namespace

TEST_CASE("A real server's library disc is lent by id, shown borrowed, saved and restored",
          "[storage][library][real-server]") {
    if (QProcessEnvironment::systemEnvironment().value(QStringLiteral("BEEBIUM_LIBRARY_INTEGRATION")).isEmpty()) {
        SKIP("Set BEEBIUM_LIBRARY_INTEGRATION to run the library against a real server.");
    }
    const QString executable = plus_128k_filepath();
    if (executable.isEmpty()) {
        SKIP("No beebium-model-b-plus-128k beside BEEBIUM_TEST_SERVER_FILEPATH to run.");
    }
    if (!QFileInfo(QFileInfo(executable).absoluteDir().filePath(QStringLiteral("discs/library"))).isDir()) {
        SKIP("No staged disc library (discs/library) beside the server.");
    }
    // The working copy and anything else per-user, away from the real user's.
    QTemporaryDir user;
    REQUIRE(user.isValid());
    qputenv("BEEBIUM_USER_DIRPATH", user.path().toLocal8Bit());

    QTemporaryDir logs;
    const QString provenance_uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QStringList arguments = preset_launch_arguments(QStringLiteral("model-b-plus-128k-music-5000"), 1,
                                                    provenance_uuid, QString());
    arguments.removeAll(QStringLiteral("--advertise"));
    ServerLauncher launcher(logs.path());
    std::optional<LaunchResult> result;
    launcher.launch(executable, arguments, provenance_uuid,
                    [&](const LaunchResult& launched) { result = launched; }, 30000);
    REQUIRE(wait_until([&] { return result.has_value(); }, std::chrono::seconds(35)));
    const auto* server = std::get_if<LaunchedServer>(&*result);
    if (!server) {
        FAIL(std::get<LaunchFailure>(*result).server_message.toStdString());
    }
    const qint64 pid = server->pid;
    struct Stop {
        qint64 pid;
        ~Stop() {
            terminate_process(pid);
            wait_until([&] { return !process_alive(pid); }, std::chrono::seconds(10));
        }
    } stop{pid};
    auto channel = grpc::CreateChannel("127.0.0.1:" + std::to_string(server->port),
                                       grpc::InsecureChannelCredentials());

    SessionDiscs discs;
    discs.start(channel);
    QTemporaryDir settings_dir;
    ClientSettings settings(settings_dir.filePath(QStringLiteral("Beebium.conf")));
    StorageSidebar sidebar(discs, &settings, [] { return true; });
    sidebar.show();
    REQUIRE(wait_until([&] { return sidebar.rows().size() == 2 && !discs.library_discs().empty(); },
                       std::chrono::seconds(10)));

    // The preset's seventeen discs, usable here, sorted by title; no built-in ones.
    const std::vector<LibraryEntry> visible = visible_library_entries(discs.library_discs());
    CHECK(visible.size() == 17);
    CHECK(std::all_of(visible.begin(), visible.end(), [](const LibraryEntry& disc) { return disc.from_preset; }));
    REQUIRE_FALSE(visible.empty());
    CHECK(visible.front().title == AMPLINEX_TITLE);

    // The preset boots with Amplinex 001 in a drive; start from two empty ones.
    for (const DriveInfo& drive : discs.drives()) {
        if (drive.state != DriveInfo::State::empty) {
            discs.eject(drive.number, true);
        }
    }
    REQUIRE(wait_until(
        [&] {
            return discs.drive(0)->state == DriveInfo::State::empty &&
                   discs.drive(1)->state == DriveInfo::State::empty;
        },
        std::chrono::seconds(10)));

    // Lent by id from the menu: the row shows its title and the badge.
    DriveRow* row = sidebar.row(0);
    Q_EMIT row->browse_menu()->aboutToShow();
    QAction* library = menu_action(row->browse_menu(), QStringLiteral("Library"));
    REQUIRE(library);
    QAction* amplinex = menu_action(library->menu(), AMPLINEX_TITLE);
    REQUIRE(amplinex);
    amplinex->trigger();
    REQUIRE(wait_until([&] { return row->shows_library_badge(); }, std::chrono::seconds(10)));
    CHECK(row->state_text() == AMPLINEX_TITLE);
    CHECK(discs.drive(0)->library_id == AMPLINEX_ID);
    CHECK(discs.drive(0)->disc_url == AMPLINEX_ID);  // the bare id, no file URL
    CHECK(std::unique_ptr<QMenu>(row->make_path_menu()) == nullptr);
    CHECK(settings.recent_discs().isEmpty());

    // The same library disc in the other drive is refused, by its kind.
    discs.insert_from_library(1, AMPLINEX_ID, AMPLINEX_TITLE);
    REQUIRE(wait_until([&] { return sidebar.row(1)->message().kind == DriveMessage::Kind::failure; },
                       std::chrono::seconds(10)));
    CHECK(sidebar.row(1)->message().marker == QStringLiteral("Already in other drive"));

    // Save a Copy: the working copy, as it stands, to a file of the user's.
    REQUIRE(row->offers_library_actions());
    QTemporaryDir copies;
    row->save_copy_to(copies.filePath(QStringLiteral("Amplinex")));
    REQUIRE(wait_until([&] { return row->message().kind != DriveMessage::Kind::none; },
                       std::chrono::seconds(10)));
    CHECK(row->message().kind == DriveMessage::Kind::notice);
    const QStringList saved = QDir(copies.path()).entryList(QDir::Files);
    REQUIRE(saved.size() == 1);
    CHECK(saved.front().startsWith(QStringLiteral("Amplinex.")));
    CHECK(QFileInfo(copies.filePath(saved.front())).size() > 0);

    // Restore Original, once confirmed: still borrowed, still in the drive.
    row->set_confirm_restore([](const QString&) { return true; });
    row->clear_message();
    row->restore_original();
    REQUIRE(wait_until(
        [&] {
            return discs.drive(0)->state == DriveInfo::State::loaded && discs.drive(0)->borrowed() &&
                   row->shows_library_badge();
        },
        std::chrono::seconds(10)));
    CHECK(row->message().kind == DriveMessage::Kind::none);
    discs.stop();
}
