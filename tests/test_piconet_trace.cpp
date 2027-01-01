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

#include "beebium/econet/FourWayHandshake.hpp"
#include "beebium/econet/Mc6854.hpp"
#include "beebium/econet/PiconetBackend.hpp"
#include "beebium/econet/PiconetTrace.hpp"
#include "beebium/econet/TestBackend.hpp"
#include "beebium/econet/piconet/Base64.hpp"

#include "piconet/MockPiconetSerial.hpp"
#include "test_env.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

using namespace beebium;
using beebium::piconet::test::MockPiconetSerial;

namespace {

// In force before anything asks whether the trace is on.
const beebium::test::ScopedEnv trace_on("BEEBIUM_PICONET_TRACE", "1");

// Takes what is written to stderr while it exists. The backend's threads write
// there too, so construct it before the backend and destroy it after.
class CapturedStderr : private std::streambuf {
public:
    CapturedStderr() : previous_(std::cerr.rdbuf(this)) {}
    ~CapturedStderr() override { std::cerr.rdbuf(previous_); }

    // The trace records written so far that contain `text`.
    std::vector<std::string> records(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> found;
        std::istringstream lines(text_);
        for (std::string line; std::getline(lines, line);) {
            if (line.rfind("piconet-trace ", 0) == 0 && line.find(text) != std::string::npos) {
                found.push_back(line);
            }
        }
        return found;
    }

    // Waits for one, and returns it, or "" if none comes.
    std::string wait_for(const std::string& text) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        do {
            const auto found = records(text);
            if (!found.empty()) return found.front();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (std::chrono::steady_clock::now() < deadline);
        return "";
    }

private:
    int_type overflow(int_type ch) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (ch != traits_type::eof()) text_.push_back(static_cast<char>(ch));
        return traits_type::not_eof(ch);
    }
    std::streamsize xsputn(const char* data, std::streamsize count) override {
        std::lock_guard<std::mutex> lock(mutex_);
        text_.append(data, static_cast<std::size_t>(count));
        return count;
    }

    std::mutex mutex_;
    std::string text_;
    std::streambuf* previous_;
};

bool contains(const std::string& line, const std::string& text) {
    return line.find(text) != std::string::npos;
}

// Times of this form sort as text.
std::string time_of(const std::string& record) { return record.substr(14, 27); }

struct Wired {
    MockPiconetSerial* mock;
    std::unique_ptr<PiconetBackend> backend;
};

Wired make_backend() {
    auto mock_owner = std::make_unique<MockPiconetSerial>();
    auto* mock = mock_owner.get();
    auto backend =
        std::make_unique<PiconetBackend>(piconet::PiconetConfig{"/dev/null", 254}, std::move(mock_owner));
    REQUIRE(mock->wait_for_writes(2));
    mock->clear_writes();
    return {mock, std::move(backend)};
}

NetworkFrame make_frame(FrameType type, std::uint8_t dest_stn, std::uint8_t src_stn,
                        std::uint32_t handle = 0) {
    NetworkFrame f;
    f.type = type;
    f.dest_stn = dest_stn;
    f.src_stn = src_stn;
    f.port = 0x99;
    f.data = {0xAA, 0xBB};
    f.handle = handle;
    return f;
}

NetworkFrame raw(std::vector<std::uint8_t> data) {
    NetworkFrame f;
    f.type = FrameType::RawFrame;
    f.data = std::move(data);
    return f;
}

void tick_n(FourWayHandshake& hs, int n) {
    for (int i = 0; i < n; ++i) hs.tick();
}

}  // namespace

TEST_CASE("Piconet trace: a time is UTC to the microsecond", "[piconet][trace]") {
    const piconet_trace::Clock::time_point when{
        std::chrono::duration_cast<piconet_trace::Clock::duration>(
            std::chrono::microseconds(1000000000000042))};
    CHECK(piconet_trace::timestamp(when) == "2001-09-09T01:46:40.000042Z");
}

TEST_CASE("Piconet trace: a transmission is timed when queued, written and answered",
          "[piconet][trace]") {
    CapturedStderr captured;
    auto w = make_backend();
    w.backend->send_frame(make_frame(FrameType::Unicast, 1, 0, /*handle=*/41));

    const auto queued = captured.wait_for("handle=41 queued");
    const auto written = captured.wait_for("handle=41 written");
    w.mock->stage_read_chunk("TX_RESULT OK\n");
    const auto answered = captured.wait_for("handle=41 result=");
    INFO(queued << "\n" << written << "\n" << answered);

    CHECK(std::regex_match(
        queued, std::regex(R"(piconet-trace \d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{6}Z )"
                           R"(tx seq=1 handle=41 queued TX dest=0\.1 port=0x99 ctrl=0x00 bytes=2)")));
    CHECK(contains(written, "tx seq=1 handle=41 written took_us="));
    CHECK(contains(answered, "tx seq=1 handle=41 result=OK"));
    CHECK(time_of(queued) <= time_of(written));
    CHECK(time_of(written) <= time_of(answered));
}

TEST_CASE("Piconet trace: a broadcast is joined by its sequence number", "[piconet][trace]") {
    CapturedStderr captured;
    auto w = make_backend();
    w.backend->send_frame(make_frame(FrameType::Unicast, 1, 0, 7));
    w.backend->send_frame(make_frame(FrameType::Broadcast, 0xFF, 0));
    REQUIRE(w.mock->wait_for_writes(2));
    w.mock->stage_read_chunk("TX_RESULT NO_SCOUT_ACK\nTX_RESULT OK\n");

    CHECK_FALSE(captured.wait_for("seq=2 handle=0 queued BCAST").empty());
    CHECK_FALSE(captured.wait_for("seq=2 handle=0 written").empty());
    CHECK_FALSE(captured.wait_for("seq=1 handle=7 result=NO_SCOUT_ACK").empty());
    CHECK_FALSE(captured.wait_for("seq=2 handle=0 result=OK").empty());
}

