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

#ifndef BEEBIUM_LINUX_APP_SESSION_POINTERS_HPP
#define BEEBIUM_LINUX_APP_SESSION_POINTERS_HPP

#include "pointer.pb.h"

#include <QObject>

#include <memory>
#include <string>
#include <vector>

namespace grpc {
class Channel;
}

namespace beebium::linux_client {

class PointerClient;

// A machine window's pointing devices (client specification 15), set up and
// torn down with the connection: its PointerClient, on the GUI thread.
class SessionPointers : public QObject {
    Q_OBJECT

public:
    explicit SessionPointers(QObject* parent = nullptr);
    ~SessionPointers() override;

    void start(std::shared_ptr<grpc::Channel> channel);
    void stop();

    void send(const beebium::PointerEvent& event);

Q_SIGNALS:
    // The machine has these; never sent for a machine with none.
    void attached(const std::vector<beebium::PointerDescription>& pointers);
    void status_changed(const beebium::PointerStatus& status);
    void ended(const std::string& pointer_id);
    // The streams are about to end with the connection.
    void stopping();

private:
    std::unique_ptr<PointerClient> client_;
    unsigned generation_ = 0;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_SESSION_POINTERS_HPP
