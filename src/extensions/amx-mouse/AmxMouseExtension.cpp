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

#include "AmxMouseExtension.hpp"

#include <beebium/extension/ExtensionContext.hpp>
#include <beebium/extension/PointingDeviceRegistry.hpp>
#include <beebium/extension/UserPort.hpp>

#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <string>

namespace beebium {

namespace {

// In the order of AMX_POINTER_WIRING's button masks.
constexpr PointingDeviceButton BUTTONS[] = {
    {"execute", "Execute"},
    {"move", "Move"},
    {"cancel", "Cancel"},
};

}  // namespace

std::span<const std::string_view> AmxMouseExtension::attaches_to() const {
    static constexpr std::string_view points[] = {"user-port"};
    return points;
}

std::span<const std::string_view> AmxMouseExtension::provides() const {
    return {};
}

void AmxMouseExtension::init(ExtensionContext& ctx) {
    ctx.get<UserPort>().attach(*this);
    if (ctx.has<PointingDeviceRegistry>()) {
        registry_ = &ctx.get<PointingDeviceRegistry>();
        registry_->add(*this);
    }
}

void AmxMouseExtension::shutdown() {
    if (registry_) {
        registry_->remove(*this);
        registry_ = nullptr;
    }
}

uint8_t AmxMouseExtension::update_port_b(uint8_t /*output*/, uint8_t /*ddr*/) {
    return AMX_POINTER_WIRING.port_b(engine_);
}

void AmxMouseExtension::update_control_lines(uint8_t& cb1, uint8_t& cb2) {
    engine_.tick();
    cb1 = AMX_POINTER_WIRING.cb1(engine_);
    cb2 = AMX_POINTER_WIRING.cb2(engine_);
}

std::span<const PointingDeviceButton> AmxMouseExtension::buttons() const {
    return BUTTONS;
}

void AmxMouseExtension::move(int32_t dx_counts, int32_t dy_counts) {
    engine_.request(dx_counts, dy_counts);
}

void AmxMouseExtension::set_button(std::string_view button_id, bool pressed) {
    for (size_t i = 0; i < std::size(BUTTONS); ++i) {
        if (BUTTONS[i].id == button_id) {
            engine_.set_button(i, pressed);
            return;
        }
    }
    throw std::invalid_argument("The AMX Mouse has no button named " + std::string(button_id) + ".");
}

PointerCounts AmxMouseExtension::owed() const {
    return {engine_.x().owed(), engine_.y().owed()};
}

}  // namespace beebium
