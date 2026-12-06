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

#ifndef BEEBIUM_SERVICE_POINTER_SERVICE_HPP
#define BEEBIUM_SERVICE_POINTER_SERVICE_HPP

#include "pointer.grpc.pb.h"

#include "beebium/FrameBuffer.hpp"
#include "beebium/extension/PointingDevice.hpp"
#include "beebium/extension/PointingDeviceRegistry.hpp"
#include "beebium/pointing/GuestRam.hpp"
#include "beebium/pointing/PointerFollower.hpp"
#include "beebium/pointing/PointerSpace.hpp"
#include "beebium/pointing/PointerTrace.hpp"

#include <grpcpp/grpcpp.h>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>

namespace beebium::service {

// PointerService over one machine's PointingDeviceRegistry: turns the host
// pointer's events into the devices' motion, and reports where the guest's
// pointer is thought to be.
//
// A pointing device keeps what it is told in atomics, so an event needs no
// pause of the emulation. The emulation thread calls frame().
class PointerServiceImpl final : public beebium::PointerService::Service {
public:
    // The displayed frame's metadata, which places frame pixels on the screen.
    using FrameSource = std::function<FrameMetadata()>;

    explicit PointerServiceImpl(const PointingDeviceRegistry& registry, FrameSource frame = {})
        : registry_(registry), frame_(std::move(frame)) {}

    PointerServiceImpl(const PointerServiceImpl&) = delete;
    PointerServiceImpl& operator=(const PointerServiceImpl&) = delete;

    // Call before the server starts.
    void set_frame_source(FrameSource frame) { frame_ = std::move(frame); }

    // Appends a trace of every event and every frame to this file (#211),
    // after `about`, lines describing the machine; false if it cannot be
    // opened. Call before the server starts.
    bool trace_to(const std::string& filepath, const std::vector<std::string>& about = {}) {
        trace_ = std::make_unique<PointerTraceWriter>(filepath, about);
        if (!trace_->is_open()) trace_.reset();
        return trace_ != nullptr;
    }

    // Where the guest's software is documented to keep its pointer, whenever
    // that software changes.
    void know(PointerVariables variables) {
        std::lock_guard<std::mutex> lock(mutex_);
        known_ = std::move(variables);
        for (auto& [device, state] : states_) state.follower.know(known_);
    }

    // Where this guest's software has been found to keep its pointer before.
    // Call before the server starts.
    void remember(PointerVariables variables) { remembered_ = std::move(variables); }

    // Where it has been found to now, or nothing if no pointer was used.
    PointerVariables variables(const GuestRam& ram) {
        std::lock_guard<std::mutex> lock(mutex_);
        return states_.empty() ? PointerVariables{}
                               : states_.begin()->second.follower.variables(ram);
    }

    // Once a frame of emulated time, on the emulation thread, at this cycle.
    void frame(const GuestRam& ram, uint64_t cycle = 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        cycle_ = cycle;
        const std::optional<FrameMetadata> display =
            frame_ ? std::optional<FrameMetadata>(frame_()) : std::nullopt;
        for (auto& [device, state] : states_) {
            state.follower.frame(ram, display);
            if (trace_) {
                trace_->frame(cycle, std::string(device->device_id()), state.follower.last_frame());
            }
        }
    }

    grpc::Status ListPointers(grpc::ServerContext*, const ListPointersRequest*,
                              ListPointersResponse* response) override {
        for (const auto* device : registry_.devices()) {
            auto* description = response->add_pointers();
            description->set_pointer_id(std::string(device->device_id()));
            description->set_display_name(std::string(device->display_name()));
            for (const auto& button : device->buttons()) {
                auto* b = description->add_buttons();
                b->set_id(std::string(button.id));
                b->set_display_name(std::string(button.display_name));
            }
        }
        return grpc::Status::OK;
    }

    grpc::Status StreamPointer(grpc::ServerContext*, grpc::ServerReader<PointerEvent>* reader,
                               StreamPointerResponse* response) override {
        std::set<PointingDevice*> devices;  // those this stream has addressed
        grpc::Status status = grpc::Status::OK;
        PointerEvent event;
        uint64_t events = 0;
        while (reader->Read(&event)) {
            auto* device = registry_.find(event.pointer_id());
            status = device ? validate(*device, event) : not_found(event.pointer_id());
            if (!status.ok()) break;
            apply(*device, event, devices.insert(device).second);
            ++events;
        }
        for (auto* device : devices) release(*device);
        response->set_events(events);
        return status;
    }

    grpc::Status WatchPointerStatus(grpc::ServerContext* context,
                                    const WatchPointerStatusRequest* request,
                                    grpc::ServerWriter<PointerStatus>* writer) override {
        const auto* device = registry_.find(request->pointer_id());
        if (!device) return not_found(request->pointer_id());

        std::string last;
        while (!context->IsCancelled()) {
            const FrameMetadata frame = current_frame();
            PointerStatus status;
            uint64_t seen;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                seen = changes_;
                fill_status(*device, frame, status);
            }
            std::string now = status.SerializeAsString();
            if (last.empty() || now != last) {
                if (!writer->Write(status)) break;
                last = std::move(now);
            }
            // An event wakes this; the guest's pointer, the counts owed and the
            // frame's shape change without one.
            const bool moving = status.owed_x() != 0 || status.owed_y() != 0 ||
                                status.observer() != beebium::POINTER_OBSERVER_NONE;
            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait_for(lock, std::chrono::milliseconds(moving ? 20 : 200),
                              [&] { return changes_ != seen; });
        }
        return grpc::Status::OK;
    }

private:
    struct State {
        explicit State(PointingDevice& device) : follower(device) {}
        PointerFollower follower;
        uint64_t last_sequence = 0;
    };

