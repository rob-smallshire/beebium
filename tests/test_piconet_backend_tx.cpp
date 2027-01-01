// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#include <catch2/catch_test_macros.hpp>

#include "beebium/econet/PiconetBackend.hpp"
#include "beebium/econet/piconet/Base64.hpp"

#include "piconet/MockPiconetSerial.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace beebium;
using namespace beebium::piconet;
using beebium::piconet::test::MockPiconetSerial;

namespace {

// Convenience: build a PiconetBackend wired up to a mock and return both.
struct Wired {
    MockPiconetSerial* mock;
    std::unique_ptr<PiconetBackend> backend;
};

Wired make_backend(std::chrono::milliseconds result_timeout = PiconetConfig{}.result_timeout) {
    auto mock_owner = std::make_unique<MockPiconetSerial>();
    auto* mock = mock_owner.get();
    auto backend = std::make_unique<PiconetBackend>(
        PiconetConfig{"/dev/null", /*initial_station=*/0x02, result_timeout},
        std::move(mock_owner));
    // The constructor sends SET_STATION + SET_MODE LISTEN; tests in this
    // file are concerned with what send_frame() does on top of that, so
    // discard the construction-time writes from the mock's history.
    REQUIRE(mock->wait_for_writes(2));
    mock->clear_writes();
    return {mock, std::move(backend)};
}

NetworkFrame make_unicast(std::uint8_t dest_stn, std::uint8_t dest_net,
                          std::uint8_t ctrl, std::uint8_t port,
                          std::vector<std::uint8_t> data) {
    NetworkFrame f;
    f.type = FrameType::Unicast;
    f.dest_stn = dest_stn;
    f.dest_net = dest_net;
    f.src_stn = 0;  // ignored by Piconet -- it stamps its own SET_STATION value
    f.src_net = 0;
    f.control_byte = ctrl;
    f.port = port;
    f.data = std::move(data);
    return f;
}

// Poll receive_frame() until a frame arrives or timeout elapses. The
// backend's own threads produce them.
std::optional<NetworkFrame> wait_for_frame(PiconetBackend& backend) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto frame = backend.receive_frame()) {
            return frame;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return std::nullopt;
}

// True if the backend has written nothing since the mock was last cleared. A
// SET_STATION sent now goes out behind anything already queued, so once it has
// been written there is nothing still to come.
bool nothing_was_written(Wired& w) {
    w.backend->on_station_id_changed(77);
    return w.mock->wait_for_writes(1) &&
           w.mock->all_writes_concatenated() == "SET_STATION 77\r";
}

}  // namespace

TEST_CASE("PiconetBackend: send_frame(Unicast, FILES ctrl) issues TX without scout-extra",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    // Standard fileserver call: ctrl function code 0x00 (FILES). NFS uses
    // wire ctrl=0x80 (high bit + function code 0); FourWayHandshake stores
    // it post-mask as 0x00. PiconetBackend ORs the high bit back on for
    // the wire, producing decimal 128.
    const std::vector<std::uint8_t> payload{0xAA, 0xBB, 0xCC, 0xDD};
    w.backend->send_frame(make_unicast(0x32, 0, /*ctrl=*/0x00, 0x99, payload));

    REQUIRE(w.mock->wait_for_writes(1));
    REQUIRE(w.mock->write_count() == 1);
    const std::string expected =
        "TX 50 0 128 153 " + encode_base64(payload) + "\r";
    CHECK(w.mock->write_as_string(0) == expected);
}

TEST_CASE("PiconetBackend: send_frame(Unicast, USERPROC ctrl) splits scout-extra from data",
          "[piconet][backend][tx]") {
    // CTRL_USERPROC = 0x04 (post-mask) carries 4 scout-extra bytes per
    // FourWayHandshake::scout_payload_size. Wire byte is 0x84 (= decimal 132).
    auto w = make_backend();
    const std::vector<std::uint8_t> nf_data{
        0x11, 0x22, 0x33, 0x44,  // scout extra (4 bytes for USERPROC)
        0xDE, 0xAD, 0xBE, 0xEF   // data payload
    };
    w.backend->send_frame(make_unicast(254, 0, /*ctrl=*/0x04, 0, nf_data));

    REQUIRE(w.mock->wait_for_writes(1));
    REQUIRE(w.mock->write_count() == 1);
    const std::vector<std::uint8_t> expected_scout{0x11, 0x22, 0x33, 0x44};
    const std::vector<std::uint8_t> expected_data{0xDE, 0xAD, 0xBE, 0xEF};
    const std::string expected =
        "TX 254 0 132 0 " + encode_base64(expected_data)
                          + " " + encode_base64(expected_scout) + "\r";
    CHECK(w.mock->write_as_string(0) == expected);
}

