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

#include "app/SystemHostPointer.hpp"

#include <QPointer>
#include <QWidget>

namespace beebium::linux_client {

namespace {

// A blank cursor on the display widget itself, never an application-wide
// override: Qt then shows the desktop's cursor the moment the pointer
// leaves the display, and nothing can be left hidden.
class SystemHostPointer final : public HostPointer {
public:
    explicit SystemHostPointer(QWidget& display) : display_(&display) {}
    ~SystemHostPointer() override { set_hidden(false); }

    void set_hidden(bool hidden) override {
        if (!display_) {
            return;
        }
        if (hidden) {
            display_->setCursor(Qt::BlankCursor);
        } else {
            display_->unsetCursor();
        }
    }

private:
    QPointer<QWidget> display_;
};

}  // namespace

std::unique_ptr<HostPointer> make_system_host_pointer(QWidget& display) {
    return std::make_unique<SystemHostPointer>(display);
}

}  // namespace beebium::linux_client
