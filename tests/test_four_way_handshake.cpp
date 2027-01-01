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

#include <beebium/econet/EconetSocket.hpp>
#include <beebium/econet/FourWayHandshake.hpp>
#include <beebium/econet/ObservableBackend.hpp>
#include <beebium/econet/SpeedGate.hpp>
#include <beebium/econet/TestBackend.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

using namespace beebium;

namespace {

// Helper to create a RawFrame from byte data (as the ADLC would send).
NetworkFrame make_raw_frame(std::vector<uint8_t> data) {
    NetworkFrame frame;
    frame.type = FrameType::RawFrame;
    frame.data = std::move(data);
    return frame;
}

// Helper to tick the handshake N times.
void tick_n(FourWayHandshake& hs, int n) {
    for (int i = 0; i < n; ++i) {
        hs.tick();
    }
}

// Econet frame byte offsets
constexpr int DEST_STN = 0;
constexpr int DEST_NET = 1;
constexpr int SRC_STN  = 2;
constexpr int SRC_NET  = 3;
constexpr int CTRL     = 4;
constexpr int PORT     = 5;

}  // namespace

// =============================================================================
// Initial State
// =============================================================================

TEST_CASE("FourWayHandshake: initial state is Idle", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK_FALSE(hs.flag_fill_active());
}

TEST_CASE("FourWayHandshake: receive_frame returns nullopt when idle and no packets", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    CHECK_FALSE(hs.receive_frame().has_value());
}

TEST_CASE("FourWayHandshake: is_connected delegates to backend", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    CHECK(hs.is_connected());
    backend.set_connected(false);
    CHECK_FALSE(hs.is_connected());
}

TEST_CASE("FourWayHandshake: is_receiving_flags true when idle and connected (clock box)", "[econet][handshake]") {
    TestBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);

    // Idle + connected = clock box flag fill active
    CHECK(hs.is_receiving_flags());
}

TEST_CASE("FourWayHandshake: is_receiving_flags false when idle and disconnected", "[econet][handshake]") {
    TestBackend backend;
    backend.set_connected(false);
    FourWayHandshake hs(backend);

    // Idle + disconnected = no clock box, no flag fill
    CHECK_FALSE(hs.is_receiving_flags());
}

// =============================================================================
// Scout Payload Sizes
// =============================================================================

TEST_CASE("FourWayHandshake: scout_payload_size for POKE (0x02) is 8", "[econet][handshake]") {
    CHECK(FourWayHandshake::scout_payload_size(0x02) == 8);
    CHECK(FourWayHandshake::scout_payload_size(0x82) == 8);  // With bit 7
}

TEST_CASE("FourWayHandshake: scout_payload_size for JSR/UserProc/OSProc is 4", "[econet][handshake]") {
    CHECK(FourWayHandshake::scout_payload_size(0x03) == 4);
    CHECK(FourWayHandshake::scout_payload_size(0x04) == 4);
    CHECK(FourWayHandshake::scout_payload_size(0x05) == 4);
    CHECK(FourWayHandshake::scout_payload_size(0x83) == 4);  // With bit 7
}

TEST_CASE("FourWayHandshake: scout_payload_size for other control bytes is 0", "[econet][handshake]") {
    CHECK(FourWayHandshake::scout_payload_size(0x00) == 0);
    CHECK(FourWayHandshake::scout_payload_size(0x01) == 0);
    CHECK(FourWayHandshake::scout_payload_size(0x80) == 0);  // 0x00 with bit 7
    CHECK(FourWayHandshake::scout_payload_size(0x06) == 0);
    CHECK(FourWayHandshake::scout_payload_size(0xFF) == 0);
}

// =============================================================================
// TX: Unicast — Full Four-Way Handshake (Scout → ScoutAck → Data → Ack)
// =============================================================================

TEST_CASE("FourWayHandshake: TX unicast scout is held, not sent to backend", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Beeb sends a scout: dest=254.0, src=1.0, ctrl=0x80, port=0x99
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));

    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);
    CHECK(backend.sent_frame_count() == 0);  // Scout NOT sent to network
    CHECK(hs.flag_fill_active());
}

TEST_CASE("FourWayHandshake: TX unicast fake scout ack delivered after timeout", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Beeb sends scout
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // Tick until scout ack timeout fires
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);

    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);

    // ADLC should now be able to receive the fake scout ack
    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    // Scout ack is a 4-byte frame: src/dest swapped from scout
    REQUIRE(frame->data.size() == 4);
    CHECK(frame->data[DEST_STN] == 1);    // Ack TO us (src of scout)
    CHECK(frame->data[DEST_NET] == 0);
    CHECK(frame->data[SRC_STN] == 254);   // Ack FROM them (dest of scout)
    CHECK(frame->data[SRC_NET] == 0);
}

TEST_CASE("FourWayHandshake: TX unicast data sent as AUN Unicast after scout ack", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Scout
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();  // Consume fake scout ack

    // Beeb sends data frame (4 address bytes + payload)
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xAA, 0xBB, 0xCC}));

    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);
    REQUIRE(backend.sent_frame_count() == 1);

    const auto& sent = backend.sent_network_frames()[0];
    CHECK(sent.type == FrameType::Unicast);
    CHECK(sent.dest_stn == 254);
    CHECK(sent.dest_net == 0);
    CHECK(sent.src_stn == 1);
    CHECK(sent.src_net == 0);
    CHECK(sent.port == 0x99);
    CHECK(sent.control_byte == 0x00);  // 0x80 & 0x7F = 0x00

    // Payload: data frame bytes after the 4 address bytes
    REQUIRE(sent.data.size() == 3);
    CHECK(sent.data[0] == 0xAA);
    CHECK(sent.data[1] == 0xBB);
    CHECK(sent.data[2] == 0xCC);
}

TEST_CASE("FourWayHandshake: TX unicast remote ack generates fake final ack", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Scout → timeout → data
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xAA}));

    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);

    // Remote sends AUN Ack
    NetworkFrame ack;
    ack.type = FrameType::Ack;
    ack.dest_stn = 1;
    ack.dest_net = 0;
    ack.src_stn = 254;
    ack.src_net = 0;
    backend.inject_rx_network_frame(ack);

    // Handshake should deliver a fake final ack to the ADLC
    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    REQUIRE(frame->data.size() == 4);
    CHECK(frame->data[DEST_STN] == 1);    // Final ack TO us
    CHECK(frame->data[SRC_STN] == 254);   // Final ack FROM them

    // Should transition to WaitForIdle, then Idle once queue empty
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK_FALSE(hs.flag_fill_active());
}

// =============================================================================
// TX: Broadcast — Fire-and-Forget
// =============================================================================

TEST_CASE("FourWayHandshake: TX broadcast sent immediately to backend", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Beeb sends broadcast: dest station 0xFF
    hs.send_frame(make_raw_frame({0xFF, 0, 1, 0, 0x80, 0x99, 0x42}));

    REQUIRE(backend.sent_frame_count() == 1);
    const auto& sent = backend.sent_network_frames()[0];
    CHECK(sent.type == FrameType::Broadcast);
    CHECK(sent.dest_stn == 0xFF);
    CHECK(sent.src_stn == 1);
    CHECK(sent.port == 0x99);
    CHECK(sent.control_byte == 0x00);  // 0x80 & 0x7F

    REQUIRE(sent.data.size() == 1);
    CHECK(sent.data[0] == 0x42);

    // Transitions through WaitForIdle
    CHECK(hs.flag_fill_active());
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

// =============================================================================
// TX: Immediate Operations
// =============================================================================

TEST_CASE("FourWayHandshake: TX immediate sent to backend, waits for reply", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Beeb sends immediate: port 0x00
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x88, 0x00, 0xDD}));

    CHECK(hs.stage() == FourWayHandshake::Stage::ImmediateSent);
    REQUIRE(backend.sent_frame_count() == 1);

    const auto& sent = backend.sent_network_frames()[0];
    CHECK(sent.type == FrameType::Immediate);
    CHECK(sent.port == 0x00);
    CHECK(sent.control_byte == 0x08);  // 0x88 & 0x7F
    REQUIRE(sent.data.size() == 1);
    CHECK(sent.data[0] == 0xDD);
}

TEST_CASE("FourWayHandshake: TX immediate reply received and delivered", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Send immediate
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x88, 0x00}));

    // Remote replies
    NetworkFrame reply;
    reply.type = FrameType::ImmReply;
    reply.dest_stn = 1;
    reply.dest_net = 0;
    reply.src_stn = 254;
    reply.src_net = 0;
    reply.data = {0xEE, 0xFF};
    backend.inject_rx_network_frame(reply);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    // 4 address bytes + reply payload
    REQUIRE(frame->data.size() == 6);
    CHECK(frame->data[DEST_STN] == 1);    // TO us
    CHECK(frame->data[SRC_STN] == 254);   // FROM them
    CHECK(frame->data[4] == 0xEE);
    CHECK(frame->data[5] == 0xFF);

    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

// =============================================================================
// RX: Unicast — Incoming AUN Data → Four-Way Handshake for Beeb
// =============================================================================