    static grpc::Status not_found(const std::string& pointer_id) {
        return {grpc::StatusCode::NOT_FOUND,
                "There is no pointing device named " + pointer_id + "."};
    }

    static grpc::Status invalid(std::string message) {
        return {grpc::StatusCode::INVALID_ARGUMENT, std::move(message)};
    }

    static grpc::Status validate(const PointingDevice& device, const PointerEvent& event) {
        for (const auto& state : event.buttons()) {
            bool found = false;
            for (const auto& button : device.buttons()) found = found || button.id == state.id();
            if (!found) {
                return invalid("The pointing device " + event.pointer_id() +
                               " has no button named " + state.id() + ".");
            }
        }
        if (event.has_position() &&
            !(std::isfinite(event.position().x()) && std::isfinite(event.position().y()))) {
            return invalid("A pointer position must be a finite number of pixels.");
        }
        if (event.has_motion()) {
            const auto& motion = event.motion();
            if (!(std::isfinite(motion.dx_points()) && std::isfinite(motion.dy_points()))) {
                return invalid("A pointer motion must be a finite number of points.");
            }
            if (!(motion.view_width_points() > 0 && motion.view_height_points() > 0)) {
                return invalid("A pointer motion needs the size of the view it was made over.");
            }
        }
        return grpc::Status::OK;
    }

    void apply(PointingDevice& device, const PointerEvent& event, bool first_of_stream) {
        const FrameMetadata frame = current_frame();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto [entry, created] = states_.try_emplace(&device, device);
            auto& state = entry->second;
            if (created) {
                state.follower.know(known_);
                state.follower.remember(remembered_);
            }
            if (first_of_stream) state.follower.leave();

            for (const auto& button : event.buttons()) {
                device.set_button(button.id(), button.pressed());
            }

            std::string traced = "none";
            switch (event.input_case()) {
                case PointerEvent::kPosition: {
                    const FramePoint pixels{event.position().x(), event.position().y()};
                    const GraphicsPoint at = to_graphics(frame, pixels);
                    state.follower.point_at(at);
                    if (trace_) {
                        traced = "at=" + PointerTraceWriter::point(at) + " pixels=" +
                                 PointerTraceWriter::point(GraphicsPoint{pixels.x, pixels.y});
                    }
                    break;
                }
                case PointerEvent::kMotion: {
                    const auto& motion = event.motion();
                    const GraphicsPoint by{
                        motion.dx_points() * GRAPHICS_WIDTH / motion.view_width_points(),
                        -motion.dy_points() * GRAPHICS_HEIGHT / motion.view_height_points()};
                    state.follower.move_by(by.x, by.y);
                    if (trace_) {
                        traced = "by=" + PointerTraceWriter::point(by) + " points=" +
                                 PointerTraceWriter::point(
                                     GraphicsPoint{motion.dx_points(), motion.dy_points()}) +
                                 "/" + std::to_string(motion.view_width_points()) + "x" +
                                 std::to_string(motion.view_height_points());
                    }
                    break;
                }
                case PointerEvent::kLeftDisplay:
                    state.follower.leave();
                    traced = "left";
                    break;
                case PointerEvent::INPUT_NOT_SET:
                    break;
            }
            if (trace_) {
                std::vector<std::pair<std::string, bool>> buttons;
                for (const auto& button : event.buttons()) {
                    buttons.emplace_back(button.id(), button.pressed());
                }
                trace_->event(cycle_, event.pointer_id(), event.sequence(), traced, buttons);
            }
            state.last_sequence = event.sequence();
            ++changes_;
        }
        changed_.notify_all();
    }

    static void release(PointingDevice& device) {
        for (const auto& button : device.buttons()) device.set_button(button.id, false);
    }

    void fill_status(const PointingDevice& device, const FrameMetadata& frame,
                     PointerStatus& status) {
        status.set_pointer_id(std::string(device.device_id()));
        status.set_observer(beebium::POINTER_OBSERVER_NONE);
        const auto owed = device.owed();
        status.set_owed_x(owed.x);
        status.set_owed_y(owed.y);
        const auto found = states_.find(&device);
        if (found == states_.end()) return;
        status.set_last_sequence(found->second.last_sequence);
        const auto& follower = found->second.follower;
        if (follower.observed()) status.set_observer(beebium::POINTER_OBSERVER_MEMORY);
        status.set_converged(follower.converged());
        status.set_constrained(follower.constrained());
        if (const auto& position = follower.position()) {
            const FramePoint point = to_frame(frame, *position);
            status.mutable_guest_position()->set_x(static_cast<float>(point.x));
            status.mutable_guest_position()->set_y(static_cast<float>(point.y));
        }
    }

    FrameMetadata current_frame() const { return frame_ ? frame_() : FrameMetadata{}; }

    const PointingDeviceRegistry& registry_;
    FrameSource frame_;
    PointerVariables remembered_;

    std::mutex mutex_;  // guards the members below
    PointerVariables known_;
    std::condition_variable changed_;
    uint64_t changes_ = 0;
    std::map<const PointingDevice*, State> states_;
    std::unique_ptr<PointerTraceWriter> trace_;
    uint64_t cycle_ = 0;  // of the last frame
};

}  // namespace beebium::service

#endif  // BEEBIUM_SERVICE_POINTER_SERVICE_HPP
