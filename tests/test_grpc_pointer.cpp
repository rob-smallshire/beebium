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

// PointerService (#211): its mapping from the host pointer's events to a
// pointing device's motion, its refusals and its status stream. The device is
// the AMX Mouse, with no machine ticking it, so what it is asked for stays owed.

#include "AmxMouseExtension.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <beebium/extension/ExtensionContext.hpp>
#include <beebium/extension/UserPort.hpp>
#include <beebium/UserViaPeripheral.hpp>
#include <beebium/service/PointerService.hpp>

#include "test_temp_paths.hpp"

#include <grpcpp/grpcpp.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace beebium;
using Catch::Approx;

namespace {

// MODE 4 as the renderer reports it.
FrameMetadata mode_4() {
    FrameMetadata frame;
    frame.width = 320;
    frame.height = 256;
    frame.regions = {{0, 256, 320, 8, false}};
    return frame;
}

class Served {
public:
    explicit Served(bool attach = true) {
        if (attach) {
            ExtensionContext context(nullptr, &port_);
            context.set_pointing_device_registry(&registry_);
            ExtensionManifest manifest;
            manifest.name = "amx-mouse";
            mouse.set_manifest(manifest);
            mouse.set_config_value("id", "amx-mouse");
            mouse.init(context);
        }
        grpc::ServerBuilder builder;
        int port = 0;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        builder.RegisterService(&service_);
        server_ = builder.BuildAndStart();
        stub = PointerService::NewStub(grpc::CreateChannel("127.0.0.1:" + std::to_string(port),
                                                           grpc::InsecureChannelCredentials()));
        pointer_id = std::string(mouse.device_id());
    }
    ~Served() {
        server_->Shutdown();
        mouse.shutdown();
    }

    PointerEvent event() {
        PointerEvent e;
        e.set_pointer_id(pointer_id);
        e.set_sequence(++sequence_);
        return e;
    }
    PointerEvent at(float x, float y) {
        auto e = event();
        e.mutable_position()->set_x(x);
        e.mutable_position()->set_y(y);
        return e;
    }
    PointerEvent moved(float dx, float dy, float width = 640, float height = 512) {
        auto e = event();
        e.mutable_motion()->set_dx_points(dx);
        e.mutable_motion()->set_dy_points(dy);
        e.mutable_motion()->set_view_width_points(width);
        e.mutable_motion()->set_view_height_points(height);
        return e;
    }

    // Send `events` as one stream.
    grpc::Status send(const std::vector<PointerEvent>& events) {
        grpc::ClientContext context;
        auto writer = stub->StreamPointer(&context, &response);
        for (const auto& e : events) {
            if (!writer->Write(e)) break;
        }
        writer->WritesDone();
        return writer->Finish();
    }

    bool trace_to(const std::string& filepath) { return service_.trace_to(filepath); }
    void frame(const GuestRam& ram, uint64_t cycle) { service_.frame(ram, cycle); }

    AmxMouseExtension mouse;
    std::unique_ptr<PointerService::Stub> stub;
    std::string pointer_id;
    StreamPointerResponse response;

private:
    UserViaPeripheral peripheral_;
    UserPort port_{peripheral_};
    PointingDeviceRegistry registry_;
    service::PointerServiceImpl service_{registry_, mode_4};
    std::unique_ptr<grpc::Server> server_;
    uint64_t sequence_ = 0;
};

void hold(PointerEvent& event, const char* id, bool pressed) {
    auto* button = event.add_buttons();
    button->set_id(id);
    button->set_pressed(pressed);
}

}  // namespace

TEST_CASE("Frame pixels map onto the graphics space and back", "[pointer]") {
    const auto frame = mode_4();
    const auto top_left = to_graphics(frame, {0, 0});
    CHECK(top_left.x == Approx(0));
    CHECK(top_left.y == Approx(1023));
    const auto middle = to_graphics(frame, {160, 128});
    CHECK(middle.x == Approx(640));
    CHECK(middle.y == Approx(511));
    const auto back = to_frame(frame, middle);
    CHECK(back.x == Approx(160));
    CHECK(back.y == Approx(128));

    // Off the displayed area is its edge.
    const auto off = to_graphics(frame, {-50, 5000});
    CHECK(off.x == Approx(0));
    CHECK(off.y == Approx(3));
    CHECK(to_graphics(frame, {5000, -1}).x == Approx(1279));
    CHECK(to_graphics(frame, {5000, -1}).y == Approx(1023));
}

TEST_CASE("Each band of a split screen is as wide as the picture", "[pointer]") {
    FrameMetadata frame = mode_4();
    frame.regions = {{0, 192, 320, 8, false}, {192, 256, 160, 8, false}};
    CHECK(to_graphics(frame, {160, 100}).x == Approx(640));
    CHECK(to_graphics(frame, {80, 200}).x == Approx(640));
    CHECK(to_frame(frame, to_graphics(frame, {80, 200})).x == Approx(80));
}