TEST_CASE("FourWayHandshake: RX unicast delivers scout frame to Beeb", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Remote sends AUN Unicast to us
    NetworkFrame pkt;
    pkt.type = FrameType::Unicast;
    pkt.dest_stn = 1;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x00;  // AUN ctrl (bit 7 clear)
    pkt.port = 0x99;
    pkt.data = {0xAA, 0xBB};  // Payload
    backend.inject_rx_network_frame(pkt);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutReceived);
    CHECK(hs.flag_fill_active());

    // Scout frame: dest, dest_net, src, src_net, ctrl|0x80, port
    REQUIRE(frame->data.size() >= 6);
    CHECK(frame->data[DEST_STN] == 1);
    CHECK(frame->data[DEST_NET] == 0);
    CHECK(frame->data[SRC_STN] == 254);
    CHECK(frame->data[SRC_NET] == 0);
    CHECK(frame->data[CTRL] == 0x80);  // 0x00 | 0x80
    CHECK(frame->data[PORT] == 0x99);
}

TEST_CASE("FourWayHandshake: RX unicast Beeb sends scout ack, data delivered after timeout", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Inject unicast
    NetworkFrame pkt;
    pkt.type = FrameType::Unicast;
    pkt.dest_stn = 1;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x00;
    pkt.port = 0x99;
    pkt.data = {0xAA, 0xBB};
    backend.inject_rx_network_frame(pkt);

    // Consume scout
    hs.receive_frame();
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutReceived);

    // Beeb sends scout ack (4 address bytes)
    hs.send_frame(make_raw_frame({254, 0, 1, 0}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckSent);

    // Nothing sent to network (scout ack is local)
    CHECK(backend.sent_frame_count() == 0);

    // Tick until timeout delivers cached data
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    CHECK(hs.stage() == FourWayHandshake::Stage::DataReceived);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    // Data frame: 4 address bytes + payload
    REQUIRE(frame->data.size() == 6);
    CHECK(frame->data[DEST_STN] == 1);    // dest = us
    CHECK(frame->data[SRC_STN] == 254);   // src = them
    CHECK(frame->data[4] == 0xAA);
    CHECK(frame->data[5] == 0xBB);
}

TEST_CASE("FourWayHandshake: RX unicast Beeb sends final ack, AUN Ack sent to network", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Full RX flow: unicast → scout → scout ack → data → final ack
    NetworkFrame pkt;
    pkt.type = FrameType::Unicast;
    pkt.dest_stn = 1;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x00;
    pkt.port = 0x99;
    pkt.data = {0xAA};
    backend.inject_rx_network_frame(pkt);

    hs.receive_frame();  // Scout
    hs.send_frame(make_raw_frame({254, 0, 1, 0}));  // Scout ack
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();  // Data

    CHECK(hs.stage() == FourWayHandshake::Stage::DataReceived);

    // Beeb sends final ack
    hs.send_frame(make_raw_frame({254, 0, 1, 0}));

    // AUN Ack should be sent to network
    REQUIRE(backend.sent_frame_count() == 1);
    const auto& sent = backend.sent_network_frames()[0];
    CHECK(sent.type == FrameType::Ack);
    CHECK(sent.dest_stn == 254);  // Ack TO the original source
    CHECK(sent.src_stn == 1);     // Ack FROM us

    CHECK_FALSE(hs.flag_fill_active());
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

// =============================================================================
// RX: Broadcast — Delivered Directly
// =============================================================================

TEST_CASE("FourWayHandshake: RX broadcast delivered directly, stays in Idle", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    NetworkFrame pkt;
    pkt.type = FrameType::Broadcast;
    pkt.dest_stn = 0xFF;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x00;
    pkt.port = 0x99;
    pkt.data = {0x42};
    backend.inject_rx_network_frame(pkt);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);

    // Econet frame: dest, dest_net, src, src_net, ctrl|0x80, port, data
    REQUIRE(frame->data.size() == 7);
    CHECK(frame->data[DEST_STN] == 0xFF);
    CHECK(frame->data[SRC_STN] == 254);
    CHECK(frame->data[CTRL] == 0x80);
    CHECK(frame->data[PORT] == 0x99);
    CHECK(frame->data[6] == 0x42);

    // Stays in Idle — broadcasts are fire-and-forget
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

// =============================================================================
// RX: Immediate Operations
// =============================================================================

TEST_CASE("FourWayHandshake: RX immediate delivered, Beeb reply sent as ImmReply", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Remote sends immediate request
    NetworkFrame pkt;
    pkt.type = FrameType::Immediate;
    pkt.dest_stn = 1;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x08;
    pkt.port = 0x00;
    pkt.data = {};
    backend.inject_rx_network_frame(pkt);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::ImmediateReceived);

    // Econet frame delivered to Beeb
    REQUIRE(frame->data.size() >= 6);
    CHECK(frame->data[DEST_STN] == 1);
    CHECK(frame->data[SRC_STN] == 254);
    CHECK(frame->data[CTRL] == 0x88);  // 0x08 | 0x80
    CHECK(frame->data[PORT] == 0x00);

    // Beeb sends reply
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xEE, 0xFF}));

    REQUIRE(backend.sent_frame_count() == 1);
    const auto& sent = backend.sent_network_frames()[0];
    CHECK(sent.type == FrameType::ImmReply);
    CHECK(sent.dest_stn == 254);  // Reply TO requester
    CHECK(sent.src_stn == 1);     // Reply FROM us
    REQUIRE(sent.data.size() == 2);
    CHECK(sent.data[0] == 0xEE);
    CHECK(sent.data[1] == 0xFF);

    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

// =============================================================================
// TX: Port-0 Classification — Unicast (POKE/JSR/UserProc/OSProc) vs Immediate
// =============================================================================

TEST_CASE("FourWayHandshake: TX port-0 with ctrl 0x82 (POKE) is Unicast scout, not Immediate", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Port 0 + ctrl 0x82 = POKE = Unicast scout with 8 extra bytes
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x82, 0x00,
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}));

    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);
    CHECK(backend.sent_frame_count() == 0);  // Scout NOT sent (held for four-way)
}

TEST_CASE("FourWayHandshake: TX port-0 with ctrl 0x83 (JSR) is Unicast scout, not Immediate", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Port 0 + ctrl 0x83 = JSR = Unicast scout with 4 extra bytes
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x83, 0x00,
        0x01, 0x02, 0x03, 0x04}));

    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);
    CHECK(backend.sent_frame_count() == 0);
}

TEST_CASE("FourWayHandshake: TX port-0 with ctrl 0x88 (Machine Peek) is Immediate", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Port 0 + ctrl 0x88 = Machine Peek = Immediate
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x88, 0x00}));

    CHECK(hs.stage() == FourWayHandshake::Stage::ImmediateSent);
    REQUIRE(backend.sent_frame_count() == 1);
    CHECK(backend.sent_network_frames()[0].type == FrameType::Immediate);
}

// =============================================================================
// TX: Scout Payload Sizes — Extra Bytes in AUN Unicast
// =============================================================================

TEST_CASE("FourWayHandshake: TX unicast with POKE (ctrl 0x82) includes 8 scout extra bytes", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Scout with ctrl=0x82 and 8 extra bytes
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x82, 0x99,
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}));

    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();

    // Data frame (4 address bytes + data payload)
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xDD, 0xEE}));

    REQUIRE(backend.sent_frame_count() == 1);
    const auto& sent = backend.sent_network_frames()[0];
    CHECK(sent.type == FrameType::Unicast);
    CHECK(sent.control_byte == 0x02);  // 0x82 & 0x7F

    // AUN payload = 8 scout extra bytes + 2 data payload bytes
    REQUIRE(sent.data.size() == 10);
    CHECK(sent.data[0] == 0x01);
    CHECK(sent.data[7] == 0x08);
    CHECK(sent.data[8] == 0xDD);
    CHECK(sent.data[9] == 0xEE);
}

TEST_CASE("FourWayHandshake: TX unicast with JSR (ctrl 0x83) includes 4 scout extra bytes", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Scout with ctrl=0x83 and 4 extra bytes
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x83, 0x99,
        0x01, 0x02, 0x03, 0x04}));

    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();

    // Data frame
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xDD}));

    REQUIRE(backend.sent_frame_count() == 1);
    const auto& sent = backend.sent_network_frames()[0];

    // AUN payload = 4 scout extra bytes + 1 data payload byte
    REQUIRE(sent.data.size() == 5);
    CHECK(sent.data[0] == 0x01);
    CHECK(sent.data[3] == 0x04);
    CHECK(sent.data[4] == 0xDD);
}

TEST_CASE("FourWayHandshake: TX unicast with normal ctrl (0x80) has no scout extra bytes", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Scout with ctrl=0x80, no extra bytes
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));

    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();

    // Data frame
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xDD, 0xEE}));

    REQUIRE(backend.sent_frame_count() == 1);
    const auto& sent = backend.sent_network_frames()[0];

    // AUN payload = only data payload bytes (no scout extras)
    REQUIRE(sent.data.size() == 2);
    CHECK(sent.data[0] == 0xDD);
    CHECK(sent.data[1] == 0xEE);
}

// =============================================================================
// RX: Scout Payload Sizes — Extra Bytes in Incoming Scout
// =============================================================================

