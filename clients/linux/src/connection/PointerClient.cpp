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

#include "connection/PointerClient.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <utility>

#if defined(__linux__)
#include <pthread.h>
#endif

namespace beebium::linux_client {

namespace {

constexpr std::chrono::milliseconds LIST_DEADLINE{5000};
// How long an ending stream may take to send what is queued and be answered.
constexpr std::chrono::milliseconds END_GRACE{500};

}  // namespace

// One pointing device's two streams.
class PointerClient::Device {
public:
    Device(const std::shared_ptr<grpc::Channel>& channel, std::string pointer_id,
           const Callbacks& callbacks)
        : stub_(beebium::PointerService::NewStub(channel)), pointer_id_(std::move(pointer_id)),
          ended_(callbacks.ended),
          status_("bbm-pointer-st",
                  [this](grpc::ClientContext& context) {
                      beebium::WatchPointerStatusRequest request;
                      request.set_pointer_id(pointer_id_);
                      return stub_->WatchPointerStatus(&context, request);
                  },
                  {[status = callbacks.status](beebium::PointerStatus& message) {
                       if (status) {
                           status(message);
                       }
                   },
                   [this](const StreamEnd& end) {
                       if (!end.cancelled_by_client) {
                           report_end(end.message);
                       }
                   }}) {
        sender_ = std::thread([this] { run(); });
    }

    ~Device() { stop(); }

    const std::string& pointer_id() const { return pointer_id_; }

    void watch() { status_.start(); }

    void send(const beebium::PointerEvent& event) {
        {
            std::lock_guard lock(mutex_);
            if (stopping_ || finished_) {
                return;
            }
            queue_.push_back(event);
        }
        changed_.notify_all();
    }

    void stop() {
        {
            std::unique_lock lock(mutex_);
            stopping_ = true;
            changed_.notify_all();
            if (!changed_.wait_for(lock, END_GRACE, [this] { return finished_; })) {
                context_.TryCancel();
            }
        }
        if (sender_.joinable()) {
            sender_.join();
        }
        status_.stop();
    }

private:
    void run() {
#if defined(__linux__)
        pthread_setname_np(pthread_self(), "bbm-pointer");
#endif
        beebium::StreamPointerResponse response;
        auto writer = stub_->StreamPointer(&context_, &response);
        bool open = true;
        while (open) {
            beebium::PointerEvent event;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
                if (queue_.empty()) {
                    break;  // stopping, and everything queued has gone
                }
                event = std::move(queue_.front());
                queue_.pop_front();
            }
            open = writer->Write(event);
        }
        if (open) {
            writer->WritesDone();
        }
        const grpc::Status status = writer->Finish();
        bool asked = false;
        {
            std::lock_guard lock(mutex_);
            finished_ = true;
            queue_.clear();
            asked = stopping_;
        }
        changed_.notify_all();
        if (!asked) {
            report_end(status.error_message());
        }
    }

    void report_end(const std::string& message) {
        std::fprintf(stderr, "beebium: the pointer %s's stream ended: %s\n", pointer_id_.c_str(),
                     message.c_str());
        if (ended_) {
            ended_(pointer_id_);
        }
    }

    std::unique_ptr<beebium::PointerService::Stub> stub_;
    std::string pointer_id_;
    std::function<void(const std::string&)> ended_;
    grpc::ClientContext context_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<beebium::PointerEvent> queue_;  // under mutex_
    bool stopping_ = false;                    // under mutex_
    bool finished_ = false;                    // under mutex_
    std::thread sender_;
    StreamReader<beebium::PointerStatus> status_;
};

PointerClient::PointerClient(std::shared_ptr<grpc::Channel> channel, Callbacks callbacks)
    : channel_(std::move(channel)), callbacks_(std::move(callbacks)) {}

PointerClient::~PointerClient() {
    stop();
}

void PointerClient::start() {
    if (!lister_.joinable() && !listing_.cancelled()) {
        lister_ = std::thread([this] { list(); });
    }
}

void PointerClient::list() {
    auto stub = beebium::PointerService::NewStub(channel_);
    grpc::ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + LIST_DEADLINE);
    if (!listing_.begin(context)) {
        return;
    }
    beebium::ListPointersResponse response;
    const grpc::Status status = stub->ListPointers(&context, {}, &response);
    listing_.end();
    if (listing_.cancelled()) {
        return;
    }
    if (!status.ok()) {
        std::fprintf(stderr, "beebium: cannot list the machine's pointing devices: %s\n",
                     status.error_message().c_str());
        return;
    }
    if (response.pointers().empty()) {
        return;
    }
    {
        std::lock_guard lock(mutex_);
        for (const beebium::PointerDescription& pointer : response.pointers()) {
            devices_.push_back(
                std::make_unique<Device>(channel_, pointer.pointer_id(), callbacks_));
        }
    }
    // Unlocked: only this thread changes the list until stop() has joined it.
    if (callbacks_.listed) {
        callbacks_.listed({response.pointers().begin(), response.pointers().end()});
    }
    for (const auto& device : devices_) {
        device->watch();
    }
}

void PointerClient::send(const beebium::PointerEvent& event) {
    std::lock_guard lock(mutex_);
    for (const auto& device : devices_) {
        if (device->pointer_id() == event.pointer_id()) {
            device->send(event);
        }
    }
}

void PointerClient::stop() {
    listing_.cancel();
    if (lister_.joinable()) {
        lister_.join();
    }
    std::vector<std::unique_ptr<Device>> ending;
    {
        std::lock_guard lock(mutex_);
        ending.swap(devices_);
    }
    ending.clear();
}

}  // namespace beebium::linux_client