TEST_CASE("PiconetBackend: send_frame(Unicast, POKE ctrl) splits 8 scout-extra bytes",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    // CTRL_POKE = 0x02 (post-mask) carries 8 scout-extra bytes. Wire byte
    // is 0x82 (= decimal 130).
    const std::vector<std::uint8_t> nf_data{
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,  // scout extra
        0xFF, 0xFE  // data payload
    };
    w.backend->send_frame(make_unicast(1, 0, /*ctrl=*/0x02, 0, nf_data));

    REQUIRE(w.mock->wait_for_writes(1));
    REQUIRE(w.mock->write_count() == 1);
    const std::vector<std::uint8_t> expected_scout{
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    const std::vector<std::uint8_t> expected_data{0xFF, 0xFE};
    const std::string expected =
        "TX 1 0 130 0 " + encode_base64(expected_data)
                        + " " + encode_base64(expected_scout) + "\r";
    CHECK(w.mock->write_as_string(0) == expected);
}

TEST_CASE("PiconetBackend: send_frame(Broadcast) prepends ctrl and port to data",
          "[piconet][backend][tx]") {
    // FourWayHandshake puts the broadcast payload (after ctrl+port) in
    // nf.data, with ctrl/port in the named fields. Piconet's BCAST
    // command takes the bytes that go on the wire AFTER the 4-byte
    // address header, which means [ctrl, port, payload...]. The backend
    // must reconstruct that.
    auto w = make_backend();
    NetworkFrame f;
    f.type = FrameType::Broadcast;
    f.dest_stn = 0xFF;
    f.dest_net = 0xFF;
    f.control_byte = 0x02;  // Post-mask -- PiconetBackend ORs 0x80 for the wire.
    f.port = 0x9C;
    f.data = {0xCA, 0xFE, 0xBA, 0xBE};

    w.backend->send_frame(f);

    REQUIRE(w.mock->wait_for_writes(1));
    REQUIRE(w.mock->write_count() == 1);
    const std::vector<std::uint8_t> expected_wire{
        0x82, 0x9C, 0xCA, 0xFE, 0xBA, 0xBE};
    CHECK(w.mock->write_as_string(0) == "BCAST " + encode_base64(expected_wire) + "\r");
}

TEST_CASE("PiconetBackend: send_frame(Immediate) issues TX with port 0 and no scout-extra",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    // Outbound immediate, e.g. MachinePeek. The wire ctrl byte is 0x88
    // (high bit + function code 0x08); FourWayHandshake stores the
    // post-mask 0x08, and PiconetBackend ORs the high bit back on.
    NetworkFrame f;
    f.type = FrameType::Immediate;
    f.dest_stn = 5;
    f.dest_net = 0;
    f.control_byte = 0x08;  // Post-mask MachinePeek; wire becomes 0x88 (decimal 136).
    f.port = 0;  // Immediates always port 0
    f.data = {};

    w.backend->send_frame(f);

    REQUIRE(w.mock->wait_for_writes(1));
    REQUIRE(w.mock->write_count() == 1);
    CHECK(w.mock->write_as_string(0) == "TX 5 0 136 0 \r");
}

TEST_CASE("PiconetBackend: send_frame(Ack) is dropped silently",
          "[piconet][backend][tx]") {
    // FourWayHandshake's synthesised Ack frames have nowhere to go --
    // Piconet's wire-level handshake completed before the host saw
    // TX_RESULT.
    auto w = make_backend();
    NetworkFrame f;
    f.type = FrameType::Ack;
    f.dest_stn = 32;
    f.dest_net = 0;
    f.control_byte = 0x80;
    f.port = 0x99;

    w.backend->send_frame(f);
    CHECK(nothing_was_written(w));
}

TEST_CASE("PiconetBackend: send_frame(ImmReply) is dropped silently",
          "[piconet][backend][tx]") {
    // Piconet's REPLY path is unsupported (the firmware feature was
    // abandoned upstream); we cannot deliver host-generated replies to
    // inbound immediate operations. Drop them; FourWayHandshake's
    // watchdog handles cleanup.
    auto w = make_backend();
    NetworkFrame f;
    f.type = FrameType::ImmReply;
    f.dest_stn = 32;
    f.dest_net = 0;
    f.data = {0x55, 0x4A, 0x00, 0x05};  // Pretend MachinePeek-style reply

    w.backend->send_frame(f);
    CHECK(nothing_was_written(w));
}

TEST_CASE("PiconetBackend: send_frame(RawFrame) is dropped silently",
          "[piconet][backend][tx]") {
    // PiconetBackend always runs in aun_mode (FourWayHandshake decorator
    // active), so RawFrame should never reach it. Defensive drop.
    auto w = make_backend();
    NetworkFrame f;
    f.type = FrameType::RawFrame;
    f.data = {0x01, 0x02, 0x03};

    w.backend->send_frame(f);
    CHECK(nothing_was_written(w));
}

TEST_CASE("PiconetBackend: send_frame after close reports the frame as failed",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    w.mock->close();
    CHECK_FALSE(w.backend->is_connected());

    auto frame = make_unicast(1, 0, 0x80, 0x99, {0xAA});
    frame.handle = 9;
    w.backend->send_frame(frame);
    const auto result = wait_for_frame(*w.backend);
    REQUIRE(result.has_value());
    CHECK(result->type == FrameType::Nack);
    CHECK(result->handle == 9);
    CHECK(w.mock->write_count() == 0);
}

TEST_CASE("PiconetBackend: with no adapter at all, send_frame reports the frame as failed",
          "[piconet][backend][tx]") {
    PiconetBackend backend(PiconetConfig{}, nullptr);
    auto frame = make_unicast(1, 0, 0x80, 0x99, {0xAA});
    frame.handle = 9;
    backend.send_frame(frame);

    // At once: no thread has to notice anything first.
    const auto result = backend.receive_frame();
    REQUIRE(result.has_value());
    CHECK(result->type == FrameType::Nack);
    CHECK(result->handle == 9);
}

TEST_CASE("PiconetBackend: receive_frame is nullopt in phase 3",
          "[piconet][backend][tx]") {
    // Phase 4 will replace this with a queue draining from the reader
    // thread. For now: never returns a frame.
    auto w = make_backend();
    CHECK_FALSE(w.backend->receive_frame().has_value());
}

TEST_CASE("PiconetBackend: is_connected reflects the SerialPort state",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    CHECK(w.backend->is_connected());
    w.mock->close();
    CHECK_FALSE(w.backend->is_connected());
    w.mock->set_open(true);
    CHECK(w.backend->is_connected());
}

TEST_CASE("PiconetBackend: a command the port takes in parts arrives whole and in order",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    const std::vector<std::uint8_t> payload(1280, 0x5A);
    w.mock->set_write_room(1024);
    w.backend->send_frame(make_unicast(0x32, 0, 0x00, 0x99, payload));
    w.backend->on_station_id_changed(7);
    REQUIRE(w.mock->wait_for_writes(1));

    // The port is full part of the way through the TX, and nothing overtakes it.
    const std::string expected = "TX 50 0 128 153 " + encode_base64(payload) + "\r";
    CHECK(w.mock->all_writes_concatenated() == expected.substr(0, 1024));

    w.mock->set_write_room(1 << 20);
    REQUIRE(w.mock->wait_for_writes(3));
    CHECK(w.mock->all_writes_concatenated() == expected + "SET_STATION 7\r");
}

TEST_CASE("PiconetBackend: a transmission whose write fails is reported as failed",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    w.mock->set_write_error(true);
    w.backend->send_frame(make_unicast(0x32, 0, 0x00, 0x99, {0xAA}));

    auto frame = wait_for_frame(*w.backend);
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::Nack);

    // The adapter may hold part of a command, so the port is given up.
    CHECK_FALSE(w.backend->is_connected());
}