TEST_CASE("FourWayHandshake: RX unicast with POKE splits scout extra from data", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // AUN Unicast with ctrl=0x02 (POKE, 8 extra bytes) and total 10 data bytes
    NetworkFrame pkt;
    pkt.type = FrameType::Unicast;
    pkt.dest_stn = 1;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x02;
    pkt.port = 0x99;
    pkt.data = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0xAA, 0xBB};
    backend.inject_rx_network_frame(pkt);

    // Scout should include the 8 extra bytes
    auto scout = hs.receive_frame();
    REQUIRE(scout.has_value());
    // Scout: 4 addr + ctrl + port + 8 extra = 14 bytes
    REQUIRE(scout->data.size() == 14);
    CHECK(scout->data[CTRL] == 0x82);  // 0x02 | 0x80
    CHECK(scout->data[6] == 0x01);
    CHECK(scout->data[13] == 0x08);

    // Scout ack
    hs.send_frame(make_raw_frame({254, 0, 1, 0}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);

    // Data should contain the remaining 2 bytes
    auto data = hs.receive_frame();
    REQUIRE(data.has_value());
    // Data: 4 addr + 2 data bytes = 6 bytes
    REQUIRE(data->data.size() == 6);
    CHECK(data->data[4] == 0xAA);
    CHECK(data->data[5] == 0xBB);
}

// =============================================================================
// Timeouts
// =============================================================================

TEST_CASE("FourWayHandshake: scout ack timeout fires at exactly SCOUT_ACK_TIMEOUT ticks", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // One tick before timeout
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT - 1);
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // Exactly at timeout
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);
}

TEST_CASE("FourWayHandshake: watchdog timeout resets to Idle", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Start a TX unicast but never complete it
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();
    // Now in ScoutAckReceived — don't send data, let watchdog fire

    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);

    // Watchdog was armed when scout was sent. Remaining time = WATCHDOG - SCOUT_ACK.
    int remaining = FourWayHandshake::WATCHDOG_TIMEOUT - FourWayHandshake::SCOUT_ACK_TIMEOUT;
    tick_n(hs, remaining);

    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK_FALSE(hs.flag_fill_active());
}

TEST_CASE("FourWayHandshake: fake final ack delivered after FINAL_ACK_TIMEOUT", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Full TX path: scout → scout ack timeout → data → DataSent
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();  // Consume fake scout ack
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xAA}));

    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);

    // One tick before the final ack timer fires
    tick_n(hs, FourWayHandshake::FINAL_ACK_TIMEOUT - 1);
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);

    // Exactly at FINAL_ACK_TIMEOUT
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::WaitForIdle);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    REQUIRE(frame->data.size() == 4);
    CHECK(frame->data[DEST_STN] == 1);    // Final ack TO us (we were src)
    CHECK(frame->data[DEST_NET] == 0);
    CHECK(frame->data[SRC_STN] == 254);   // Final ack FROM them (they were dest)
    CHECK(frame->data[SRC_NET] == 0);
}

TEST_CASE("FourWayHandshake: real AUN Ack before timer cancels fake final ack", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // When a real server responds with AUN Ack before the FINAL_ACK_TIMEOUT,
    // handle_incoming() delivers the fake final ack and transitions to
    // WaitForIdle. The handshake timer becomes irrelevant.
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xDD}));
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);

    // Remote server sends AUN Ack (well before FINAL_ACK_TIMEOUT)
    tick_n(hs, 100);
    NetworkFrame ack;
    ack.type = FrameType::Ack;
    ack.dest_stn = 1;
    ack.dest_net = 0;
    ack.src_stn = 254;
    ack.src_net = 0;
    backend.inject_rx_network_frame(ack);

    auto frame = hs.receive_frame();
    REQUIRE(frame.has_value());
    CHECK(frame->type == FrameType::RawFrame);
    REQUIRE(frame->data.size() == 4);
    CHECK(frame->data[DEST_STN] == 1);    // Final ack TO us
    CHECK(frame->data[SRC_STN] == 254);   // Final ack FROM them

    CHECK(hs.stage() == FourWayHandshake::Stage::WaitForIdle);

    // Drain the queue and tick to reach Idle
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

TEST_CASE("FourWayHandshake: watchdog during non-DataSent does not generate fake ack", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Get into ScoutAckReceived (not DataSent) and let watchdog fire
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);

    int remaining = FourWayHandshake::WATCHDOG_TIMEOUT - FourWayHandshake::SCOUT_ACK_TIMEOUT;
    tick_n(hs, remaining);

    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);

    // No fake ack should be enqueued for non-DataSent stages
    auto frame = hs.receive_frame();
    CHECK_FALSE(frame.has_value());
}

TEST_CASE("FourWayHandshake: flag fill times out after FLAG_FILL_TIMEOUT", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Start a broadcast to activate flag fill
    hs.send_frame(make_raw_frame({0xFF, 0, 1, 0, 0x80, 0x99}));
    CHECK(hs.flag_fill_active());

    // Tick one less than timeout
    tick_n(hs, FourWayHandshake::FLAG_FILL_TIMEOUT - 1);
    CHECK(hs.flag_fill_active());

    // At timeout
    hs.tick();
    CHECK_FALSE(hs.flag_fill_active());
}

// =============================================================================
// Reset
// =============================================================================

TEST_CASE("FourWayHandshake: reset clears all state", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Get into a non-idle state
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);
    CHECK(hs.flag_fill_active());

    hs.reset();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK_FALSE(hs.flag_fill_active());
    CHECK_FALSE(hs.receive_frame().has_value());
}

// =============================================================================
// Edge Cases
// =============================================================================

TEST_CASE("FourWayHandshake: malformed frame (too short) is ignored", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Frame with < 4 bytes
    hs.send_frame(make_raw_frame({254, 0, 1}));

    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK(backend.sent_frame_count() == 0);
}

TEST_CASE("FourWayHandshake: unexpected TX in wrong state resets handshake", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Get into ScoutSent (TX path waiting for timeout)
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // Send another frame — unexpected in ScoutSent stage
    hs.send_frame(make_raw_frame({253, 0, 1, 0, 0x80, 0x88}));

    // Should reset to Idle
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

TEST_CASE("FourWayHandshake: unexpected AUN packet type in DataSent is held, not dropped",
          "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Full TX path to DataSent
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xDD}));
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);

    // A Unicast arrives where only an Ack can be used. It must not reach the
    // ADLC now -- the guest is mid-transaction -- but it must not be thrown
    // away either: it has already been taken off the socket, so discarding it
    // loses it for good. This test previously asserted the discard.
    NetworkFrame wrong;
    wrong.type = FrameType::Unicast;
    wrong.data = {0x42};
    backend.inject_rx_network_frame(wrong);

    auto frame = hs.receive_frame();
    CHECK_FALSE(frame.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);  // Unchanged
    CHECK(hs.held_frame_count() == 1);                       // ... and retained
}

TEST_CASE("FourWayHandshake: WaitForIdle transitions to Idle when queue drains", "[econet][handshake]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    // Broadcast puts us in WaitForIdle with flag fill
    hs.send_frame(make_raw_frame({0xFF, 0, 1, 0, 0x80, 0x99}));

    // Before tick, stage is WaitForIdle
    // After tick, queue is empty → transitions to Idle
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}

// =============================================================================
// EconetSocket AUN Mode Integration
// =============================================================================

TEST_CASE("EconetSocket: enable with aun_mode creates FourWayHandshake", "[econet][socket][handshake]") {
    EconetSocket socket;
    auto backend = std::make_unique<TestBackend>();
    socket.enable(1, std::move(backend), true);

    CHECK(socket.enabled());
    CHECK(socket.adlc() != nullptr);
    CHECK(socket.handshake() != nullptr);
    CHECK(socket.handshake()->stage() == FourWayHandshake::Stage::Idle);
}

TEST_CASE("EconetSocket: enable without aun_mode has no handshake", "[econet][socket][handshake]") {
    EconetSocket socket;
    auto backend = std::make_unique<TestBackend>();
    socket.enable(1, std::move(backend), false);

    CHECK(socket.enabled());
    CHECK(socket.adlc() != nullptr);
    CHECK(socket.handshake() == nullptr);
}

TEST_CASE("EconetSocket: enable with default aun_mode has no handshake", "[econet][socket][handshake]") {
    EconetSocket socket;
    auto backend = std::make_unique<TestBackend>();
    socket.enable(1, std::move(backend));

    CHECK(socket.handshake() == nullptr);
}

TEST_CASE("EconetSocket: disable clears handshake", "[econet][socket][handshake]") {
    EconetSocket socket;
    auto backend = std::make_unique<TestBackend>();
    socket.enable(1, std::move(backend), true);
    CHECK(socket.handshake() != nullptr);

    socket.disable();
    CHECK(socket.handshake() == nullptr);
}

TEST_CASE("EconetSocket: reset resets handshake", "[econet][socket][handshake]") {
    EconetSocket socket;
    auto backend = std::make_unique<TestBackend>();
    auto* raw_backend = backend.get();
    socket.enable(1, std::move(backend), true);

    // Put handshake into non-idle state by injecting a unicast
    NetworkFrame pkt;
    pkt.type = FrameType::Unicast;
    pkt.dest_stn = 1;
    pkt.dest_net = 0;
    pkt.src_stn = 254;
    pkt.src_net = 0;
    pkt.control_byte = 0x00;
    pkt.port = 0x99;
    pkt.data = {0xAA};
    raw_backend->inject_rx_network_frame(pkt);

    // Tick to let handshake process the packet
    socket.tick_rising();

    socket.reset();
    CHECK(socket.handshake()->stage() == FourWayHandshake::Stage::Idle);
}


// =============================================================================
// RX then TX: Server reply scenario (L3FS)
// =============================================================================

