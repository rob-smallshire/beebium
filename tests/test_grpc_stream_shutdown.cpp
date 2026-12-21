// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

// A stream lasts as long as its client wants it, so the server cancels the
// calls still open a moment into its shutdown; each handler must see that and
// return, even when it is waiting for activity that never comes (#354). Each
// of the core server's streams is opened, left idle, and the server stopped.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include "beebium/Machines.hpp"
#include "beebium/service/Server.hpp"

#include "audio.grpc.pb.h"
#include "cassette.grpc.pb.h"
#include "debugger.grpc.pb.h"
#include "disc.grpc.pb.h"
#include "econet.grpc.pb.h"
#include "indicator.grpc.pb.h"
#include "keyboard.grpc.pb.h"
#include "serial.grpc.pb.h"
#include "sideways.grpc.pb.h"
#include "system.grpc.pb.h"
#include "video.grpc.pb.h"
#include <grpcpp/grpcpp.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Channel = std::shared_ptr<grpc::Channel>;

// Read a stream to its end on a thread of its own.
template <typename Service, typename Request, typename Response>
std::function<void(Channel, grpc::ClientContext&)> stream_of(
    std::unique_ptr<grpc::ClientReader<Response>> (Service::Stub::*open)(grpc::ClientContext*,
                                                                         const Request&)) {
    return [open](Channel channel, grpc::ClientContext& ctx) {
        auto stub = Service::NewStub(channel);
        auto reader = ((*stub).*open)(&ctx, Request{});
        Response response;
        while (reader->Read(&response)) {
        }
        reader->Finish();
    };
}

struct Stream {
    std::string name;
    std::function<void(Channel, grpc::ClientContext&)> read_to_end;
};

std::vector<Stream> core_streams() {
    using namespace beebium;
    return {
        {"VideoService.SubscribeFrames",
         stream_of<VideoService>(&VideoService::Stub::SubscribeFrames)},
        {"AudioService.SubscribeAudio",
         stream_of<AudioService>(&AudioService::Stub::SubscribeAudio)},
        {"KeyboardService.WatchTypingStatus",
         stream_of<KeyboardService>(&KeyboardService::Stub::WatchTypingStatus)},
        {"DebuggerControl.WatchExecutionState",
         stream_of<DebuggerControl>(&DebuggerControl::Stub::WatchExecutionState)},
        {"DiscService.SubscribeDiscEvents",
         stream_of<DiscService>(&DiscService::Stub::SubscribeDiscEvents)},
        {"CassetteService.SubscribeDeckStatus",
         stream_of<CassetteService>(&CassetteService::Stub::SubscribeDeckStatus)},
        {"IndicatorService.Subscribe",
         stream_of<IndicatorService>(&IndicatorService::Stub::Subscribe)},
        {"SystemService.WatchServerStatus",
         stream_of<SystemService>(&SystemService::Stub::WatchServerStatus)},
        {"SystemService.WatchPacingStats",
         stream_of<SystemService>(&SystemService::Stub::WatchPacingStats)},
        {"SidewaysService.SubscribeEvents",
         stream_of<SidewaysService>(&SidewaysService::Stub::SubscribeEvents)},
        {"EconetService.SubscribeEconetEvents",
         stream_of<EconetService>(&EconetService::Stub::SubscribeEconetEvents)},
        {"EconetService.WatchEconetStatus",
         stream_of<EconetService>(&EconetService::Stub::WatchEconetStatus)},
        {"SerialService.WatchSerialStatus",
         stream_of<SerialService>(&SerialService::Stub::WatchSerialStatus)},
    };
}

}  // namespace

TEST_CASE("An idle stream does not hold up the server's shutdown", "[grpc][lifecycle]") {
    const auto streams = core_streams();
    const auto index = GENERATE_COPY(Catch::Generators::range(std::size_t{0}, streams.size()));
    const auto& stream = streams[index];
    INFO(stream.name);

    beebium::ModelB machine;
    machine.reset();
    beebium::service::Server<beebium::ModelB> server(machine, "127.0.0.1", 0);
    server.start({}, {});
    auto channel = grpc::CreateChannel("127.0.0.1:" + std::to_string(server.port()),
                                       grpc::InsecureChannelCredentials());

    grpc::ClientContext ctx;
    std::atomic<bool> ended{false};
    std::thread client([&] {
        stream.read_to_end(channel, ctx);
        ended = true;
    });
    // Let the call open and its handler settle into waiting.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    const auto start = std::chrono::steady_clock::now();
    server.stop();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (!ended) ctx.TryCancel();
    client.join();

    CHECK(elapsed < std::chrono::seconds(2));
}
