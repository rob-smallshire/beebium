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

#ifndef BEEBIUM_LINUX_CONNECTION_POINTER_CLIENT_HPP
#define BEEBIUM_LINUX_CONNECTION_POINTER_CLIENT_HPP

#include "connection/CallCanceller.hpp"
#include "connection/StreamReader.hpp"

#include "pointer.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace beebium::linux_client {

// A connection's pointing devices (client specification 15). They are fixed
// at the machine's start, so they are listed once; each then has one
// StreamPointer for the host pointer's events and one WatchPointerStatus.
// With none attached no stream is opened.
class PointerClient {
public:
    // All called on the client's own threads.
    struct Callbacks {
        // The devices, once, before any status of theirs; not called when
        // there are none.
        std::function<void(const std::vector<beebium::PointerDescription>&)> listed;
        std::function<void(const beebium::PointerStatus&)> status;
        // Either of a device's streams ended, other than by stop().
        std::function<void(const std::string& pointer_id)> ended;
    };

    PointerClient(std::shared_ptr<grpc::Channel> channel, Callbacks callbacks);
    ~PointerClient();

    PointerClient(const PointerClient&) = delete;
    PointerClient& operator=(const PointerClient&) = delete;

    void start();

    // Queue an event for its device's stream, in order; dropped for a device
    // not listed or whose stream has ended. Never waits on the network.
    void send(const beebium::PointerEvent& event);

    // Send what is queued and end each stream, which releases the device's
    // buttons and lets the server stop. Bounded, so a dead server cannot
    // hold it up for long. Idempotent.
    void stop();

private:
    class Device;

    void list();

    std::shared_ptr<grpc::Channel> channel_;
    Callbacks callbacks_;
    CallCanceller listing_;
    std::thread lister_;
    std::mutex mutex_;
    std::vector<std::unique_ptr<Device>> devices_;  // under mutex_
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_CONNECTION_POINTER_CLIENT_HPP
