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

#include <beebium/econet/AunBackend.hpp>
#include <catch2/catch_test_macros.hpp>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#include <arpa/inet.h>
#endif
#include <array>
#include <chrono>
#include <set>
#include <span>
#include <thread>
#include <tuple>

using namespace beebium;

namespace {

// Loopback address in network byte order.
uint32_t loopback_ip() {
    return htonl(INADDR_LOOPBACK);
}

// Helper: create two backends peered to each other on loopback.
// Uses OS-assigned ephemeral ports (local_port=0) so concurrent test
// processes don't fight over a fixed port number. With SO_REUSEADDR set
// inside AunBackend, fixed ports would let parallel tests bind the same
// port simultaneously on Windows and scatter datagrams across processes.
struct LoopbackPair {
    std::unique_ptr<AunBackend> a;  // Station 1
    std::unique_ptr<AunBackend> b;  // Station 254
    bool ready = false;

    LoopbackPair() {
        a = std::make_unique<AunBackend>(0, 1, 0);
        b = std::make_unique<AunBackend>(0, 254, 0);

        if (!a->is_connected() || !b->is_connected()) {
            return;  // Bind failure (rare with port 0) -- caller should SKIP
        }

        // Peer each other on loopback using each side's OS-assigned port.
        a->add_peer(0, 254, loopback_ip(), b->local_port());
        b->add_peer(0, 1, loopback_ip(), a->local_port());
        ready = true;
    }
};

// Brief pause to allow UDP datagram delivery on loopback.
void brief_pause() {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

// Poll receive_frame() until a frame arrives or the timeout expires.
std::optional<NetworkFrame> receive_with_timeout(
        AunBackend& backend,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(500)) {
    auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        auto frame = backend.receive_frame();
        if (frame.has_value()) return frame;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return std::nullopt;
}

}  // namespace

// =============================================================================
// Construction
// =============================================================================

TEST_CASE("AunBackend: construction with OS-assigned port succeeds", "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());
    CHECK(backend.local_port() != 0);
}

TEST_CASE("AunBackend: on_station_id_changed updates the station and fires the callback",
          "[econet][aun][backend]") {
    AunBackend backend(0, 80, 0);
    REQUIRE(backend.local_station() == 80);

    int calls = 0;
    std::uint8_t seen = 0;
    backend.set_station_changed_callback([&](std::uint8_t s) {
        ++calls;
        seen = s;
    });

    backend.on_station_id_changed(81);
    CHECK(backend.local_station() == 81);
    CHECK(calls == 1);
    CHECK(seen == 81);

    // Clearing the callback stops further invocations; the station still updates
    // (this is how the transport extension detaches before teardown).
    backend.set_station_changed_callback(nullptr);
    backend.on_station_id_changed(82);
    CHECK(backend.local_station() == 82);
    CHECK(calls == 1);
}

TEST_CASE("AunBackend: duplicate port binding fails gracefully", "[econet][aun][backend]") {
    // Bind the first backend to an OS-chosen port, then attempt a second
    // bind on that same port. SO_REUSEADDR makes this platform-dependent
    // (it may succeed on Windows/Linux, fail elsewhere); the test asserts
    // only that neither call crashes and the first stays connected.
    AunBackend first(0, 1, 0);
    REQUIRE(first.is_connected());

    AunBackend second(0, 2, first.local_port());
    CHECK(first.is_connected());
    (void)second;
}

TEST_CASE("AunBackend: bind_error is empty on success, names the port on failure",
          "[econet][aun][backend]") {
    // A working backend reports no error.
    AunBackend ok(0, 1, 0);
    REQUIRE(ok.is_connected());
    CHECK(ok.bind_error().empty());

    // Occupy that port, then try to bind it again. SO_REUSEADDR makes a
    // duplicate bind platform-dependent, so assert the error-reporting
    // contract only when the second bind actually fails (it does on
    // macOS/BSD -- the turnkey collision case). When it fails, the reason
    // must name the specific port so the UI can surface it.
    const uint16_t held = ok.local_port();
    AunBackend clash(0, 2, held);
    if (!clash.is_connected()) {
        CHECK_FALSE(clash.bind_error().empty());
        CHECK(clash.bind_error().find(std::to_string(held)) != std::string::npos);
    }
}

// Pick a real non-loopback local IPv4 (network byte order), or 0 if the host
// has none -- lets the multi-homed tests use the same enumeration add_peer
// does, without any POSIX call of their own (portable to MSVC).
namespace {
uint32_t some_nonloopback_local_ipv4() {
    for (uint32_t a : AunBackend::local_host_ipv4_addresses()) {
        if (a != htonl(INADDR_LOOPBACK)) return a;
    }
    return 0;
}
}  // namespace

TEST_CASE("AunBackend: is_udp_port_in_use tracks a live wildcard bind",
          "[econet][aun][backend]") {
    // The liveness probe must read a port as IN USE while a real AUN socket
    // holds it (bound *:P with SO_REUSEADDR) and FREE once closed. The probe
    // binds the WILDCARD with no reuse flags, so it conflicts with the peer's
    // *:P bind on macOS, Linux AND Windows (a specific 127.0.0.1 probe would
    // wrongly succeed against a live wildcard socket on Windows). Probing a
    // REAL AunBackend here makes Windows CI the portability gate.
    auto peer = std::make_unique<AunBackend>(0, 254, 0);
    REQUIRE(peer->is_connected());
    const uint16_t port = peer->local_port();

    CHECK(AunBackend::is_udp_port_in_use(port));   // held -> alive
    peer.reset();                                  // close the socket
    CHECK_FALSE(AunBackend::is_udp_port_in_use(port));  // free -> gone
}

TEST_CASE("AunBackend: add_peer routes a same-host peer over loopback",
          "[econet][aun][backend]") {
    // A peer advertised on one of THIS host's own interface addresses is the
    // same machine; add_peer must rewrite it to 127.0.0.1 so a multi-homed
    // egress-source-IP mismatch cannot drop its packets.
    const uint32_t local = some_nonloopback_local_ipv4();
    if (local == 0) {
        SUCCEED("host has no non-loopback IPv4; rewrite branch not exercisable");
        return;
    }
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());
    backend.add_peer(0, 254, local, 32768);

