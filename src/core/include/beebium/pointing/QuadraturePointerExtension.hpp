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

#ifndef BEEBIUM_POINTING_QUADRATURE_POINTER_EXTENSION_HPP
#define BEEBIUM_POINTING_QUADRATURE_POINTER_EXTENSION_HPP

#include "PointerWiring.hpp"
#include "QuadratureEngine.hpp"

#include <beebium/extension/ExtensionContext.hpp>
#include <beebium/extension/PeripheralExtension.hpp>
#include <beebium/extension/PointingDevice.hpp>
#include <beebium/extension/PointingDeviceRegistry.hpp>
#include <beebium/extension/UserPort.hpp>
#include <beebium/extension/UserPortDevice.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace beebium {

// What makes one quadrature mouse or tracker ball differ from another.
struct QuadraturePointerModel {
    std::string_view display_name;
    PointerWiring wiring;
    std::array<PointingDeviceButton, 3> buttons;  // in the order of the wiring's button masks
};

// A quadrature mouse or tracker ball in the user port.
//
// It drives the port's real CB1 and CB2 lines, so the edge the guest chooses
// in the User VIA's PCR, its latching and its interrupt modes need no
// knowledge here.
class QuadraturePointerExtension : public PeripheralExtension,
                                   public UserPortDevice,
                                   public PointingDevice {
public:
    // `model` must outlive the extension.
    QuadraturePointerExtension(const QuadraturePointerModel& model, const QuadratureConfig& config)
        : model_(model), engine_(config), ticks_per_count_(config.ticks_per_count) {}

    // PeripheralExtension
    std::span<const std::string_view> attaches_to() const override {
        static constexpr std::string_view points[] = {"user-port"};
        return points;
    }
    std::span<const std::string_view> provides() const override { return {}; }
    void init(ExtensionContext& ctx) override {
        ctx.get<UserPort>().attach(*this);
        if (ctx.has<PointingDeviceRegistry>()) {
            registry_ = &ctx.get<PointingDeviceRegistry>();
            registry_->add(*this);
        }
    }
    void shutdown() override {
        if (registry_) {
            registry_->remove(*this);
            registry_ = nullptr;
        }
    }

    // UserPortDevice: on the emulation thread. The VIA masks the input pins
    // by its DDR.
    uint8_t update_port_b(uint8_t /*output*/, uint8_t /*ddr*/) override {
        return model_.wiring.port_b(engine_);
    }

    // Called every VIA tick, and once more for each access the CPU makes to
    // the port's registers, which the engine takes for a tick too: a guest
    // reading the port in a tight loop moves the speed ceiling a little, and
    // the number of counts not at all.
    void update_control_lines(uint8_t& cb1, uint8_t& cb2) override {
        engine_.tick();
        cb1 = model_.wiring.cb1(engine_);
        cb2 = model_.wiring.cb2(engine_);
    }

    // PointingDevice
    std::string_view device_id() const override { return id(); }
    std::string_view display_name() const override { return model_.display_name; }
    std::span<const PointingDeviceButton> buttons() const override { return model_.buttons; }
    void move(int32_t dx_counts, int32_t dy_counts) override {
        engine_.request(dx_counts, dy_counts);
    }
    void set_button(std::string_view button_id, bool pressed) override {
        for (size_t i = 0; i < model_.buttons.size(); ++i) {
            if (model_.buttons[i].id == button_id) {
                engine_.set_button(i, pressed);
                return;
            }
        }
        throw std::invalid_argument("The " + std::string(model_.display_name) +
                                    " has no button named " + std::string(button_id) + ".");
    }
    PointerCounts owed() const override { return {engine_.x().owed(), engine_.y().owed()}; }
    // The engine ticks at 1 MHz.
    double counts_per_second() const override { return 1.0e6 / ticks_per_count_; }

private:
    const QuadraturePointerModel& model_;
    QuadratureEngine engine_;
    uint32_t ticks_per_count_;
    PointingDeviceRegistry* registry_ = nullptr;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_QUADRATURE_POINTER_EXTENSION_HPP