TEST_CASE("ListPointers names the device and its buttons", "[pointer][grpc]") {
    Served served;
    grpc::ClientContext context;
    ListPointersResponse response;
    REQUIRE(served.stub->ListPointers(&context, {}, &response).ok());
    REQUIRE(response.pointers_size() == 1);
    CHECK(response.pointers(0).pointer_id() == "amx-mouse");
    CHECK(response.pointers(0).display_name() == "AMX Mouse");
    REQUIRE(response.pointers(0).buttons_size() == 3);
    CHECK(response.pointers(0).buttons(0).id() == "execute");
    CHECK(response.pointers(0).buttons(0).display_name() == "Execute");
}

TEST_CASE("ListPointers is empty with nothing attached", "[pointer][grpc]") {
    Served served(false);
    grpc::ClientContext context;
    ListPointersResponse response;
    REQUIRE(served.stub->ListPointers(&context, {}, &response).ok());
    CHECK(response.pointers_size() == 0);
}

TEST_CASE("A position moves the guest from the one before", "[pointer][grpc]") {
    Served served;
    // The pointers are taken to coincide at the first, so it asks for nothing.
    REQUIRE(served.send({served.at(100, 100)}).ok());
    CHECK(served.mouse.owed().x == 0);
    CHECK(served.mouse.owed().y == 0);

    // One MODE 4 pixel is four units, so one count; y is down on the frame.
    REQUIRE(served.send({served.at(100, 100), served.at(110, 96)}).ok());
    CHECK(served.response.events() == 2);
    CHECK(served.mouse.owed().x == 10);
    CHECK(served.mouse.owed().y == 4);
}

TEST_CASE("Motion beyond what the mouse passes in two frames is dropped", "[pointer][grpc]") {
    // The AMX mouse passes 488 counts a second: 19 in two frames.
    Served served;
    REQUIRE(served.send({served.at(100, 100), served.at(150, 80)}).ok());
    CHECK(served.mouse.owed().x == 19);
    CHECK(served.mouse.owed().y == 19);
}

TEST_CASE("Fractions of a count are carried between positions", "[pointer][grpc]") {
    Served served;
    std::vector<PointerEvent> events;
    for (int i = 0; i <= 40; ++i) events.push_back(served.at(100.0f + 0.25f * i, 100));
    REQUIRE(served.send(events).ok());
    CHECK(served.mouse.owed().x == 10);
}

TEST_CASE("After leaving the display the next position is a new arrival", "[pointer][grpc]") {
    Served served;
    auto left = served.event();
    left.set_left_display(true);
    REQUIRE(served.send({served.at(100, 100), left, served.at(200, 50), served.at(210, 50)}).ok());
    CHECK(served.mouse.owed().x == 10);
    CHECK(served.mouse.owed().y == 0);
}

TEST_CASE("A motion is a fraction of the view it was made over", "[pointer][grpc]") {
    Served served;
    // A twentieth of the view to the right and a thirty-second down.
    REQUIRE(served.send({served.moved(32, 16)}).ok());
    CHECK(served.mouse.owed().x == 16);
    CHECK(served.mouse.owed().y == -8);

    // Half a count at a time.
    const std::vector<PointerEvent> halves(4, served.moved(1, 0, 640, 512));
    REQUIRE(served.send(halves).ok());
    CHECK(served.mouse.owed().x == 18);
}