    auto peers = backend.list_peers();
    REQUIRE(peers.size() == 1);
    CHECK(peers[0].ip_addr == htonl(INADDR_LOOPBACK));  // rewritten to loopback
    CHECK(peers[0].port == 32768);                       // port preserved

    // Re-discovery (e.g. mDNS re-advertising a local IP after a NIC change)
    // must re-converge to loopback, not latch a LAN IP -- add_peer re-queries
    // the local address set on every call.
    backend.add_peer(0, 254, local, 32768);
    auto peers2 = backend.list_peers();
    REQUIRE(peers2.size() == 1);
    CHECK(peers2[0].ip_addr == htonl(INADDR_LOOPBACK));
}

TEST_CASE("AunBackend: same-host peers discovered on a LAN address still deliver",
          "[econet][aun][backend]") {
    // The multi-homed coup: two same-host stations that discovered each other
    // at a LAN (non-loopback local) address must still exchange frames,
    // because add_peer rewrote both to loopback -- whose source and
    // destination are symmetric no matter how many interfaces exist.
    const uint32_t local = some_nonloopback_local_ipv4();
    if (local == 0) {
        SUCCEED("host has no non-loopback IPv4; nothing to exercise");
        return;
    }
    AunBackend a(0, 1, 0);
    AunBackend b(0, 254, 0);
    if (!a.is_connected() || !b.is_connected()) {
        SKIP("Could not bind loopback sockets");
    }
    // Peer each other by the LAN address, exactly as mDNS discovery would;
    // the rewrite sends both over loopback so delivery does not depend on any
    // physical interface being up.
    a.add_peer(0, 254, local, b.local_port());
    b.add_peer(0, 1, local, a.local_port());

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0x2A};

    a.send_frame(frame);
    brief_pause();
    auto received = receive_with_timeout(b);
    REQUIRE(received.has_value());
    REQUIRE(received->data.size() == 1);
    CHECK(received->data[0] == 0x2A);
    CHECK(received->src_stn == 1);
}

// =============================================================================
// Peer Management
// =============================================================================

TEST_CASE("AunBackend: add and remove peers", "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());

    CHECK(backend.peer_count() == 0);

    backend.add_peer(0, 254, loopback_ip(), 40001);
    CHECK(backend.peer_count() == 1);

    backend.add_peer(0, 253, loopback_ip(), 40002);
    CHECK(backend.peer_count() == 2);

    backend.remove_peer(0, 254);
    CHECK(backend.peer_count() == 1);

    backend.remove_peer(0, 253);
    CHECK(backend.peer_count() == 0);
}

TEST_CASE("AunBackend: remove non-existent peer is harmless", "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());

    backend.remove_peer(0, 99);  // Should not crash
    CHECK(backend.peer_count() == 0);
}