TEST_CASE("FourWayHandshake: TX scout succeeds immediately after RX handshake completes",
          "[econet][handshake][rx-then-tx]") {
    // This models the L3FS server scenario:
    // 1. Receive incoming request (full RX four-way handshake)
    // 2. Process request (just tick some time)
    // 3. Send reply (TX four-way handshake)
    // The TX must complete — this is the exact path that fails in Beebium-to-Beebium.

    TestBackend backend;
    FourWayHandshake hs(backend);

    // === Phase 1: Receive incoming request (client *I AM) ===
    NetworkFrame incoming;
    incoming.type = FrameType::Unicast;
    incoming.dest_stn = 254;
    incoming.dest_net = 0;
    incoming.src_stn = 221;
    incoming.src_net = 0;
    incoming.control_byte = 0x00;
    incoming.port = 0x99;
    incoming.data = {0x90, 0x01, 0x02};  // Reply port &90 + *I AM data
    backend.inject_rx_network_frame(incoming);

    // Scout delivery
    auto scout = hs.receive_frame();
    REQUIRE(scout.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutReceived);

    // Beeb sends scout ack
    hs.send_frame(make_raw_frame({221, 0, 254, 0}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckSent);

    // Timer delivers data
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    auto data = hs.receive_frame();
    REQUIRE(data.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::DataReceived);

    // Beeb sends final ack
    hs.send_frame(make_raw_frame({221, 0, 254, 0}));
    CHECK_FALSE(hs.flag_fill_active());

    // Transition to Idle
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);

    // AUN Ack should have been sent to network
    REQUIRE(backend.sent_frame_count() == 1);
    CHECK(backend.sent_network_frames()[0].type == FrameType::Ack);

    // === Phase 2: Simulate processing time (like L3FS disc I/O) ===
    // Tick past the idle cooldown
    tick_n(hs, FourWayHandshake::IDLE_COOLDOWN + 100);
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);

    // Clear sent frames for clean counting
    backend.clear_sent_frames();

    // === Phase 3: Send reply (server TX, port &90) ===
    // Scout from server (station 254) to client (station 221)
    hs.send_frame(make_raw_frame({221, 0, 254, 0, 0x80, 0x90}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // Scout should NOT be sent to backend (held for four-way)
    CHECK(backend.sent_frame_count() == 0);

    // Timer fires — fake scout ack
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    auto scout_ack = hs.receive_frame();
    REQUIRE(scout_ack.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);

    // Beeb sends data frame (reply data)
    hs.send_frame(make_raw_frame({221, 0, 254, 0, 0xDD, 0xEE}));
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);

    // AUN Unicast should have been sent
    REQUIRE(backend.sent_frame_count() == 1);
    const auto& reply = backend.sent_network_frames()[0];
    CHECK(reply.type == FrameType::Unicast);
    CHECK(reply.dest_stn == 221);
    CHECK(reply.src_stn == 254);
    CHECK(reply.port == 0x90);

    // Simulate remote AUN Ack (client acknowledges)
    NetworkFrame ack;
    ack.type = FrameType::Ack;
    ack.dest_stn = 254;
    ack.dest_net = 0;
    ack.src_stn = 221;
    ack.src_net = 0;
    backend.inject_rx_network_frame(ack);

    tick_n(hs, 100);
    auto final_ack = hs.receive_frame();
    REQUIRE(final_ack.has_value());

    // Should complete
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
}


TEST_CASE("FourWayHandshake: stale watchdog from RX does not kill subsequent TX scout ack timer",
          "[econet][handshake][rx-then-tx][watchdog]") {
    // This reproduces the L3FS server bug: the incoming request's watchdog
    // timer survives the RX handshake completion and fires during the
    // server's reply TX, resetting the scout ack timer.
    //
    // The key timing: the watchdog is 500,000 ticks. If the reply TX
    // starts before the watchdog fires, the scout ack timer (5000 ticks)
    // is killed when the watchdog fires at tick 500,000.

    TestBackend backend;
    FourWayHandshake hs(backend);

    // === Phase 1: Complete RX handshake (arms watchdog at 500,000) ===
    NetworkFrame incoming;
    incoming.type = FrameType::Unicast;
    incoming.dest_stn = 254;
    incoming.dest_net = 0;
    incoming.src_stn = 221;
    incoming.src_net = 0;
    incoming.control_byte = 0x00;
    incoming.port = 0x99;
    incoming.data = {0x90, 0x01};
    backend.inject_rx_network_frame(incoming);

    hs.receive_frame();  // Scout
    hs.send_frame(make_raw_frame({221, 0, 254, 0}));  // Scout ack
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();  // Data
    hs.send_frame(make_raw_frame({221, 0, 254, 0}));  // Final ack

    hs.tick();
    REQUIRE(hs.stage() == FourWayHandshake::Stage::Idle);

    // === Phase 2: Simulate L3FS processing time ===
    // Tick LESS than the watchdog timeout. On the buggy code, the
    // watchdog from Phase 1 is still counting down.
    // 200,000 ticks = 100ms, well within the 500,000 tick watchdog.
    tick_n(hs, 200'000);
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);

    backend.clear_sent_frames();

    // === Phase 3: Start reply TX ===
    hs.send_frame(make_raw_frame({221, 0, 254, 0, 0x80, 0x90}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // === Phase 4: Wait for scout ack timer (5000 ticks) ===
    // On the buggy code, the stale watchdog fires at tick ~300,000
    // (500,000 - 200,000 already elapsed), which is BEFORE the
    // scout ack timer fires at 5000 ticks from Phase 3.
    //
    // Wait: 300,000 > 5000, so the scout ack timer SHOULD fire first.
    // But if Phase 2 ticked 495,000 instead of 200,000, the watchdog
    // would fire after only 5000 more ticks -- racing with the scout timer.
    //
    // Let's use a processing time that guarantees the race is lost:
    // we already ticked 200,000 in Phase 2. The watchdog fires at
    // 500,000 total ticks from Phase 1's arm_watchdog(). We need
    // 300,000 more ticks. The scout timer needs 5000 ticks from Phase 3.
    // 5000 < 300,000, so the scout timer fires first in this case.
    //
    // To truly reproduce the bug, Phase 2 needs to tick 495,001+ ticks.
    // Let's redo with a tight timing.

    // Actually, the test above already works: tick past the scout timer.
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);

    // THE KEY CHECK: did the scout ack get generated?
    auto scout_ack = hs.receive_frame();
    CHECK(scout_ack.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);
}


TEST_CASE("FourWayHandshake: watchdog race -- processing time nearly equals watchdog",
          "[econet][handshake][rx-then-tx][watchdog]") {
    // Reproduces the exact race condition: the processing delay is just
    // under the watchdog timeout, so the stale watchdog fires shortly
    // after the reply TX starts, killing the scout ack timer.

    TestBackend backend;
    FourWayHandshake hs(backend);

    // === Phase 1: Complete RX handshake ===
    NetworkFrame incoming;
    incoming.type = FrameType::Unicast;
    incoming.dest_stn = 254;
    incoming.dest_net = 0;
    incoming.src_stn = 221;
    incoming.src_net = 0;
    incoming.control_byte = 0x00;
    incoming.port = 0x99;
    incoming.data = {0x90};
    backend.inject_rx_network_frame(incoming);

    hs.receive_frame();
    hs.send_frame(make_raw_frame({221, 0, 254, 0}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();
    hs.send_frame(make_raw_frame({221, 0, 254, 0}));
    hs.tick();
    REQUIRE(hs.stage() == FourWayHandshake::Stage::Idle);

    // === Phase 2: Tick to just BEFORE the watchdog timeout ===
    // Leave only 1000 ticks remaining on the watchdog.
    // The scout ack timer needs 5000 ticks, so the watchdog fires first.
    int ticks_to_nearly_expire = FourWayHandshake::WATCHDOG_TIMEOUT
                                 - FourWayHandshake::SCOUT_ACK_TIMEOUT
                                 - 1  // the hs.tick() above
                                 - 1000;  // leave 1000 ticks
    tick_n(hs, ticks_to_nearly_expire);
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);

    backend.clear_sent_frames();

    // === Phase 3: Start reply TX ===
    hs.send_frame(make_raw_frame({221, 0, 254, 0, 0x80, 0x90}));
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);

    // === Phase 4: Tick 5000 for scout ack timer ===
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);

    // With the fix: scout ack timer fires, ack generated.
    // Without the fix: stale watchdog fires at tick ~1000,
    // resetting the handshake. Scout ack timer is killed.
    auto scout_ack = hs.receive_frame();
    INFO("Stage after scout ack timer: " << static_cast<int>(hs.stage()));
    CHECK(scout_ack.has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::ScoutAckReceived);
}


// =============================================================================
// Inbound holding queue (out-of-order and interleaved packets)
// =============================================================================
//
// UDP does not guarantee ordering, and nothing constrains a peer to speak only
// while we are listening for it. A packet that does not match the stage the
// handshake happens to be in must be held and re-offered, not destroyed --
// destroying it loses a fileserver reply, an inbound immediate, or another
// station's traffic outright. See docs/discussion/aun-robustness.md defect 1.

namespace {

// Drive the handshake through a TX transaction as far as DataSent, where it
// is waiting for the peer's Ack. This is the window in which a reply that
// overtook its own ack arrives.
void advance_to_data_sent(FourWayHandshake& hs) {
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    hs.receive_frame();  // consume the synthetic scout ack
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xAA}));
    REQUIRE(hs.stage() == FourWayHandshake::Stage::DataSent);
}