TEST_CASE("The buttons are held while the stream lasts", "[pointer][grpc]") {
    Served served;
    grpc::ClientContext context;
    StreamPointerResponse response;
    auto writer = served.stub->StreamPointer(&context, &response);
    auto event = served.event();
    hold(event, "execute", true);
    hold(event, "cancel", true);
    REQUIRE(writer->Write(event));
    const auto buttons = [&] { return served.mouse.update_port_b(0, 0) & 0xE0; };
    for (int i = 0; i < 500 && buttons() != 0x40; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(buttons() == 0x40);

    SECTION("a stream that finishes releases them") {
        writer->WritesDone();
        REQUIRE(writer->Finish().ok());
        CHECK(buttons() == 0xE0);
    }
    SECTION("a stream that is cut off releases them") {
        context.TryCancel();
        CHECK_FALSE(writer->Finish().ok());
        for (int i = 0; i < 500 && buttons() != 0xE0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK(buttons() == 0xE0);
    }
}

TEST_CASE("A bad event ends the stream and nothing of it is applied", "[pointer][grpc]") {
    Served served;
    grpc::Status status;
    SECTION("an unknown pointer") {
        auto event = served.at(150, 100);
        event.set_pointer_id("trackball");
        status = served.send({served.at(100, 100), event, served.at(200, 100)});
        CHECK(status.error_code() == grpc::StatusCode::NOT_FOUND);
        CHECK(status.error_message() == "There is no pointing device named trackball.");
    }
    SECTION("an unknown button") {
        auto event = served.at(150, 100);
        hold(event, "execute", true);
        hold(event, "left", true);
        status = served.send({served.at(100, 100), event, served.at(200, 100)});
        CHECK(status.error_code() == grpc::StatusCode::INVALID_ARGUMENT);
        CHECK(status.error_message() ==
              "The pointing device amx-mouse has no button named left.");
    }
    SECTION("a motion over a view of no size") {
        status = served.send({served.moved(10, 10, 0, 0), served.moved(10, 10)});
        CHECK(status.error_code() == grpc::StatusCode::INVALID_ARGUMENT);
    }
    SECTION("a position that is not a number") {
        status = served.send({served.at(std::numeric_limits<float>::quiet_NaN(), 0)});
        CHECK(status.error_code() == grpc::StatusCode::INVALID_ARGUMENT);
    }
    CHECK(served.mouse.owed().x == 0);
    CHECK(served.mouse.owed().y == 0);
    CHECK((served.mouse.update_port_b(0, 0) & 0xE0) == 0xE0);
}

TEST_CASE("WatchPointerStatus reports on subscribing and on change", "[pointer][grpc]") {
    Served served;
    grpc::ClientContext context;
    WatchPointerStatusRequest request;
    request.set_pointer_id(served.pointer_id);
    auto reader = served.stub->WatchPointerStatus(&context, request);

    PointerStatus status;
    REQUIRE(reader->Read(&status));
    CHECK(status.pointer_id() == "amx-mouse");
    CHECK(status.observer() == POINTER_OBSERVER_NONE);
    CHECK_FALSE(status.has_guest_position());
    CHECK_FALSE(status.converged());
    CHECK_FALSE(status.constrained());
    CHECK(status.last_sequence() == 0);

    REQUIRE(served.send({served.at(100, 100), served.at(110, 96)}).ok());
    while (status.last_sequence() < 2) REQUIRE(reader->Read(&status));
    CHECK(status.guest_position().x() == Approx(110));
    CHECK(status.guest_position().y() == Approx(96));
    CHECK(status.owed_x() == 10);
    CHECK(status.owed_y() == 4);
    context.TryCancel();
    reader->Finish();
}

TEST_CASE("WatchPointerStatus refuses an unknown pointer", "[pointer][grpc]") {
    Served served;
    grpc::ClientContext context;
    WatchPointerStatusRequest request;
    request.set_pointer_id("trackball");
    auto reader = served.stub->WatchPointerStatus(&context, request);
    PointerStatus status;
    CHECK_FALSE(reader->Read(&status));
    const auto finished = reader->Finish();
    CHECK(finished.error_code() == grpc::StatusCode::NOT_FOUND);
    CHECK(finished.error_message() == "There is no pointing device named trackball.");
}

namespace {

class EmptyRam final : public GuestRam {
public:
    size_t size() const override { return 0x8000; }
    uint8_t byte(size_t) const override { return 0; }
    void copy_to(std::vector<uint8_t>& bytes) const override { bytes.assign(size(), 0); }
    Address address_of(size_t offset) const override {
        return {"ram", static_cast<uint32_t>(offset)};
    }
    std::optional<size_t> offset_of(std::string_view, uint32_t) const override {
        return std::nullopt;
    }
};

}  // namespace

TEST_CASE("A pointer trace has each event and each frame in the order they came",
          "[pointer][grpc][trace]") {
    const auto trace_filepath = beebium::test::unique_temp_path("beebium_pointer_trace_", ".txt");
    std::vector<PointerTraceRecord> records;
    {
        Served served;
        REQUIRE(served.trace_to(trace_filepath.string()));
        const EmptyRam ram;
        served.frame(ram, 40000);  // no stream yet: no follower, no frame
        auto pressed = served.at(100, 100);
        hold(pressed, "execute", true);
        REQUIRE(served.send({pressed, served.moved(2, -1), served.at(104, 100)}).ok());
        served.frame(ram, 80000);
    }
    std::ifstream in(trace_filepath);
    records = read_pointer_trace(in);
    in.close();
    std::filesystem::remove(trace_filepath);

    REQUIRE(records.size() == 4);
    const auto& at = records[0].event;
    CHECK(at.cycle == 40000);
    CHECK(at.pointer_id == "amx-mouse");
    CHECK(at.sequence == 1);
    CHECK(at.input == PointerTraceEvent::Input::Position);
    // A MODE 4 pixel is four units, and y is down on the frame.
    CHECK(at.graphics.x == Catch::Approx(400));
    REQUIRE(at.buttons.size() == 1);
    CHECK(at.buttons[0].first == "execute");
    CHECK(at.buttons[0].second);
    CHECK(records[1].event.input == PointerTraceEvent::Input::Motion);
    CHECK(records[1].event.graphics.x == Catch::Approx(2.0 * 1280 / 640));
    CHECK(records[2].event.input == PointerTraceEvent::Input::Position);
    REQUIRE(records[3].is_frame);
    CHECK(records[3].frame.cycle == 80000);
    CHECK(records[3].frame.pointer_id == "amx-mouse");
    CHECK_FALSE(records[3].frame.observed);
    REQUIRE(records[3].frame.target);
    CHECK(records[3].frame.target->x == Catch::Approx(416));
}

TEST_CASE("A pointer trace that cannot be opened is refused", "[pointer][grpc][trace]") {
    Served served;
    CHECK_FALSE(served.trace_to("/nonexistent-directory/trace.txt"));
}