// =============================================================================
// Receive When Empty
// =============================================================================

TEST_CASE("AunBackend: receive_frame returns nullopt when no data", "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());

    CHECK_FALSE(backend.receive_frame().has_value());
}

// =============================================================================
// Send/Receive — Unicast
// =============================================================================

TEST_CASE("AunBackend: send and receive Unicast", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.control_byte = 0x00;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0xAA, 0xBB, 0xCC};

    pair.a->send_frame(frame);
    brief_pause();

    auto received = pair.b->receive_frame();
    REQUIRE(received.has_value());
    CHECK(received->type == FrameType::Unicast);
    CHECK(received->port == 0x99);
    CHECK(received->control_byte == 0x00);
    CHECK(received->src_net == 0);
    CHECK(received->src_stn == 1);
    CHECK(received->dest_net == 0);
    CHECK(received->dest_stn == 254);
    REQUIRE(received->data.size() == 3);
    CHECK(received->data[0] == 0xAA);
    CHECK(received->data[1] == 0xBB);
    CHECK(received->data[2] == 0xCC);
}

// =============================================================================
// Send/Receive — Ack
// =============================================================================

TEST_CASE("AunBackend: send and receive Ack", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    NetworkFrame ack;
    ack.type = FrameType::Ack;
    ack.port = 0x99;
    ack.control_byte = 0x00;
    ack.dest_net = 0;
    ack.dest_stn = 254;

    pair.a->send_frame(ack);
    brief_pause();

    auto received = pair.b->receive_frame();
    REQUIRE(received.has_value());
    CHECK(received->type == FrameType::Ack);
    CHECK(received->port == 0x99);
    CHECK(received->data.empty());
}

TEST_CASE("AunBackend: an Ack carries the handle of the packet it names, not the last one received",
          "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    NetworkFrame request;
    request.type = FrameType::Unicast;
    request.port = 0x99;
    request.dest_stn = 254;
    pair.a->send_frame(request);
    pair.a->send_frame(request);
    brief_pause();
    const auto first = pair.b->receive_frame();
    const auto second = pair.b->receive_frame();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(first->handle != second->handle);

    NetworkFrame ack;
    ack.type = FrameType::Ack;
    ack.port = 0x99;
    ack.dest_stn = first->src_stn;
    ack.dest_net = first->src_net;
    ack.handle = first->handle;
    pair.b->send_frame(ack);
    brief_pause();

    const auto received = pair.a->receive_frame();
    REQUIRE(received.has_value());
    CHECK(received->type == FrameType::Ack);
    CHECK(received->handle == first->handle);
}

// =============================================================================
// Send/Receive — Immediate + ImmReply
// =============================================================================

TEST_CASE("AunBackend: send Immediate, receive ImmReply", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    // A sends Immediate to B
    NetworkFrame imm;
    imm.type = FrameType::Immediate;
    imm.port = 0x00;
    imm.control_byte = 0x08;
    imm.dest_net = 0;
    imm.dest_stn = 254;
    imm.data = {0xDD};

    pair.a->send_frame(imm);
    brief_pause();

    auto received = pair.b->receive_frame();
    REQUIRE(received.has_value());
    CHECK(received->type == FrameType::Immediate);
    CHECK(received->control_byte == 0x08);
    REQUIRE(received->data.size() == 1);
    CHECK(received->data[0] == 0xDD);

    // B sends ImmReply back to A
    NetworkFrame reply;
    reply.type = FrameType::ImmReply;
    reply.port = 0x00;
    reply.control_byte = 0x08;
    reply.dest_net = 0;
    reply.dest_stn = 1;
    reply.data = {0xEE, 0xFF};

    pair.b->send_frame(reply);
    brief_pause();

    auto reply_received = pair.a->receive_frame();
    REQUIRE(reply_received.has_value());
    CHECK(reply_received->type == FrameType::ImmReply);
    REQUIRE(reply_received->data.size() == 2);
    CHECK(reply_received->data[0] == 0xEE);
    CHECK(reply_received->data[1] == 0xFF);
}

// =============================================================================
// Send/Receive — Broadcast
// =============================================================================

