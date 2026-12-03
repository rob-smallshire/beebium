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

// A connection's pointing devices against an in-process PointerService
// (client specification 15): listed once, one stream each way per device,
// events in order, and every stream ended by stop().

#include "connection/PointerClient.hpp"

#include "ScriptedPointerService.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <thread>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;
using namespace std::chrono_literals;

namespace {

template <typename Predicate>
bool eventually(Predicate predicate, std::chrono::milliseconds timeout = 5000ms) {
    const auto until = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > until) {
            return false;
        }
        std::this_thread::sleep_for(2ms);
    }
    return true;
}

struct Rig {
    ScriptedPointerService service;
    std::unique_ptr<grpc::Server> server;
    std::shared_ptr<grpc::Channel> channel;
    std::atomic<int> listed{0};
    std::atomic<int> statuses{0};
    std::atomic<int> ended{0};

    Rig() {
        int port = 0;
        grpc::ServerBuilder builder;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        builder.RegisterService(&service);
        server = builder.BuildAndStart();
        channel = grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                      grpc::InsecureChannelCredentials());
    }
    ~Rig() { server->Shutdown(std::chrono::system_clock::now() + 1s); }

    PointerClient::Callbacks callbacks() {
        return {[this](const auto&) { ++listed; }, [this](const auto&) { ++statuses; },
                [this](const auto&) { ++ended; }};
    }
};

beebium::PointerEvent event(std::uint64_t sequence) {
    beebium::PointerEvent event;
    event.set_pointer_id("amx-mouse");
    event.set_sequence(sequence);
    event.set_left_display(true);
    return event;
}

}  // namespace

TEST_CASE("A machine with no pointing device has no pointer streams", "[pointer][client]") {
    Rig rig;
    PointerClient client(rig.channel, rig.callbacks());
    client.start();
    REQUIRE(eventually([&] { return rig.service.listings == 1; }));
    client.send(event(1));
    client.stop();
    CHECK(rig.listed == 0);
    CHECK(rig.service.streams_open == 0);
    CHECK(rig.service.streams_finished == 0);
    CHECK(rig.service.watchers == 0);
}

TEST_CASE("Events reach the device's stream in order, and stopping sends what is queued",
          "[pointer][client]") {
    Rig rig;
    rig.service.pointers = {amx_mouse()};
    PointerClient client(rig.channel, rig.callbacks());
    client.start();
    REQUIRE(eventually([&] { return rig.listed == 1; }));
    for (std::uint64_t sequence = 1; sequence <= 100; ++sequence) {
        client.send(event(sequence));
    }
    client.stop();
    CHECK(rig.service.streams_finished == 1);
    const auto received = rig.service.received();
    REQUIRE(received.size() == 100);
    for (std::size_t i = 0; i < received.size(); ++i) {
        CHECK(received[i].sequence() == i + 1);
    }
    // Its own stop is no end to report.
    CHECK(rig.ended == 0);
    CHECK(eventually([&] { return rig.service.watchers == 0; }));
}

TEST_CASE("The device's status is watched", "[pointer][client]") {
    Rig rig;
    rig.service.pointers = {amx_mouse()};
    PointerClient client(rig.channel, rig.callbacks());
    client.start();
    rig.service.push(following());
    CHECK(eventually([&] { return rig.statuses == 1; }));
}

TEST_CASE("A stream the server ends is reported", "[pointer][client]") {
    Rig rig;
    rig.service.pointers = {amx_mouse()};
    rig.service.refuse_events = grpc::StatusCode::INVALID_ARGUMENT;
    PointerClient client(rig.channel, rig.callbacks());
    client.start();
    REQUIRE(eventually([&] { return rig.listed == 1; }));
    // The refusal is seen by the write after it.
    std::uint64_t sequence = 0;
    CHECK(eventually([&] {
        client.send(event(++sequence));
        return rig.ended == 1;
    }));
}

TEST_CASE("Stopping a client whose server has gone does not wait on it", "[pointer][client]") {
    Rig rig;
    rig.service.pointers = {amx_mouse()};
    PointerClient client(rig.channel, rig.callbacks());
    client.start();
    REQUIRE(eventually([&] { return rig.listed == 1; }));
    rig.server->Shutdown(std::chrono::system_clock::now());
    const auto before = std::chrono::steady_clock::now();
    client.stop();
    CHECK(std::chrono::steady_clock::now() - before < 3s);
}