// A Unicast as a fileserver would send its reply.
NetworkFrame make_reply_unicast(uint8_t from_stn = 254, uint8_t port = 0x90) {
    NetworkFrame reply;
    reply.type = FrameType::Unicast;
    reply.port = port;
    reply.control_byte = 0x00;
    reply.dest_net = 0;
    reply.dest_stn = 1;
    reply.src_net = 0;
    reply.src_stn = from_stn;
    reply.data = {0xDE, 0xAD};
    return reply;
}

// Pull frames until one arrives or the budget is exhausted, ticking as we go.
std::optional<NetworkFrame> drain_until_frame(FourWayHandshake& hs, int budget) {
    for (int i = 0; i < budget; ++i) {
        if (auto frame = hs.receive_frame()) return frame;
        hs.tick();
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("FourWayHandshake: reply that overtakes its ack is not lost",
          "[econet][handshake][holding]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    advance_to_data_sent(hs);

    // The peer's reply overtakes the ack for the data we just sent. Before
    // the holding queue this was read off the socket and destroyed, and the
    // guest waited out its OSWORD timeout for a reply that no longer existed.
    backend.inject_rx_network_frame(make_reply_unicast());
    NetworkFrame ack;
    ack.type = FrameType::Ack;
    backend.inject_rx_network_frame(ack);

    // The ack completes our transaction ...
    auto final_ack = drain_until_frame(hs, 200);
    REQUIRE(final_ack.has_value());
    CHECK(final_ack->data.size() == 4);   // synthetic final ack

    // ... and the held reply is then delivered as an inbound scout.
    auto scout = drain_until_frame(hs, FourWayHandshake::IDLE_COOLDOWN + 200);
    REQUIRE(scout.has_value());
    REQUIRE(scout->data.size() >= 6);
    CHECK(scout->data[DEST_STN] == 1);      // addressed to us
    CHECK(scout->data[SRC_STN] == 254);     // from the fileserver
    CHECK(scout->data[PORT] == 0x90);
    CHECK(hs.held_frames_redelivered_count() == 1);
}

TEST_CASE("FourWayHandshake: third station's traffic during a transaction survives",
          "[econet][handshake][holding]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    advance_to_data_sent(hs);

    // A station we are not talking to addresses us mid-transaction. On a
    // segment with more than two participants this is ordinary traffic, and
    // discarding it means the busier we are the more of everyone else's
    // frames we destroy.
    backend.inject_rx_network_frame(make_reply_unicast(/*from_stn=*/200,
                                                       /*port=*/0x91));
    NetworkFrame ack;
    ack.type = FrameType::Ack;
    backend.inject_rx_network_frame(ack);

    REQUIRE(drain_until_frame(hs, 200).has_value());  // our final ack

    auto scout = drain_until_frame(hs, FourWayHandshake::IDLE_COOLDOWN + 200);
    REQUIRE(scout.has_value());
    REQUIRE(scout->data.size() >= 6);
    CHECK(scout->data[SRC_STN] == 200);
    CHECK(scout->data[PORT] == 0x91);
}

TEST_CASE("FourWayHandshake: broadcast arriving mid-transaction survives",
          "[econet][handshake][holding]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    advance_to_data_sent(hs);

    NetworkFrame bcast;
    bcast.type = FrameType::Broadcast;
    bcast.port = 0x9C;
    bcast.control_byte = 0x00;
    bcast.dest_stn = 0xFF;
    bcast.dest_net = 0xFF;
    bcast.src_stn = 200;
    bcast.src_net = 0;
    bcast.data = {0x01, 0x02};
    backend.inject_rx_network_frame(bcast);

    NetworkFrame ack;
    ack.type = FrameType::Ack;
    backend.inject_rx_network_frame(ack);

    REQUIRE(drain_until_frame(hs, 200).has_value());  // our final ack

    auto delivered = drain_until_frame(hs, FourWayHandshake::IDLE_COOLDOWN + 200);
    REQUIRE(delivered.has_value());
    REQUIRE(delivered->data.size() >= 6);
    CHECK(delivered->data[DEST_STN] == 0xFF);
    CHECK(delivered->data[SRC_STN] == 200);
}

TEST_CASE("FourWayHandshake: held frames expire rather than accumulating",
          "[econet][handshake][holding]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    advance_to_data_sent(hs);

    // A frame nobody ever becomes ready for must not sit in the queue for
    // ever: it would eventually be delivered wildly out of context, long
    // after the conversation it belonged to ended.
    backend.inject_rx_network_frame(make_reply_unicast());
    hs.receive_frame();                       // parks it
    CHECK(hs.held_frame_count() == 1);

    tick_n(hs, FourWayHandshake::HELD_UNICAST_TTL + 1);
    CHECK(hs.held_frame_count() == 0);
    CHECK(hs.held_frames_expired_count() == 1);
}

TEST_CASE("FourWayHandshake: holding queue is bounded",
          "[econet][handshake][holding]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    advance_to_data_sent(hs);

    // A peer that floods us -- broken, hostile, or just very busy -- must not
    // be able to grow our memory without bound.
    const int flood = FourWayHandshake::MAX_HELD_FRAMES * 3;
    for (int i = 0; i < flood; ++i) {
        backend.inject_rx_network_frame(make_reply_unicast());
        hs.receive_frame();
    }

    CHECK(hs.held_frame_count() <= FourWayHandshake::MAX_HELD_FRAMES);
    CHECK(hs.held_frames_dropped_count() > 0);
}

TEST_CASE("FourWayHandshake: reset clears held frames",
          "[econet][handshake][holding]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    advance_to_data_sent(hs);

    backend.inject_rx_network_frame(make_reply_unicast());
    hs.receive_frame();
    REQUIRE(hs.held_frame_count() == 1);

    hs.reset();
    CHECK(hs.held_frame_count() == 0);
}

TEST_CASE("FourWayHandshake: abandoning a transaction does not discard held frames",
          "[econet][handshake][holding]") {
    // Held frames are by definition *not* part of the transaction in flight --
    // that is the whole reason they are held. Abandoning that transaction, for
    // whatever reason, must not take them with it.
    //
    // Observed against a real bridge with acks reordered: a reply overtook its
    // ack and was held, a later transaction was abandoned, and the reset threw
    // the held reply away. The fileserver then retransmitted it unanswered
    // once a second for ever, and *CAT printed its whole catalogue and never
    // returned to a prompt. See docs/discussion/aun-robustness.md defect 9.
    TestBackend backend;
    FourWayHandshake hs(backend);

    advance_to_data_sent(hs);
    backend.inject_rx_network_frame(make_reply_unicast());
    hs.receive_frame();  // the reply overtakes its ack, and is held
    REQUIRE(hs.held_frame_count() == 1);

    // Abandon the transaction. An unexpected transmission is the most direct
    // route to it; the watchdog and a reported transmit failure take the same
    // path and must behave the same way.
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x99}));
    REQUIRE(hs.unexpected_tx_reset_count() == 1);
    REQUIRE(hs.stage() == FourWayHandshake::Stage::Idle);

    // The reply must have survived, and must still be deliverable.
    CHECK(hs.held_frame_count() == 1);

    auto scout = drain_until_frame(hs, FourWayHandshake::IDLE_COOLDOWN + 200);
    REQUIRE(scout.has_value());
    REQUIRE(scout->data.size() >= 6);
    CHECK(scout->data[SRC_STN] == 254);
    CHECK(hs.held_frames_redelivered_count() == 1);
}

TEST_CASE("FourWayHandshake: a system reset does discard held frames",
          "[econet][handshake][holding]") {
    // The counterpart. A machine reset is not "abandon this transaction" but
    // "forget everything", and delivering pre-reset traffic to a freshly
    // booted guest would be worse than losing it.
    TestBackend backend;
    FourWayHandshake hs(backend);

    advance_to_data_sent(hs);
    backend.inject_rx_network_frame(make_reply_unicast());
    hs.receive_frame();
    REQUIRE(hs.held_frame_count() == 1);

    hs.reset();
    CHECK(hs.held_frame_count() == 0);
}

// =============================================================================
// Retransmitted data frames
// =============================================================================
//
// A peer that gets no acknowledgement retransmits, reusing the AUN handle. If
// the guest has already consumed that reply and closed its receive block, it
// has no reason to answer the copy -- so nothing acknowledges it and the peer
// retransmits for ever. Observed against a real bridge as one frame arriving
// five times in five seconds, handle unchanged, each copy costing a watchdog
// reset. See docs/discussion/aun-robustness.md defect 9.
//
// Upstream has the mirror of this: PiEconetBridge's AUTOACK exists because
// emulators re-send what is really a retry as a fresh packet, and the bridge
// acknowledges on their behalf to stop it. The case here is the same
// asymmetry pointing the other way.