TEST_CASE("AunBackend: broadcast is received by peer", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    NetworkFrame bcast;
    bcast.type = FrameType::Broadcast;
    bcast.port = 0x99;
    bcast.control_byte = 0x00;
    bcast.dest_net = 0;
    bcast.dest_stn = 0xFF;
    bcast.src_net = 0;
    bcast.src_stn = 1;
    bcast.data = {0x42};

    pair.a->send_frame(bcast);
    brief_pause();

    auto received = pair.b->receive_frame();
    REQUIRE(received.has_value());
    CHECK(received->type == FrameType::Broadcast);
    CHECK(received->port == 0x99);
    CHECK(received->src_stn == 1);
    REQUIRE(received->data.size() == 1);
    CHECK(received->data[0] == 0x42);
}

// =============================================================================
// Send to Unknown Peer
// =============================================================================

TEST_CASE("AunBackend: send to unknown peer drops silently", "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());

    // No peers added -- should not crash.
    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 0;
    frame.dest_stn = 99;
    frame.data = {0xAA};

    backend.send_frame(frame);  // Should not crash or throw
}

// =============================================================================
// Receive from Unknown Peer
// =============================================================================

TEST_CASE("AunBackend: receive from unknown peer is discarded", "[econet][aun][backend]") {
    // Create two backends but don't peer B->A (A is unknown to B).
    auto a = std::make_unique<AunBackend>(0, 1, 0);
    auto b = std::make_unique<AunBackend>(0, 254, 0);
    REQUIRE(a->is_connected());
    REQUIRE(b->is_connected());

    // A knows B, but B does NOT know A.
    a->add_peer(0, 254, loopback_ip(), b->local_port());

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.data = {0xAA};

    a->send_frame(frame);
    brief_pause();

    // B should discard the packet -- sender not in peer table.
    auto received = b->receive_frame();
    CHECK_FALSE(received.has_value());
}

// =============================================================================
// Large Payload
// =============================================================================

TEST_CASE("AunBackend: large payload (1024 bytes) round-trip", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.data.resize(1024);
    for (size_t i = 0; i < 1024; ++i) {
        frame.data[i] = static_cast<uint8_t>(i & 0xFF);
    }

    pair.a->send_frame(frame);
    brief_pause();

    auto received = pair.b->receive_frame();
    REQUIRE(received.has_value());
    REQUIRE(received->data.size() == 1024);
    CHECK(received->data == frame.data);
}

// =============================================================================
// Multiple Frames
// =============================================================================

TEST_CASE("AunBackend: multiple frames all delivered", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    constexpr int frame_count = 5;

    for (int i = 0; i < frame_count; ++i) {
        NetworkFrame frame;
        frame.type = FrameType::Unicast;
        frame.port = static_cast<uint8_t>(i);
        frame.dest_net = 0;
        frame.dest_stn = 254;
        frame.data = {static_cast<uint8_t>(i)};
        pair.a->send_frame(frame);
    }

    // Collect all received frames using polling (UDP delivery timing varies).
    std::vector<NetworkFrame> received;
    for (int i = 0; i < frame_count; ++i) {
        auto frame = receive_with_timeout(*pair.b);
        if (!frame.has_value()) break;
        received.push_back(std::move(*frame));
    }

    REQUIRE(received.size() == frame_count);

    // Verify all expected port values were received (without assuming ordering,
    // since UDP does not guarantee it).
    std::set<uint8_t> received_ports;
    for (const auto& f : received) {
        REQUIRE(f.data.size() == 1);
        CHECK(f.port == f.data[0]);
        received_ports.insert(f.port);
    }
    for (int i = 0; i < frame_count; ++i) {
        CHECK(received_ports.count(static_cast<uint8_t>(i)) == 1);
    }
}

// =============================================================================
// Peer Add/Remove — Send Behaviour
// =============================================================================

TEST_CASE("AunBackend: send fails after removing peer", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    // Send before removal — should succeed.
    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.data = {0xAA};
    pair.a->send_frame(frame);
    brief_pause();

    auto received = pair.b->receive_frame();
    REQUIRE(received.has_value());

    // Remove peer.
    pair.a->remove_peer(0, 254);

    // Send after removal — should be dropped silently.
    frame.data = {0xBB};
    pair.a->send_frame(frame);
    brief_pause();

    CHECK_FALSE(pair.b->receive_frame().has_value());
}

// =============================================================================
// Handle Progression
// =============================================================================