TEST_CASE("Piconet trace: each frame from the adapter has its source and port",
          "[piconet][trace]") {
    CapturedStderr captured;
    auto w = make_backend();
    const auto scout = piconet::encode_base64(std::vector<std::uint8_t>{254, 0, 1, 2, 0x80, 0x99});
    const auto data = piconet::encode_base64(std::vector<std::uint8_t>{254, 0, 1, 2, 0xAA});
    const auto broadcast =
        piconet::encode_base64(std::vector<std::uint8_t>{255, 255, 3, 0, 0x80, 0x9C, 0xAA});
    const auto runt = piconet::encode_base64(std::vector<std::uint8_t>{254, 0, 1});
    w.mock->stage_read_chunk("RX_TRANSMIT " + scout + " " + data + "\n" +
                             "RX_IMMEDIATE " + scout + " " + data + "\n" +
                             "RX_BROADCAST " + broadcast + "\n" +
                             "RX_BROADCAST " + runt + "\n");

    CHECK_FALSE(captured.wait_for("rx RX_TRANSMIT src=2.1 dest=0.254 port=0x99").empty());
    CHECK_FALSE(captured.wait_for("rx RX_IMMEDIATE src=2.1 dest=0.254 port=0x99").empty());
    CHECK_FALSE(captured.wait_for("rx RX_BROADCAST src=0.3 dest=255.255 port=0x9c").empty());
    CHECK_FALSE(captured.wait_for("rx RX_BROADCAST dropped=malformed").empty());
}

TEST_CASE("Piconet trace: a watchdog timeout names the stage it happened in",
          "[piconet][trace][handshake]") {
    CapturedStderr captured;
    TestBackend backend;
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(make_frame(FrameType::Unicast, 254, 1));
    REQUIRE(hs.receive_frame().has_value());

    SECTION("before the guest acknowledges the scout") {
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        REQUIRE(captured.records("handshake watchdog-timeout").size() == 1);
        CHECK(contains(captured.records("handshake watchdog-timeout").front(),
                       "stage=scout_received handle=0 src=0.1 dest=0.254 port=0x99"));
        REQUIRE(captured.records("handshake reset").size() == 1);
        CHECK(contains(captured.records("handshake reset").front(), "reason=watchdog"));
    }
    SECTION("after the guest has been given the data") {
        hs.send_frame(raw({1, 0, 254, 0}));
        // The watchdog starts afresh when the data is given.
        tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT + FourWayHandshake::WATCHDOG_TIMEOUT);
        REQUIRE(captured.records("handshake watchdog-timeout").size() == 1);
        CHECK(contains(captured.records("handshake watchdog-timeout").front(),
                       "stage=data_received"));
    }
}

TEST_CASE("Piconet trace: a packet the handshake cannot use yet is recorded",
          "[piconet][trace][handshake]") {
    CapturedStderr captured;
    TestBackend backend;
    FourWayHandshake hs(backend);
    hs.send_frame(raw({1, 0, 254, 0, 0x80, 0x99}));
    REQUIRE(hs.stage() == FourWayHandshake::Stage::ScoutSent);
    backend.inject_rx_network_frame(make_frame(FrameType::Unicast, 254, 1, 9));
    CHECK_FALSE(hs.receive_frame().has_value());

    REQUIRE(captured.records("handshake held ").size() == 1);
    CHECK(contains(captured.records("handshake held ").front(),
                   "stage=scout_sent type=unicast packet-handle=9 src=0.1 port=0x99"));
}

TEST_CASE("Piconet trace: a repeat of the packet in progress is recorded",
          "[piconet][trace][handshake]") {
    CapturedStderr captured;
    TestBackend backend;
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(make_frame(FrameType::Unicast, 254, 1, 9));
    backend.inject_rx_network_frame(make_frame(FrameType::Unicast, 254, 1, 9));
    REQUIRE(hs.receive_frame().has_value());
    CHECK_FALSE(hs.receive_frame().has_value());

    REQUIRE(captured.records("handshake duplicate-dropped").size() == 1);
    CHECK(contains(captured.records("handshake duplicate-dropped").front(),
                   "stage=scout_received type=unicast packet-handle=9"));
}

TEST_CASE("Piconet trace: a frame the guest discards unread is recorded",
          "[piconet][trace][mc6854]") {
    CapturedStderr captured;
    TestBackend backend;
    Mc6854 adlc(backend);
    adlc.set_byte_period(4);
    adlc.write(0, 0x00);  // both sections out of reset
    backend.inject_rx_frame({254, 0, 1, 0, 0x80, 0x99});
    for (int i = 0; i < 5 * 4; ++i) {  // long enough to overrun the FIFO
        adlc.tick_rising();
        adlc.tick_falling();
    }
    REQUIRE(adlc.ovrn_stored());

    adlc.write(0, Mc6854::CR1_RX_RESET);
    adlc.write(0, Mc6854::CR1_RX_RESET);  // nothing left to discard

    REQUIRE(captured.records("adlc rx-discarded").size() == 1);
    CHECK(contains(captured.records("adlc rx-discarded").front(),
                   "unread=6 bytes=6 overrun=yes cr1=0x40"));
}