TEST_CASE("PiconetBackend: a transmission still queued when the port closes is reported as failed",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    w.mock->set_write_room(0);
    w.backend->send_frame(make_unicast(0x32, 0, 0x00, 0x99, {0xAA}));
    w.backend->send_frame(make_unicast(0x33, 0, 0x00, 0x99, {0xBB}));
    w.mock->close();

    for (int i = 0; i < 2; ++i) {
        auto frame = wait_for_frame(*w.backend);
        REQUIRE(frame.has_value());
        CHECK(frame->type == FrameType::Nack);
    }
}

TEST_CASE("PiconetBackend: destruction does not wait for a port that takes nothing",
          "[piconet][backend][tx]") {
    auto w = make_backend();
    w.mock->set_write_room(0);
    w.backend->send_frame(make_unicast(0x32, 0, 0x00, 0x99, {0xAA}));
    const auto start = std::chrono::steady_clock::now();
    w.backend.reset();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
}

TEST_CASE("PiconetBackend: each TX_RESULT answers the oldest command outstanding",
          "[piconet][backend][tx][delivery]") {
    auto w = make_backend();
    auto first = make_unicast(0x32, 0, 0x00, 0x99, {0xAA});
    first.handle = 101;
    NetworkFrame broadcast;
    broadcast.type = FrameType::Broadcast;
    broadcast.dest_stn = 0xFF;
    broadcast.handle = 102;
    NetworkFrame immediate;
    immediate.type = FrameType::Immediate;
    immediate.dest_stn = 5;
    immediate.control_byte = 0x08;
    immediate.handle = 103;
    auto last = make_unicast(0x33, 0, 0x00, 0x99, {0xBB});
    last.handle = 104;
    for (const auto& frame : {first, broadcast, immediate, last}) {
        w.backend->send_frame(frame);
    }
    REQUIRE(w.mock->wait_for_writes(4));
    CHECK(w.backend->reports_delivery());

    // The broadcast's result is a failure, and goes no further.
    w.mock->stage_read_chunk(
        "TX_RESULT OK\nTX_RESULT LINE_JAMMED\nTX_RESULT NO_SCOUT_ACK\nTX_RESULT OK\n");

    const std::vector<std::pair<FrameType, std::uint32_t>> expected{
        {FrameType::Ack, 101}, {FrameType::Nack, 103}, {FrameType::Ack, 104}};
    for (const auto& [type, handle] : expected) {
        const auto result = wait_for_frame(*w.backend);
        REQUIRE(result.has_value());
        CHECK(result->type == type);
        CHECK(result->handle == handle);
    }
    CHECK_FALSE(w.backend->receive_frame().has_value());
}