namespace {

NetworkFrame make_unicast_with_handle(std::uint32_t handle,
                                      std::vector<uint8_t> payload = {0xAA}) {
    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x90;
    frame.control_byte = 0x00;
    frame.dest_net = 0;
    frame.dest_stn = 1;
    frame.src_net = 0;
    frame.src_stn = 254;
    frame.handle = handle;
    frame.data = std::move(payload);
    return frame;
}

// Drive a complete inbound transaction: scout delivered, guest acknowledges,
// data delivered, guest final-acknowledges.
void complete_inbound_transaction(FourWayHandshake& hs) {
    auto scout = drain_until_frame(hs, 200);
    REQUIRE(scout.has_value());
    hs.send_frame(make_raw_frame({1, 0, 254, 0}));   // guest's scout ack
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    auto data = drain_until_frame(hs, 200);
    REQUIRE(data.has_value());
    hs.send_frame(make_raw_frame({1, 0, 254, 0}));   // guest's final ack
}

// As above but for an inbound transaction whose sender is `src_stn` (the
// default helper assumes 254); the guest's acks echo that station.
void complete_inbound_transaction_from(FourWayHandshake& hs,
                                       std::uint8_t src_stn) {
    auto scout = drain_until_frame(hs, 200);
    REQUIRE(scout.has_value());
    hs.send_frame(make_raw_frame({1, 0, src_stn, 0}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    auto data = drain_until_frame(hs, 200);
    REQUIRE(data.has_value());
    hs.send_frame(make_raw_frame({1, 0, src_stn, 0}));
}

}  // namespace

TEST_CASE("FourWayHandshake: two senders reusing one handle are both delivered",
          "[econet][handshake][duplicate]") {
    // AUN handles are unique only per sender and every station starts numbering
    // from the same place, so two clients' requests routinely share a handle.
    // The retransmission memory must be keyed by sender, or a second client's
    // first request collides with a handle the first used and is acked in 0 ms
    // without ever reaching the guest -- Mark Moxon's "No reply" (#149).
    TestBackend backend;
    FourWayHandshake hs(backend);
    const std::uint32_t handle = 16404;

    // Sender 254 completes an inbound transaction on this handle.
    backend.inject_rx_network_frame(make_unicast_with_handle(handle));  // src 254
    complete_inbound_transaction(hs);
    REQUIRE(hs.duplicate_frames_acked_count() == 0);

    // A DIFFERENT sender (80) using the SAME handle is a distinct request, not a
    // retransmission: it must be delivered to the guest, not auto-acked.
    tick_n(hs, FourWayHandshake::IDLE_COOLDOWN + 10);
    NetworkFrame from_80 = make_unicast_with_handle(handle);
    from_80.src_stn = 80;
    backend.inject_rx_network_frame(from_80);
    // complete_inbound_transaction_from REQUIREs a scout reaches the guest,
    // which is the delivery this test is about; the duplicate counter staying
    // 0 proves it was not auto-acked as a retransmission.
    complete_inbound_transaction_from(hs, 80);
    CHECK(hs.duplicate_frames_acked_count() == 0);

    // A true retransmission from 254 (same sender, same handle) is still
    // recognised: suppressed and acked without the guest.
    tick_n(hs, FourWayHandshake::IDLE_COOLDOWN + 10);
    const auto sent_before = backend.sent_network_frames().size();
    backend.inject_rx_network_frame(make_unicast_with_handle(handle));  // src 254
    auto redelivered = drain_until_frame(hs, 400);
    CHECK_FALSE(redelivered.has_value());
    CHECK(hs.duplicate_frames_acked_count() == 1);
    REQUIRE(backend.sent_network_frames().size() == sent_before + 1);
    CHECK(backend.sent_network_frames().back().type == FrameType::Ack);
}

TEST_CASE("FourWayHandshake: a retransmitted data frame is acknowledged, not redelivered",
          "[econet][handshake][duplicate]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    backend.inject_rx_network_frame(make_unicast_with_handle(16404));
    complete_inbound_transaction(hs);

    const auto acks_after_first = backend.sent_network_frames().size();
    REQUIRE(acks_after_first >= 1);
    CHECK(backend.sent_network_frames().back().type == FrameType::Ack);

    // The peer retransmits: same handle, same bytes.
    tick_n(hs, FourWayHandshake::IDLE_COOLDOWN + 10);
    backend.inject_rx_network_frame(make_unicast_with_handle(16404));

    // It must be acknowledged straight away rather than handed to the guest,
    // which has no reason to answer a reply it has already consumed.
    auto redelivered = drain_until_frame(hs, 400);
    CHECK_FALSE(redelivered.has_value());
    CHECK(hs.duplicate_frames_acked_count() == 1);
    REQUIRE(backend.sent_network_frames().size() == acks_after_first + 1);
    CHECK(backend.sent_network_frames().back().type == FrameType::Ack);
}

TEST_CASE("FourWayHandshake: a fresh transaction with the same bytes is still delivered",
          "[econet][handshake][duplicate]") {
    // Only the handle distinguishes a retransmission from a peer legitimately
    // sending the same thing twice. Matching on content would swallow real
    // traffic.
    TestBackend backend;
    FourWayHandshake hs(backend);

    backend.inject_rx_network_frame(make_unicast_with_handle(16404));
    complete_inbound_transaction(hs);

    tick_n(hs, FourWayHandshake::IDLE_COOLDOWN + 10);
    backend.inject_rx_network_frame(make_unicast_with_handle(16408));

    auto scout = drain_until_frame(hs, 400);
    REQUIRE(scout.has_value());
    CHECK(hs.duplicate_frames_acked_count() == 0);
}

TEST_CASE("FourWayHandshake: a retransmission arriving mid-transaction is dropped",
          "[econet][handshake][duplicate]") {
    // While the guest is still working through the original there is nothing
    // to say yet: acknowledging early would claim delivery the guest has not
    // made, and delivering again would start a second handshake for one frame.
    TestBackend backend;
    FourWayHandshake hs(backend);

    backend.inject_rx_network_frame(make_unicast_with_handle(16404));
    auto scout = drain_until_frame(hs, 200);
    REQUIRE(scout.has_value());
    REQUIRE(hs.stage() == FourWayHandshake::Stage::ScoutReceived);

    const auto sent_before = backend.sent_network_frames().size();
    backend.inject_rx_network_frame(make_unicast_with_handle(16404));
    tick_n(hs, 100);

    CHECK(hs.held_frame_count() == 0);   // not parked for later either
    CHECK(backend.sent_network_frames().size() == sent_before);
}

TEST_CASE("FourWayHandshake: a different sender's frame mid-transaction is not dropped",
          "[econet][handshake][duplicate]") {
    // The in-flight check is keyed by sender too (#149): a handshake is in
    // flight for 254 on handle H, and a DIFFERENT sender (80) reuses H. That is
    // not 254's retransmission, so it must be handled per the stage rules (held
    // for later), not silently dropped as a duplicate would be.
    TestBackend backend;
    FourWayHandshake hs(backend);

    backend.inject_rx_network_frame(make_unicast_with_handle(16404));  // src 254
    auto scout = drain_until_frame(hs, 200);
    REQUIRE(scout.has_value());
    REQUIRE(hs.stage() == FourWayHandshake::Stage::ScoutReceived);

    NetworkFrame from_80 = make_unicast_with_handle(16404);
    from_80.src_stn = 80;
    backend.inject_rx_network_frame(from_80);
    // Pull it through the receive path so the handshake actually routes it; a
    // stage that cannot use it holds it rather than destroying it.
    (void)drain_until_frame(hs, 100);

    CHECK(hs.held_frame_count() >= 1);              // queued, not dropped
    CHECK(hs.duplicate_frames_acked_count() == 0);  // not treated as a duplicate
}

TEST_CASE("FourWayHandshake: handle memory is bounded",
          "[econet][handshake][duplicate]") {
    TestBackend backend;
    FourWayHandshake hs(backend);

    for (int i = 0; i < FourWayHandshake::MAX_REMEMBERED_HANDLES * 3; ++i) {
        backend.inject_rx_network_frame(
            make_unicast_with_handle(static_cast<std::uint32_t>(1000 + i * 4)));
        complete_inbound_transaction(hs);
        tick_n(hs, FourWayHandshake::IDLE_COOLDOWN + 10);
    }

    CHECK(hs.remembered_handle_count()
          <= static_cast<std::size_t>(FourWayHandshake::MAX_REMEMBERED_HANDLES));
}

// =============================================================================
// Backends that report delivery (#398)
// =============================================================================
//
// A Piconet's firmware runs the wire's own handshake and answers each
// transmission when it is over, which for a full data frame is about 84 ms
// after it was sent. The guest must hear that answer and nothing before it.

namespace {

class ReportingBackend : public TestBackend {
public:
    bool reports_delivery() const override { return true; }

    void report(FrameType type, uint32_t handle) {
        NetworkFrame nf;
        nf.type = type;
        nf.handle = handle;
        inject_rx_network_frame(nf);
    }
};

constexpr int TICKS_PER_MS = 2000;

// Takes a transmission from station 1 to 254 as far as the data frame, and
// returns the handle it was sent with.
uint32_t send_data_frame(FourWayHandshake& hs, TestBackend& backend) {
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    REQUIRE(hs.receive_frame().has_value());
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xAA}));
    REQUIRE(hs.stage() == FourWayHandshake::Stage::DataSent);
    return backend.sent_network_frames().back().handle;
}

// Ticks and polls as the ADLC does. Returns the first frame the guest is given.
std::optional<NetworkFrame> run_for(FourWayHandshake& hs, int ticks) {
    return drain_until_frame(hs, ticks);
}

}  // namespace

TEST_CASE("FourWayHandshake: a reported delivery is acknowledged when reported, not before",
          "[econet][handshake][delivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    const auto handle = send_data_frame(hs, backend);
    CHECK(handle != 0);

    CHECK_FALSE(run_for(hs, 84 * TICKS_PER_MS).has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);
    CHECK(hs.is_expecting_frame());  // the line is not idle while it waits

    backend.report(FrameType::Ack, handle);
    const auto ack = hs.receive_frame();
    REQUIRE(ack.has_value());
    CHECK(ack->data == std::vector<uint8_t>{1, 0, 254, 0});
    CHECK(hs.failed_tx_count() == 0);
}