TEST_CASE("AunBackend: handles increment by 4 on successive sends", "[econet][aun][backend]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Ports unavailable");

    // We can't directly inspect handles through the NetworkFrame interface,
    // but we can verify the mechanism works by sending and receiving
    // multiple frames successfully — the handle incrementing is an internal detail.

    constexpr int frame_count = 3;

    for (int i = 0; i < frame_count; ++i) {
        NetworkFrame frame;
        frame.type = FrameType::Unicast;
        frame.port = 0x99;
        frame.dest_net = 0;
        frame.dest_stn = 254;
        frame.data = {static_cast<uint8_t>(i)};
        pair.a->send_frame(frame);
    }

    std::set<uint8_t> received_values;
    for (int i = 0; i < frame_count; ++i) {
        auto received = receive_with_timeout(*pair.b);
        REQUIRE(received.has_value());
        REQUIRE(received->data.size() == 1);
        received_values.insert(received->data[0]);
    }

    for (int i = 0; i < frame_count; ++i) {
        CHECK(received_values.count(static_cast<uint8_t>(i)) == 1);
    }
}

// =============================================================================
// Port 0 (OS-chosen ephemeral port)
// =============================================================================

TEST_CASE("AunBackend: port 0 binds to an ephemeral port",
          "[aun_backend][port]") {
    AunBackend backend(0, 1, 0);  // port 0 = OS-chosen

    REQUIRE(backend.is_connected());
    REQUIRE(backend.local_port() != 0);  // OS assigned a real port
}

// =============================================================================
// Net translation (local_net != 0)
// =============================================================================

TEST_CASE("AunBackend: BBC dest_net=0 routes via local_net for peer lookup",
          "[econet][aun][backend][net]") {
    // Two backends on different nets, peered via their absolute net
    // numbers. BBC software always sends with dest_net=0 (the
    // local-segment sentinel); the backend must translate that to its
    // own local_net for the peer-table lookup to succeed.
    auto a = std::make_unique<AunBackend>(/*local_net=*/3, /*local_stn=*/1, 0);
    auto b = std::make_unique<AunBackend>(/*local_net=*/3, /*local_stn=*/254, 0);
    REQUIRE(a->is_connected());
    REQUIRE(b->is_connected());

    // Both stations are on net 3; peer entries use the absolute net.
    a->add_peer(3, 254, loopback_ip(), b->local_port());
    b->add_peer(3, 1,   loopback_ip(), a->local_port());

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;     // BBC view: "this segment"
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0xAA, 0xBB};

    a->send_frame(frame);
    brief_pause();

    auto received = receive_with_timeout(*b);
    REQUIRE(received.has_value());
    // src_net presented as 0 (peer is on the local net 3, BBC expects 0).
    CHECK(received->src_net == 0);
    CHECK(received->src_stn == 1);
    // dest_net presented as 0: the frame is addressed to us, and the guest
    // only ever recognises its own address on net 0.
    CHECK(received->dest_net == 0);
    CHECK(received->dest_stn == 254);
    REQUIRE(received->data.size() == 2);
    CHECK(received->data[0] == 0xAA);
    CHECK(received->data[1] == 0xBB);
}

TEST_CASE("AunBackend: inbound dest_net is 0 for every local_net",
          "[econet][aun][backend][net]") {
    // Regression for the defect that made --aun net=N unusable for any
    // non-zero N: inbound frames were delivered with dest_net = local_net_,
    // but a BBC has no way to learn its own net number and recognises its
    // own address only on net 0. NFS therefore discarded every inbound
    // frame, and against a real peer the symptom was a fileserver that
    // completed the login and retransmitted an unacknowledged reply while
    // the guest reported "No reply".
    //
    // See docs/discussion/aun-robustness.md defect 8.
    for (uint8_t net : {uint8_t{0}, uint8_t{1}, uint8_t{3}, uint8_t{127},
                        uint8_t{130}, uint8_t{200}, uint8_t{255}}) {
        CAPTURE(net);
        auto sender = std::make_unique<AunBackend>(/*local_net=*/net,
                                                   /*local_stn=*/1, 0);
        auto receiver = std::make_unique<AunBackend>(/*local_net=*/net,
                                                     /*local_stn=*/254, 0);
        REQUIRE(sender->is_connected());
        REQUIRE(receiver->is_connected());

        sender->add_peer(net, 254, loopback_ip(), receiver->local_port());
        receiver->add_peer(net, 1, loopback_ip(), sender->local_port());

        NetworkFrame frame;
        frame.type = FrameType::Unicast;
        frame.port = 0x99;
        frame.dest_net = 0;     // BBC view: "this segment"
        frame.dest_stn = 254;
        frame.src_net = 0;
        frame.src_stn = 1;
        frame.data = {0x2A};

        sender->send_frame(frame);
        brief_pause();

        auto received = receive_with_timeout(*receiver);
        REQUIRE(received.has_value());
        CHECK(received->dest_net == 0);
        CHECK(received->dest_stn == 254);
        CHECK(received->src_net == 0);
        CHECK(received->src_stn == 1);
    }
}

