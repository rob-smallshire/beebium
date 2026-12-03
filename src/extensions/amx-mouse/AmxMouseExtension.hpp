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

#ifndef BEEBIUM_EXT_AMX_MOUSE_EXTENSION_HPP
#define BEEBIUM_EXT_AMX_MOUSE_EXTENSION_HPP

#include <beebium/extension/PeripheralExtension.hpp>
#include <beebium/extension/PointingDevice.hpp>
#include <beebium/extension/UserPortDevice.hpp>
#include <beebium/pointing/PointerWiring.hpp>
#include <beebium/pointing/QuadratureEngine.hpp>

#include <cstdint>
#include <span>
#include <string_view>

namespace beebium {

class PointingDeviceRegistry;

// The AMX Mouse, in the user port: a quadrature mouse with three buttons,
// Execute, Move and Cancel from left to right.
//
// It drives the port's real CB1 and CB2 lines, so the edge the guest chooses
// in the User VIA's PCR, its latching and its interrupt modes need no
// knowledge here.
//
// CLI: --amx-mouse (no parameters).
class AmxMouseExtension : public PeripheralExtension,
                          public UserPortDevice,
                          public PointingDevice {
public:
    explicit AmxMouseExtension(const QuadratureConfig& config = {}) : engine_(config) {}
    ~AmxMouseExtension() override = default;

    // PeripheralExtension
    std::span<const std::string_view> attaches_to() const override;
    std::span<const std::string_view> provides() const override;
    void init(ExtensionContext& ctx) override;
    void shutdown() override;

    // UserPortDevice: on the emulation thread. The VIA masks the input pins
    // by its DDR.
    uint8_t update_port_b(uint8_t output, uint8_t ddr) override;

    // Called every VIA tick, and once more for each access the CPU makes to
    // the port's registers, which the engine takes for a tick too: a guest
    // reading the port in a tight loop moves the speed ceiling a little, and
    // the number of counts not at all.
    void update_control_lines(uint8_t& cb1, uint8_t& cb2) override;

    // PointingDevice
    std::string_view device_id() const override { return id(); }
    std::string_view display_name() const override { return "AMX Mouse"; }
    std::span<const PointingDeviceButton> buttons() const override;
    void move(int32_t dx_counts, int32_t dy_counts) override;
    void set_button(std::string_view button_id, bool pressed) override;
    PointerCounts owed() const override;

private:
    QuadratureEngine engine_;
    PointingDeviceRegistry* registry_ = nullptr;
};

}  // namespace beebium

#endif  // BEEBIUM_EXT_AMX_MOUSE_EXTENSION_HPP