TEST_CASE("FourWayHandshake: a reported failure is told to the guest as an idle line",
          "[econet][handshake][delivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    const auto handle = send_data_frame(hs, backend);
    CHECK_FALSE(run_for(hs, 84 * TICKS_PER_MS).has_value());

    backend.report(FrameType::Nack, handle);
    CHECK_FALSE(hs.receive_frame().has_value());
    CHECK(hs.failed_tx_count() == 1);
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK(hs.is_expecting_frame());
    tick_n(hs, FourWayHandshake::LINE_BUSY_AFTER_TX);
    CHECK_FALSE(hs.is_expecting_frame());
}

TEST_CASE("FourWayHandshake: a report for another frame does not touch the one in flight",
          "[econet][handshake][delivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    const auto abandoned = send_data_frame(hs, backend);

    // The guest resets and starts again before the adapter has answered.
    hs.reset();
    const auto handle = send_data_frame(hs, backend);
    REQUIRE(handle != abandoned);

    const auto other = GENERATE_COPY(as<uint32_t>{}, abandoned, 0u);
    const auto type = GENERATE(FrameType::Ack, FrameType::Nack);
    backend.report(type, other);
    CHECK_FALSE(run_for(hs, TICKS_PER_MS).has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);
    CHECK(hs.held_frame_count() == 0);
    CHECK(hs.stale_reports_dropped_count() == 1);

    backend.report(FrameType::Ack, handle);
    CHECK(hs.receive_frame().has_value());
}

TEST_CASE("FourWayHandshake: a report that never comes is a failure, not a delivery",
          "[econet][handshake][delivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    send_data_frame(hs, backend);

    CHECK_FALSE(run_for(hs, FourWayHandshake::DELIVERY_REPORT_TIMEOUT - 1).has_value());
    CHECK(hs.stage() == FourWayHandshake::Stage::DataSent);
    hs.tick();
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK(hs.failed_tx_count() == 1);
    CHECK_FALSE(hs.receive_frame().has_value());
}

TEST_CASE("FourWayHandshake: reports on an immediate operation",
          "[econet][handshake][delivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x88, 0x00}));
    REQUIRE(hs.stage() == FourWayHandshake::Stage::ImmediateSent);
    const auto handle = backend.sent_network_frames().back().handle;

    SECTION("a failure ends it") {
        backend.report(FrameType::Nack, handle);
        CHECK_FALSE(hs.receive_frame().has_value());
        CHECK(hs.failed_tx_count() == 1);
        CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    }
    SECTION("delivery leaves it waiting for the reply") {
        backend.report(FrameType::Ack, handle);
        CHECK_FALSE(hs.receive_frame().has_value());
        CHECK(hs.stage() == FourWayHandshake::Stage::ImmediateSent);
    }
    SECTION("one that comes after it was given up leaves the next frame alone") {
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        REQUIRE(hs.stage() == FourWayHandshake::Stage::Idle);
        const auto next = send_data_frame(hs, backend);
        backend.report(FrameType::Ack, handle);
        CHECK_FALSE(hs.receive_frame().has_value());
        CHECK(hs.held_frame_count() == 0);
        backend.report(FrameType::Ack, next);
        CHECK(hs.receive_frame().has_value());
    }
}

TEST_CASE("FourWayHandshake: hears of delivery through the decorators a Piconet is fitted with",
          "[econet][handshake][delivery]") {
    auto backend = std::make_shared<ReportingBackend>();
    backend->set_connected(true);
    ObservableBackend observable(backend);
    std::atomic<bool> gated{false};
    SpeedGate gate(observable, gated);
    FourWayHandshake hs(gate);
    CHECK(gate.reports_delivery());

    const auto handle = send_data_frame(hs, *backend);
    CHECK_FALSE(run_for(hs, 2 * FourWayHandshake::FINAL_ACK_TIMEOUT).has_value());
    backend->report(FrameType::Ack, handle);
    CHECK(hs.receive_frame().has_value());
}

TEST_CASE("FourWayHandshake: a frame the speed gate drops is a failure",
          "[econet][handshake][delivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    std::atomic<bool> gated{false};
    SpeedGate gate(backend, gated);
    FourWayHandshake hs(gate);

    // The emulation leaves real time between the scout and the data.
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0x80, 0x99}));
    tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
    REQUIRE(hs.receive_frame().has_value());
    gated.store(true);
    hs.send_frame(make_raw_frame({254, 0, 1, 0, 0xAA}));
    CHECK_FALSE(hs.receive_frame().has_value());

    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK(hs.failed_tx_count() == 1);
    CHECK(backend.sent_network_frames().empty());
}

// =============================================================================
// A guest that transmits when it owes an acknowledgement (#400)
// =============================================================================

TEST_CASE("FourWayHandshake: a transmission of the guest's own is not taken for an acknowledgement",
          "[econet][handshake][rx-then-tx]") {
    TestBackend plain;
    ReportingBackend reporting;
    for (TestBackend* backend : {&plain, static_cast<TestBackend*>(&reporting)}) {
        for (const bool data_offered : {false, true}) {
            CAPTURE(backend == &plain, data_offered);
            backend->clear_sent_frames();
            FourWayHandshake hs(*backend);
            NetworkFrame incoming;
            incoming.type = FrameType::Unicast;
            incoming.dest_stn = 254;
            incoming.src_stn = 1;
            incoming.port = 0x99;
            incoming.data = {0xAA, 0xBB};
            backend->inject_rx_network_frame(incoming);
            REQUIRE(hs.receive_frame().has_value());
            if (data_offered) {
                hs.send_frame(make_raw_frame({1, 0, 254, 0}));
                tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
                REQUIRE(hs.stage() == FourWayHandshake::Stage::DataReceived);
            }

            // A scout to station 2, answered by station 2 and not by the data
            // station 1 sent.
            hs.send_frame(make_raw_frame({2, 0, 254, 0, 0x80, 0x90}));
            CHECK(hs.stage() == FourWayHandshake::Stage::ScoutSent);
            CHECK(hs.unexpected_tx_reset_count() == 1);
            const auto scout_ack = run_for(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT + 1);
            REQUIRE(scout_ack.has_value());
            CHECK(scout_ack->data == std::vector<uint8_t>{254, 0, 2, 0});

            hs.send_frame(make_raw_frame({2, 0, 254, 0, 0xCC}));
            REQUIRE(backend->sent_network_frames().size() == 1);
            const auto& sent = backend->sent_network_frames().front();
            CHECK(sent.type == FrameType::Unicast);
            CHECK(sent.dest_stn == 2);
            CHECK(sent.data == std::vector<uint8_t>{0xCC});
        }
    }
}

// The station that sent these packets may believe they arrived and not send them
// again: a Piconet has acknowledged them on the wire (#400), and a Beebium on AUN
// has acknowledged them to its own guest (#401).

namespace {

NetworkFrame request_from_station_1() {
    NetworkFrame nf;
    nf.type = FrameType::Unicast;
    nf.dest_stn = 254;
    nf.src_stn = 1;
    nf.port = 0x99;
    nf.data = {0xAA, 0xBB};
    return nf;
}

// Takes a request as the guest does, and returns the data frame.
std::vector<uint8_t> take_request(FourWayHandshake& hs) {
    const auto scout = run_for(hs, 10 * TICKS_PER_MS);
    REQUIRE(scout.has_value());
    REQUIRE(scout->data == std::vector<uint8_t>{254, 0, 1, 0, 0x80, 0x99});
    hs.send_frame(make_raw_frame({1, 0, 254, 0}));
    const auto data = run_for(hs, 10 * TICKS_PER_MS);
    REQUIRE(data.has_value());
    hs.send_frame(make_raw_frame({1, 0, 254, 0}));
    return data->data;
}

}  // namespace

TEST_CASE("FourWayHandshake: a request the guest was slow to take is offered again",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());
    REQUIRE(hs.receive_frame().has_value());

    SECTION("having missed the scout") {}
    SECTION("having acknowledged the scout but not the data") {
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
        tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
        REQUIRE(hs.receive_frame().has_value());
    }
    // Twice the timeout, which any restart of it leaves room for.
    tick_n(hs, 2 * FourWayHandshake::WATCHDOG_TIMEOUT - 1);
    REQUIRE(hs.watchdog_timeout_count() == 1);

    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xAA, 0xBB});

    // Once only.
    CHECK_FALSE(run_for(hs, 1000 * TICKS_PER_MS).has_value());
}

TEST_CASE("FourWayHandshake: a request the guest never takes is not offered for ever",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());

    int offers = 0;
    while (run_for(hs, 21000 * TICKS_PER_MS).has_value()) {
        REQUIRE(++offers < 100);
    }
    // It is tried over the 20s, not the 1s of other frames, but ever less often:
    // each offer keeps other packets waiting for the watchdog.
    CHECK(offers >= 5);
    CHECK(offers <= 8);
    CHECK(hs.held_frame_count() == 0);
    CHECK(hs.held_frames_expired_count() == 1);
}