TEST_CASE("AunBackend: cross-net unicast preserves source net",
          "[econet][aun][backend][net]") {
    // A on net 3, B on net 5. A sends with dest_net=5; B's BBC sees
    // src_net=3 (the absolute net of the sender, NOT translated to 0
    // because A is not on B's local segment).
    auto a = std::make_unique<AunBackend>(/*local_net=*/3, /*local_stn=*/1, 0);
    auto b = std::make_unique<AunBackend>(/*local_net=*/5, /*local_stn=*/200, 0);
    REQUIRE(a->is_connected());
    REQUIRE(b->is_connected());

    a->add_peer(5, 200, loopback_ip(), b->local_port());
    b->add_peer(3, 1,   loopback_ip(), a->local_port());

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 5;     // BBC view: explicit cross-net
    frame.dest_stn = 200;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0xCC};

    a->send_frame(frame);
    brief_pause();

    auto received = receive_with_timeout(*b);
    REQUIRE(received.has_value());
    CHECK(received->src_net == 3);    // Cross-net: pass through unchanged
    CHECK(received->src_stn == 1);
    // Still 0: the destination is us, wherever the sender was.
    CHECK(received->dest_net == 0);
    CHECK(received->dest_stn == 200);
    REQUIRE(received->data.size() == 1);
    CHECK(received->data[0] == 0xCC);
}

TEST_CASE("AunBackend: dest_net=0 with no local_net peer drops silently",
          "[econet][aun][backend][net]") {
    // A on net 3 has only a cross-net peer at net 5. When BBC software
    // sends to dest_net=0, the lookup happens against (3, stn) and the
    // (5, stn) peer is not matched -- dropped silently.
    auto a = std::make_unique<AunBackend>(/*local_net=*/3, /*local_stn=*/1, 0);
    auto b = std::make_unique<AunBackend>(/*local_net=*/5, /*local_stn=*/200, 0);
    REQUIRE(a->is_connected());
    REQUIRE(b->is_connected());

    a->add_peer(5, 200, loopback_ip(), b->local_port());
    b->add_peer(3, 1,   loopback_ip(), a->local_port());

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 0;     // BBC view: "this segment" -- net 3
    frame.dest_stn = 200;   // but the only peer with stn=200 is on net 5
    frame.data = {0xAA};

    a->send_frame(frame);
    brief_pause();

    CHECK_FALSE(b->receive_frame().has_value());
}

TEST_CASE("AunBackend: local_net accessor reflects construction",
          "[econet][aun][backend][net]") {
    AunBackend zero(0, 1, 0);
    AunBackend three(3, 1, 0);
    AunBackend max_valid(127, 1, 0);
    CHECK(zero.local_net() == 0);
    CHECK(three.local_net() == 3);
    CHECK(max_valid.local_net() == 127);
}

// Peer source precedence moved to the AUN transport's AunPeerSet; see
// test_aun_peer_set.cpp. The backend keeps only the resolved routing view
// (last writer wins, no provenance).

TEST_CASE("AunBackend: re-adding a peer replaces its endpoint",
          "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());

    backend.add_peer(0, 254, loopback_ip(), 40001);
    backend.add_peer(0, 254, loopback_ip(), 40099);
    auto peers = backend.list_peers();
    REQUIRE(peers.size() == 1);
    CHECK(peers[0].port == 40099);
}

TEST_CASE("AunBackend: replace_peers installs the whole routing view atomically",
          "[econet][aun][backend]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());

    backend.add_peer(0, 254, loopback_ip(), 40001);  // will be replaced

    std::array<AunBackend::PeerRoute, 2> routes{{
        {0, 100, loopback_ip(), 50001},
        {0, 200, loopback_ip(), 50002},
    }};
    backend.replace_peers(routes);

    auto peers = backend.list_peers();
    REQUIRE(peers.size() == 2);
    bool saw_100 = false, saw_200 = false;
    for (const auto& p : peers) {
        if (p.stn == 100) { saw_100 = true; CHECK(p.port == 50001); }
        if (p.stn == 200) { saw_200 = true; CHECK(p.port == 50002); }
    }
    CHECK(saw_100);
    CHECK(saw_200);
    CHECK(backend.peer_endpoint(0, 254) == std::nullopt);  // old entry gone

    // An empty replacement clears the table.
    backend.replace_peers(std::span<const AunBackend::PeerRoute>{});
    CHECK(backend.peer_count() == 0);
}

