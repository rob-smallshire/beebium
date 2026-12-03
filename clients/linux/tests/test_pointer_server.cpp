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

// The client's own pointer streams against a real server with an AMX Mouse
// and its ROM: the server finds the guest's pointer and keeps it under the
// host's (client specification 15).
//
// It runs a server, so only when BEEBIUM_POINTER_INTEGRATION is set; the
// server is BEEBIUM_POINTER_SERVER_PATH, else the other real-server tests'.

#include "app/SessionTyping.hpp"
#include "connection/PointerClient.hpp"

#include "RealServer.hpp"

#include <QProcessEnvironment>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <mutex>
#include <vector>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;

TEST_CASE("A real server keeps the AMX Mouse's pointer under the client's",
          "[pointer][real-server]") {
    const QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    if (environment.value(QStringLiteral("BEEBIUM_POINTER_INTEGRATION")).isEmpty()) {
        SKIP("Set BEEBIUM_POINTER_INTEGRATION to run the pointer against a real server.");
    }
    const QString server_filepath = environment.value(QStringLiteral("BEEBIUM_POINTER_SERVER_PATH"));
    if (!server_filepath.isEmpty()) {
        qputenv("BEEBIUM_TEST_SERVER_FILEPATH", server_filepath.toLocal8Bit());
    }
    if (!RealServer::available()) {
        SKIP("No beebium-model-b to run.");
    }
    // Where the server keeps what it learns of pointers: not the user's own.
    QTemporaryDir user;
    REQUIRE(user.isValid());
    qputenv("BEEBIUM_USER_DIRPATH", user.path().toLocal8Bit());

    RealServer server;
    const bool started = server.start(
        std::chrono::seconds(30),
        {QStringLiteral("--amx-mouse"), QStringLiteral("--sideways"),
         QStringLiteral("slot=13:type=rom:image=%1/amx-super-rom_3_41.rom")
             .arg(QStringLiteral(BEEBIUM_ROMS_DIRPATH))});
    INFO(server.output().toStdString());
    REQUIRE(started);

    SessionTyping typing;
    typing.start(server.channel());
    REQUIRE(wait_until([&] { return typing.guest_ready(); }, 30s));
    bool typed = false;
    QObject::connect(&typing, &SessionTyping::paste_finished, [&] { typed = true; });
    typing.paste(QStringLiteral("MODE 4\n*MOUSE ON\n"));
    REQUIRE(wait_until([&] { return typed; }, 30s));

    std::mutex mutex;
    std::vector<beebium::PointerDescription> pointers;
    beebium::PointerStatus status;
    PointerClient client(server.channel(),
                         {[&](const auto& listed) {
                              std::lock_guard lock(mutex);
                              pointers = listed;
                          },
                          [&](const beebium::PointerStatus& latest) {
                              std::lock_guard lock(mutex);
                              status = latest;
                          },
                          {}});
    client.start();
    REQUIRE(wait_until([&] {
        std::lock_guard lock(mutex);
        return !pointers.empty();
    }));
    REQUIRE(pointers.size() == 1);
    CHECK(pointers[0].display_name() == "AMX Mouse");
    CHECK(pointers[0].buttons_size() == 3);

    // Back and forth, as a hand does, until the server has the guest's
    // pointer under this one.
    std::uint64_t sequence = 0;
    const auto move_to = [&](float x, float y) {
        beebium::PointerEvent event;
        event.set_pointer_id(pointers[0].pointer_id());
        event.set_sequence(++sequence);
        event.mutable_position()->set_x(x);
        event.mutable_position()->set_y(y);
        for (const auto& button : pointers[0].buttons()) {
            event.add_buttons()->set_id(button.id());
        }
        client.send(event);
    };
    for (int step = 0; step < 100; ++step) {
        const float along = static_cast<float>(step % 50 < 25 ? step % 25 : 25 - step % 25);
        move_to(100 + along * 4, 80 + along * 3);
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(20ms);
    }
    move_to(200, 150);
    // The event is acknowledged before the guest has moved: wait for its
    // pointer to arrive.
    const bool arrived = wait_until(
        [&] {
            std::lock_guard lock(mutex);
            return status.last_sequence() == sequence &&
                   status.observer() == beebium::POINTER_OBSERVER_MEMORY && status.converged() &&
                   status.has_guest_position() &&
                   std::abs(status.guest_position().x() - 200) <= 8 &&
                   std::abs(status.guest_position().y() - 150) <= 8;
        },
        15s);
    {
        std::lock_guard lock(mutex);
        INFO(status.DebugString());
        CHECK(arrived);
        CHECK_FALSE(status.constrained());
    }
    client.stop();
    typing.stop();
}