TEST_CASE("PiconetBackend: a TX_RESULT with nothing outstanding is ignored",
          "[piconet][backend][tx][delivery]") {
    auto w = make_backend();
    w.mock->stage_read_chunk("TX_RESULT NO_DATA_ACK\n");
    REQUIRE(w.mock->wait_until_read());

    auto frame = make_unicast(0x32, 0, 0x00, 0x99, {0xAA});
    frame.handle = 7;
    w.backend->send_frame(frame);
    REQUIRE(w.mock->wait_for_writes(1));
    w.mock->stage_read_chunk("TX_RESULT OK\n");
    const auto result = wait_for_frame(*w.backend);
    REQUIRE(result.has_value());
    CHECK(result->type == FrameType::Ack);
    CHECK(result->handle == 7);
}

TEST_CASE("PiconetBackend: a lost TX_RESULT does not shift the ones after it",
          "[piconet][backend][tx][delivery]") {
    constexpr auto timeout = std::chrono::milliseconds(200);
    auto w = make_backend(timeout);
    auto lost = make_unicast(0x32, 0, 0x00, 0x99, {0xAA});
    lost.handle = 1;
    w.backend->send_frame(lost);
    REQUIRE(w.mock->wait_for_writes(1));
    std::this_thread::sleep_for(timeout + std::chrono::milliseconds(50));

    auto next = make_unicast(0x32, 0, 0x00, 0x99, {0xBB});
    next.handle = 2;
    w.backend->send_frame(next);
    REQUIRE(w.mock->wait_for_writes(2));
    w.mock->stage_read_chunk("TX_RESULT OK\n");

    const auto given_up = wait_for_frame(*w.backend);
    REQUIRE(given_up.has_value());
    CHECK(given_up->type == FrameType::Nack);
    CHECK(given_up->handle == 1);
    const auto result = wait_for_frame(*w.backend);
    REQUIRE(result.has_value());
    CHECK(result->handle == 2);
    CHECK(result->type == FrameType::Ack);
}

TEST_CASE("PiconetBackend: a TX_RESULT past the timeout is not taken for a delivery",
          "[piconet][backend][tx][delivery]") {
    constexpr auto timeout = std::chrono::milliseconds(50);
    auto w = make_backend(timeout);
    auto frame = make_unicast(0x32, 0, 0x00, 0x99, {0xAA});
    frame.handle = 1;
    w.backend->send_frame(frame);
    REQUIRE(w.mock->wait_for_writes(1));
    std::this_thread::sleep_for(timeout * 2);
    w.mock->stage_read_chunk("TX_RESULT OK\n");

    const auto result = wait_for_frame(*w.backend);
    REQUIRE(result.has_value());
    CHECK(result->type == FrameType::Nack);
}

TEST_CASE("PiconetBackend: a transmission the adapter never answered fails when the port closes",
          "[piconet][backend][tx][delivery]") {
    auto w = make_backend();
    auto frame = make_unicast(0x32, 0, 0x00, 0x99, {0xAA});
    frame.handle = 5;
    w.backend->send_frame(frame);
    REQUIRE(w.mock->wait_for_writes(1));
    w.mock->close();

    const auto result = wait_for_frame(*w.backend);
    REQUIRE(result.has_value());
    CHECK(result->type == FrameType::Nack);
    CHECK(result->handle == 5);
}