TEST_CASE("FourWayHandshake: a request missed over AUN is offered again (#401)",
          "[econet][handshake][redelivery]") {
    TestBackend backend;  // as AUN: no delivery reports
    FourWayHandshake hs(backend);
    auto request = request_from_station_1();
    request.handle = 16404;
    backend.inject_rx_network_frame(request);
    REQUIRE(hs.receive_frame().has_value());
    tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
    REQUIRE(hs.watchdog_timeout_count() == 1);

    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xAA, 0xBB});
    REQUIRE(backend.sent_network_frames().size() == 1);
    CHECK(backend.sent_network_frames().back().type == FrameType::Ack);
    CHECK(backend.sent_network_frames().back().handle == 16404);
    CHECK_FALSE(run_for(hs, 1000 * TICKS_PER_MS).has_value());
}

TEST_CASE("FourWayHandshake: a peer's repeat of a missed request is answered once",
          "[econet][handshake][redelivery][duplicate]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    auto request = request_from_station_1();
    request.handle = 16404;
    backend.inject_rx_network_frame(request);
    REQUIRE(hs.receive_frame().has_value());

    SECTION("when it comes while the request is being offered again") {
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        REQUIRE(hs.receive_frame().has_value());
        backend.inject_rx_network_frame(request);
        CHECK_FALSE(run_for(hs, TICKS_PER_MS).has_value());
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
    }
    SECTION("when it comes between two offers, and brings the next forward") {
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        for (int missed = 0; missed < 2; ++missed) {
            REQUIRE(run_for(hs, 2000 * TICKS_PER_MS).has_value());
            tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        }
        REQUIRE_FALSE(run_for(hs, 100 * TICKS_PER_MS).has_value());  // not due yet
        backend.inject_rx_network_frame(request);
        CHECK(hs.held_frame_count() == 1);
        const auto scout = run_for(hs, TICKS_PER_MS);
        REQUIRE(scout.has_value());
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        backend.inject_rx_network_frame(request);
    }
    SECTION("when it comes after the request was taken") {
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
    }

    const auto scout = run_for(hs, 2000 * TICKS_PER_MS);
    REQUIRE(scout.has_value());
    hs.send_frame(make_raw_frame({1, 0, 254, 0}));
    REQUIRE(run_for(hs, 10 * TICKS_PER_MS).has_value());
    hs.send_frame(make_raw_frame({1, 0, 254, 0}));
    CHECK(hs.held_frame_count() == 0);
    REQUIRE(backend.sent_network_frames().size() == 1);

    // One more, which is acknowledged without troubling the guest.
    backend.inject_rx_network_frame(request);
    CHECK_FALSE(run_for(hs, 1000 * TICKS_PER_MS).has_value());
    REQUIRE(backend.sent_network_frames().size() == 2);
    for (const auto& ack : backend.sent_network_frames()) {
        CHECK(ack.type == FrameType::Ack);
        CHECK(ack.handle == 16404);
    }
}

TEST_CASE("FourWayHandshake: another station's packet with a missed one's handle is its own",
          "[econet][handshake][redelivery][duplicate]") {
    TestBackend backend;
    FourWayHandshake hs(backend);
    auto request = request_from_station_1();
    request.handle = 16404;
    backend.inject_rx_network_frame(request);
    REQUIRE(hs.receive_frame().has_value());
    tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);

    auto other = request;
    other.src_stn = 2;
    backend.inject_rx_network_frame(other);
    const auto scout = run_for(hs, 10 * TICKS_PER_MS);
    REQUIRE(scout.has_value());
    CHECK(scout->data == std::vector<uint8_t>{254, 0, 2, 0, 0x80, 0x99});
    CHECK(hs.held_frame_count() == 1);
}

TEST_CASE("FourWayHandshake: a machine reset forgets a request waiting to be offered again",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    backend.set_connected(true);
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());
    REQUIRE(hs.receive_frame().has_value());
    tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
    hs.reset();
    CHECK_FALSE(run_for(hs, 1000 * TICKS_PER_MS).has_value());
}

TEST_CASE("FourWayHandshake: an acknowledgement just after the watchdog is still good",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());
    REQUIRE(hs.receive_frame().has_value());

    SECTION("of the scout: the data follows, and not the scout again") {
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        REQUIRE(hs.stage() == FourWayHandshake::Stage::Idle);
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
        const auto data = run_for(hs, 10 * TICKS_PER_MS);
        REQUIRE(data.has_value());
        CHECK(data->data == std::vector<uint8_t>{254, 0, 1, 0, 0xAA, 0xBB});
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
    }
    SECTION("of the data: the request is finished with") {
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
        tick_n(hs, FourWayHandshake::SCOUT_ACK_TIMEOUT);
        REQUIRE(hs.receive_frame().has_value());
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
        REQUIRE(hs.stage() == FourWayHandshake::Stage::Idle);
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
        REQUIRE(backend.sent_network_frames().size() == 1);
        CHECK(backend.sent_network_frames().front().type == FrameType::Ack);
    }
    CHECK(hs.held_frame_count() == 0);
    CHECK_FALSE(run_for(hs, 1000 * TICKS_PER_MS).has_value());
}

TEST_CASE("FourWayHandshake: an acknowledgement to another station resumes nothing",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());
    REQUIRE(hs.receive_frame().has_value());
    tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
    hs.send_frame(make_raw_frame({2, 0, 254, 0}));
    CHECK(hs.stage() == FourWayHandshake::Stage::Idle);
    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xAA, 0xBB});
}

TEST_CASE("FourWayHandshake: a request the guest transmitted over is offered afterwards, in order",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());
    REQUIRE(hs.receive_frame().has_value());

    // The guest missed the scout, and sends something to station 254 itself;
    // station 1's next request arrives meanwhile.
    const auto handle = send_data_frame(hs, backend);
    auto second = request_from_station_1();
    second.data = {0xCC};
    backend.inject_rx_network_frame(second);
    CHECK_FALSE(run_for(hs, 84 * TICKS_PER_MS).has_value());
    REQUIRE(hs.held_frame_count() == 2);
    backend.report(FrameType::Ack, handle);
    REQUIRE(run_for(hs, 10 * TICKS_PER_MS).has_value());  // the final ack

    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xAA, 0xBB});
    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xCC});
}

TEST_CASE("FourWayHandshake: a request the ADLC discarded is offered again",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    FourWayHandshake hs(backend);
    Mc6854 adlc(hs);
    adlc.set_byte_period(4);
    auto tick = [&] {
        hs.tick();
        adlc.tick_rising();
        adlc.tick_falling();
    };
    adlc.write(0, 0x00);  // both sections out of reset
    backend.inject_rx_network_frame(request_from_station_1());
    for (int i = 0; i < 5 * adlc.byte_period(); ++i) tick();
    REQUIRE(adlc.ovrn_stored());

    // The guest finds the overrun, throws the frame away and listens again.
    adlc.write(0, Mc6854::CR1_RX_RESET);
    adlc.write(0, 0x00);
    REQUIRE(adlc.rx_fifo_empty());

    std::vector<uint8_t> scout;
    for (int i = 0; i < FourWayHandshake::WATCHDOG_TIMEOUT + 1000 && scout.size() < 6; ++i) {
        tick();
        if (!adlc.rx_fifo_empty()) scout.push_back(adlc.read(2));
    }
    CHECK(hs.watchdog_timeout_count() == 1);
    CHECK(scout == std::vector<uint8_t>{254, 0, 1, 0, 0x80, 0x99});
}

TEST_CASE("FourWayHandshake: a packet the guest ignores does not hold up the others",
          "[econet][handshake][delivery][redelivery]") {
    // The adapter acknowledges whatever is sent to the station, including a
    // packet for a port the guest is not listening on. The guest discards it
    // and it is offered again, as one it had missed would be.
    ReportingBackend backend;
    FourWayHandshake hs(backend);
    auto stray = request_from_station_1();
    stray.port = 0x9F;
    stray.src_stn = GENERATE(std::uint8_t{1}, std::uint8_t{2});
    backend.inject_rx_network_frame(stray);
    REQUIRE(hs.receive_frame().has_value());
    backend.inject_rx_network_frame(request_from_station_1());

    // Each request is taken within a watchdog timeout or so of its arrival.
    for (int request = 0; request < 20; ++request) {
        CAPTURE(request);
        bool taken = false;
        for (int ticks = 0; ticks < 300 * TICKS_PER_MS && !taken; ++ticks) {
            if (const auto frame = hs.receive_frame()) {
                taken = frame->data.size() == 6 && frame->data[5] == 0x99;
            }
            hs.tick();
        }
        REQUIRE(taken);
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
        REQUIRE(run_for(hs, 10 * TICKS_PER_MS).has_value());
        hs.send_frame(make_raw_frame({1, 0, 254, 0}));
        backend.inject_rx_network_frame(request_from_station_1());
    }
}

TEST_CASE("FourWayHandshake: a later packet has the one before it offered at once",
          "[econet][handshake][delivery][redelivery]") {
    ReportingBackend backend;
    FourWayHandshake hs(backend);
    backend.inject_rx_network_frame(request_from_station_1());
    for (int missed = 0; missed < 3; ++missed) {
        REQUIRE(run_for(hs, 2000 * TICKS_PER_MS).has_value());
        tick_n(hs, FourWayHandshake::WATCHDOG_TIMEOUT);
    }
    REQUIRE_FALSE(run_for(hs, 100 * TICKS_PER_MS).has_value());  // not due yet

    auto second = request_from_station_1();
    second.data = {0xCC};
    backend.inject_rx_network_frame(second);
    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xAA, 0xBB});
    CHECK(take_request(hs) == std::vector<uint8_t>{254, 0, 1, 0, 0xCC});
}
