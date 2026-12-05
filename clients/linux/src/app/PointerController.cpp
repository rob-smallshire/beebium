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

#include "app/PointerController.hpp"

#include "app/DisplayCursor.hpp"

#include <QCoreApplication>
#include <QStringList>

#include <algorithm>
#include <array>
#include <utility>

namespace beebium::linux_client {

bool hides_host_pointer(bool over_display, beebium::PointerObserver observer, bool converged,
                        bool constrained, HostPointerState state) {
    switch (state) {
    case HostPointerState::hidden:
        return over_display;
    case HostPointerState::shown:
        return false;
    case HostPointerState::shown_when_apart:
        break;
    }
    return over_display && observer != beebium::POINTER_OBSERVER_NONE && converged && !constrained;
}

QString pointer_button_legend(const beebium::PointerDescription& pointer) {
    // Left to right, as the display widget reports the host's buttons.
    const std::array gestures{
        QCoreApplication::translate("PointerController", "click"),
        QCoreApplication::translate("PointerController", "middle button"),
        QCoreApplication::translate("PointerController", "right-click"),
    };
    QStringList parts;
    const auto count = std::min(static_cast<std::size_t>(pointer.buttons_size()), gestures.size());
    for (std::size_t i = 0; i < count; ++i) {
        const beebium::PointerButton& button = pointer.buttons(static_cast<int>(i));
        parts << QCoreApplication::translate("PointerController", "%1: %2")
                     .arg(QString::fromStdString(button.display_name()), gestures[i]);
    }
    return parts.join(QStringLiteral(". "));
}

PointerController::PointerController(DisplayCursor& cursor, Mapping mapping)
    : cursor_(cursor), mapping_(std::move(mapping)) {}

void PointerController::attach(const std::vector<beebium::PointerDescription>& pointers,
                               Send send) {
    detach();
    send_ = std::move(send);
    for (const beebium::PointerDescription& pointer : pointers) {
        devices_.push_back({pointer, 0, {}});
    }
}

void PointerController::detach() {
    devices_.clear();
    send_ = {};
    over_display_ = false;
    clients_gesture_ = false;
    sent_buttons_ = 0;
    sent_left_ = false;
    update_cursor();
}

void PointerController::set_live(bool live) {
    live_ = live;
    if (!live) {
        withhold();
    }
}

void PointerController::withhold() {
    // A button the machine had down is not left down.
    if (sent_buttons_ != 0) {
        send(std::nullopt, 0);
    }
    over_display_ = false;
    update_cursor();
}

void PointerController::ended(const std::string& pointer_id) {
    std::erase_if(devices_, [&](const Device& device) {
        return device.description.pointer_id() == pointer_id;
    });
    update_cursor();
}

void PointerController::handle(const HostPointerSample& sample) {
    if (devices_.empty() || !live_) {
        return;
    }
    const bool clients = sample.clients || clients_gesture_;
    clients_gesture_ = clients && sample.buttons != 0;
    if (clients) {
        withhold();
        return;
    }
    std::optional<FramePoint> position;
    if (sample.point) {
        if (const auto mapping = mapping_()) {
            if (const auto hit = mapping->frame_hit(*sample.point)) {
                position = hit->pixel;
            }
        }
    }
    over_display_ = position.has_value();
    // Once off the display, only a button changing is news.
    if (position || !sent_left_ || sample.buttons != sent_buttons_) {
        send(position, sample.buttons);
    }
    update_cursor();
}

void PointerController::send(const std::optional<FramePoint>& position, HostButtons buttons) {
    // The device's buttons left to right are the host's left, middle, right.
    static constexpr std::array HOST_BUTTONS{HOST_BUTTON_LEFT, HOST_BUTTON_MIDDLE,
                                             HOST_BUTTON_RIGHT};
    sent_buttons_ = buttons;
    sent_left_ = !position;
    for (Device& device : devices_) {
        beebium::PointerEvent event;
        event.set_pointer_id(device.description.pointer_id());
        event.set_sequence(++device.sequence);
        if (position) {
            event.mutable_position()->set_x(static_cast<float>(position->x));
            event.mutable_position()->set_y(static_cast<float>(position->y));
        } else {
            event.set_left_display(true);
        }
        for (int i = 0; i < device.description.buttons_size(); ++i) {
            beebium::ButtonState* state = event.add_buttons();
            state->set_id(device.description.buttons(i).id());
            const auto index = static_cast<std::size_t>(i);
            state->set_pressed(index < HOST_BUTTONS.size() &&
                               (buttons & HOST_BUTTONS[index]) != 0);
        }
        send_(event);
    }
}

void PointerController::on_status(const beebium::PointerStatus& status) {
    for (Device& device : devices_) {
        if (device.description.pointer_id() == status.pointer_id()) {
            device.status = status;
        }
    }
    update_cursor();
}

void PointerController::set_state(HostPointerState state) {
    state_ = state;
    update_cursor();
}

void PointerController::update_cursor() {
    cursor_.hide_for_guest(
        std::any_of(devices_.begin(), devices_.end(), [this](const Device& device) {
            return hides_host_pointer(over_display_, device.status.observer(),
                                      device.status.converged(), device.status.constrained(),
                                      state_);
        }));
}

}  // namespace beebium::linux_client
