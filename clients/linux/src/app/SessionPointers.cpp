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

#include "app/SessionPointers.hpp"

#include "connection/PointerClient.hpp"

#include <QMetaObject>

#include <utility>

namespace beebium::linux_client {

SessionPointers::SessionPointers(QObject* parent) : QObject(parent) {}

SessionPointers::~SessionPointers() {
    stop();
}

void SessionPointers::start(std::shared_ptr<grpc::Channel> channel) {
    stop();
    // Back to the GUI thread, dropped if the connection has gone meanwhile.
    // The client's threads are joined before this object goes.
    const auto post = [this, generation = generation_](auto deliver) {
        QMetaObject::invokeMethod(
            this,
            [this, generation, deliver = std::move(deliver)] {
                if (generation == generation_) {
                    deliver();
                }
            },
            Qt::QueuedConnection);
    };
    client_ = std::make_unique<PointerClient>(
        std::move(channel),
        PointerClient::Callbacks{
            [this, post](const std::vector<beebium::PointerDescription>& pointers) {
                post([this, pointers] { Q_EMIT attached(pointers); });
            },
            [this, post](const beebium::PointerStatus& status) {
                post([this, status] { Q_EMIT status_changed(status); });
            },
            [this, post](const std::string& pointer_id) {
                post([this, pointer_id] { Q_EMIT ended(pointer_id); });
            },
        });
    client_->start();
}

void SessionPointers::stop() {
    ++generation_;
    if (client_) {
        Q_EMIT stopping();
        client_->stop();
        client_.reset();
    }
}

void SessionPointers::send(const beebium::PointerEvent& event) {
    if (client_) {
        client_->send(event);
    }
}

}  // namespace beebium::linux_client