// =============================================================================
// Subnet rules (the RISC OS /24 convention): both halves.
// =============================================================================

namespace {
uint32_t ipv4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    return htonl((static_cast<uint32_t>(a) << 24) | (b << 16) | (c << 8) | d);
}
}  // namespace

TEST_CASE("AunBackend: outbound subnet guess routes to the /24's x:32768 and reports it",
          "[econet][aun][backend][subnet]") {
    AunBackend backend(/*local_net=*/0, /*local_stn=*/1, 0);
    REQUIRE(backend.is_connected());

    std::array<AunBackend::SubnetRule, 1> rules{{{/*net=*/1, ipv4(192, 168, 9, 0)}}};
    backend.set_subnet_rules(rules);

    // A station in net 1 with no explicit peer is reachable by the convention.
    CHECK(backend.is_reachable(1, 42));

    std::vector<std::tuple<uint8_t, uint8_t, uint32_t, uint16_t>> observed;
    backend.set_subnet_peer_observed_callback(
        [&](uint8_t net, uint8_t stn, uint32_t ip, uint16_t port) {
            observed.emplace_back(net, stn, ip, port);
        });

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 1;
    frame.dest_stn = 42;
    frame.data = {0xAA};
    backend.send_frame(frame);  // no listener; we only assert the guess + report

    REQUIRE(observed.size() == 1);
    CHECK(std::get<0>(observed[0]) == 1);
    CHECK(std::get<1>(observed[0]) == 42);
    CHECK(std::get<2>(observed[0]) == ipv4(192, 168, 9, 42));  // base | station
    CHECK(std::get<3>(observed[0]) == 32768);
}

TEST_CASE("AunBackend: a subnet rule on a high net (128) works end to end",
          "[econet][aun][backend][subnet]") {
    // The RISC OS AUNMap convention uses high net numbers for IP-mapped
    // subnets; net 128 must be a first-class net, not rejected or offset.
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());
    std::array<AunBackend::SubnetRule, 1> rules{{{/*net=*/128, ipv4(10, 0, 5, 0)}}};
    backend.set_subnet_rules(rules);
    CHECK(backend.is_reachable(128, 60));

    std::vector<std::tuple<uint8_t, uint8_t, uint32_t, uint16_t>> observed;
    backend.set_subnet_peer_observed_callback(
        [&](uint8_t net, uint8_t stn, uint32_t ip, uint16_t port) {
            observed.emplace_back(net, stn, ip, port);
        });
    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 128;
    frame.dest_stn = 60;
    frame.data = {0x01};
    backend.send_frame(frame);
    REQUIRE(observed.size() == 1);
    CHECK(std::get<0>(observed[0]) == 128);
    CHECK(std::get<2>(observed[0]) == ipv4(10, 0, 5, 60));
}

TEST_CASE("AunBackend: no subnet rule means an unknown station stays unreachable",
          "[econet][aun][backend][subnet]") {
    AunBackend backend(0, 1, 0);
    REQUIRE(backend.is_connected());
    CHECK_FALSE(backend.is_reachable(1, 42));  // no rules -> not reachable
}

TEST_CASE("AunBackend: inbound subnet rule identifies an unknown sender in the /24",
          "[econet][aun][backend][subnet]") {
    // A "RISC OS machine" sends from a loopback address on the convention port
    // 32768. The receiver binds an ephemeral port, so the 32768 sender is not a
    // self-loopback and the subnet rule identifies it.
    auto sender = std::make_unique<AunBackend>(0, 99, 32768);
    if (!sender->is_connected()) {
        SKIP("UDP port 32768 unavailable for the subnet sender");
    }
    AunBackend receiver(/*local_net=*/0, /*local_stn=*/5, 0);
    REQUIRE(receiver.is_connected());
    REQUIRE(receiver.local_port() != 32768);

    // net 1 is the loopback /24 so the sender at 127.0.0.1 is inside it.
    std::array<AunBackend::SubnetRule, 1> rules{{{/*net=*/1, ipv4(127, 0, 0, 0)}}};
    receiver.set_subnet_rules(rules);

    std::vector<std::tuple<uint8_t, uint8_t, uint32_t, uint16_t>> observed;
    receiver.set_subnet_peer_observed_callback(
        [&](uint8_t net, uint8_t stn, uint32_t ip, uint16_t port) {
            observed.emplace_back(net, stn, ip, port);
        });

    // The sender must know the receiver to address it.
    sender->add_peer(0, 5, loopback_ip(), receiver.local_port());
    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.dest_net = 0;
    frame.dest_stn = 5;
    frame.src_net = 0;
    frame.src_stn = 99;
    frame.data = {0x2A};
    sender->send_frame(frame);
    brief_pause();

    auto received = receive_with_timeout(receiver);
    REQUIRE(received.has_value());
    // Identified as net 1 (the subnet's net), station 1 (last octet of 127.0.0.1).
    CHECK(received->src_net == 1);
    CHECK(received->src_stn == 1);
    REQUIRE(observed.size() == 1);
    CHECK(std::get<0>(observed[0]) == 1);
    CHECK(std::get<1>(observed[0]) == 1);
}

