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

// A PointerService with the devices a test gives it, none by default: it
// records the events it is streamed, and sends the statuses pushed to it.

#ifndef BEEBIUM_LINUX_TESTS_SCRIPTED_POINTER_SERVICE_HPP
#define BEEBIUM_LINUX_TESTS_SCRIPTED_POINTER_SERVICE_HPP

#include "pointer.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace beebium::linux_client::testing {

inline beebium::PointerDescription amx_mouse() {
    beebium::PointerDescription pointer;
    pointer.set_pointer_id("amx-mouse");
    pointer.set_display_name("AMX Mouse");
    for (const auto& [id, name] : {std::pair{"execute", "Execute"}, std::pair{"move", "Move"},
                                   std::pair{"cancel", "Cancel"}}) {
        beebium::PointerButton* button = pointer.add_buttons();
        button->set_id(id);
        button->set_display_name(name);
    }
    return pointer;
}

inline beebium::PointerStatus following(bool constrained = false) {
    beebium::PointerStatus status;
    status.set_pointer_id("amx-mouse");
    status.set_observer(beebium::POINTER_OBSERVER_MEMORY);
    status.set_converged(true);
    status.set_constrained(constrained);
    return status;
}

class ScriptedPointerService final : public beebium::PointerService::Service {
public:
    std::mutex calls_mutex;
    std::vector<beebium::PointerDescription> pointers;  // under calls_mutex
    std::vector<beebium::PointerEvent> events;          // under calls_mutex
    // The code the stream is refused with at its first event, unless OK.
    std::atomic<grpc::StatusCode> refuse_events{grpc::StatusCode::OK};
    std::atomic<int> listings{0};
    std::atomic<int> streams_open{0};
    std::atomic<int> streams_finished{0};  // ended by the client, all read
    std::atomic<int> watchers{0};

    void push(const beebium::PointerStatus& status) {
        {
            std::lock_guard lock(script_mutex_);
            script_.push_back(status);
        }
        changed_.notify_all();
    }
    std::vector<beebium::PointerEvent> received() {
        std::lock_guard lock(calls_mutex);
        return events;
    }

    grpc::Status ListPointers(grpc::ServerContext*, const beebium::ListPointersRequest*,
                              beebium::ListPointersResponse* response) override {
        ++listings;
        std::lock_guard lock(calls_mutex);
        for (const auto& pointer : pointers) {
            *response->add_pointers() = pointer;
        }
        return grpc::Status::OK;
    }

    grpc::Status StreamPointer(grpc::ServerContext* context,
                               grpc::ServerReader<beebium::PointerEvent>* reader,
                               beebium::StreamPointerResponse*) override {
        ++streams_open;
        beebium::PointerEvent event;
        while (reader->Read(&event)) {
            if (refuse_events != grpc::StatusCode::OK) {
                --streams_open;
                return {refuse_events, "refused by the fake server"};
            }
            std::lock_guard lock(calls_mutex);
            events.push_back(event);
        }
        --streams_open;
        if (!context->IsCancelled()) {
            ++streams_finished;
        }
        return grpc::Status::OK;
    }

    grpc::Status WatchPointerStatus(grpc::ServerContext* context,
                                    const beebium::WatchPointerStatusRequest*,
                                    grpc::ServerWriter<beebium::PointerStatus>* writer) override {
        ++watchers;
        while (!context->IsCancelled()) {
            std::unique_lock lock(script_mutex_);
            changed_.wait_for(lock, std::chrono::milliseconds(20),
                              [this] { return !script_.empty(); });
            if (script_.empty()) {
                continue;
            }
            const beebium::PointerStatus next = script_.front();
            script_.pop_front();
            lock.unlock();
            writer->Write(next);
        }
        --watchers;
        return grpc::Status::CANCELLED;
    }

private:
    std::mutex script_mutex_;
    std::condition_variable changed_;
    std::deque<beebium::PointerStatus> script_;
};

}  // namespace beebium::linux_client::testing

#endif  // BEEBIUM_LINUX_TESTS_SCRIPTED_POINTER_SERVICE_HPP