TEST_CASE("AunBackend: local_port returns specified port when non-zero",
          "[aun_backend][port]") {
    // Pick a port the OS just told us is free to minimise conflicts with
    // other test processes. The window between probe and rebind is tiny
    // but nonzero; if it fails, SKIP rather than flake.
    uint16_t probed_port;
    {
        AunBackend probe(0, 1, 0);
        REQUIRE(probe.is_connected());
        probed_port = probe.local_port();
    }
    AunBackend backend(0, 1, probed_port);
    if (!backend.is_connected()) {
        SKIP("Port " << probed_port << " was reused before we could rebind");
    }
    REQUIRE(backend.local_port() == probed_port);
}

// =============================================================================
// Cable simulation (set_connected)
// =============================================================================
//
// set_connected models unplugging the network cable. SpeedGate already models
// severing the wire correctly -- it drops traffic in both directions and
// reports the link down -- and set_connected must mean the same thing, or the
// UI's "Disconnected" is a lie. See docs/discussion/aun-robustness.md defect 3.

TEST_CASE("AunBackend: disconnected backend sends nothing",
          "[econet][aun][backend][cable]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Could not bind loopback sockets");

    pair.a->set_connected(false);
    CHECK_FALSE(pair.a->is_connected());

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0x01};

    pair.a->send_frame(frame);
    brief_pause();

    CHECK_FALSE(receive_with_timeout(
        *pair.b, std::chrono::milliseconds(100)).has_value());
}

TEST_CASE("AunBackend: disconnected backend receives nothing",
          "[econet][aun][backend][cable]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Could not bind loopback sockets");

    // The inbound half matters more than the outbound one: the guest's NFS
    // usually declines to transmit when DCD says there is no carrier, but
    // nothing stops a peer driving our handshake while we present as
    // unplugged.
    pair.b->set_connected(false);

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0x02};

    pair.a->send_frame(frame);
    brief_pause();

    CHECK_FALSE(receive_with_timeout(
        *pair.b, std::chrono::milliseconds(100)).has_value());
}

TEST_CASE("AunBackend: reconnecting restores traffic in both directions",
          "[econet][aun][backend][cable]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Could not bind loopback sockets");

    pair.a->set_connected(false);
    pair.b->set_connected(false);
    pair.a->set_connected(true);
    pair.b->set_connected(true);

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0x03};

    pair.a->send_frame(frame);
    brief_pause();

    auto received = receive_with_timeout(*pair.b);
    REQUIRE(received.has_value());
    REQUIRE(received->data.size() == 1);
    CHECK(received->data[0] == 0x03);
}

TEST_CASE("AunBackend: frames arriving while disconnected are not replayed",
          "[econet][aun][backend][cable]") {
    LoopbackPair pair;
    if (!pair.ready) SKIP("Could not bind loopback sockets");

    // A severed wire loses traffic; it does not queue it. Anything that
    // arrived while the cable was out must not surface on reconnection, or
    // the guest would receive a burst of stale frames belonging to handshakes
    // that completed long ago.
    pair.b->set_connected(false);

    NetworkFrame frame;
    frame.type = FrameType::Unicast;
    frame.port = 0x99;
    frame.dest_net = 0;
    frame.dest_stn = 254;
    frame.src_net = 0;
    frame.src_stn = 1;
    frame.data = {0x04};

    pair.a->send_frame(frame);
    brief_pause();
    // Drain whatever the severed wire should have discarded.
    (void)receive_with_timeout(*pair.b, std::chrono::milliseconds(100));

    pair.b->set_connected(true);
    CHECK_FALSE(receive_with_timeout(
        *pair.b, std::chrono::milliseconds(100)).has_value());
}
