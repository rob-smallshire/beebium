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

#ifndef BEEBIUM_EXTENSION_POINTING_DEVICE_REGISTRY_HPP
#define BEEBIUM_EXTENSION_POINTING_DEVICE_REGISTRY_HPP

#include "PointingDevice.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

namespace beebium {

// The pointing devices attached to one machine. Non-owning: each device is
// owned by its extension, which adds itself in init() and removes itself in
// shutdown().
//
// Devices are added and removed at assembly and teardown, while no gRPC
// thread is serving, and looked up on gRPC threads in between, so the
// registry takes no lock.
class PointingDeviceRegistry {
public:
    PointingDeviceRegistry() = default;
    PointingDeviceRegistry(const PointingDeviceRegistry&) = delete;
    PointingDeviceRegistry& operator=(const PointingDeviceRegistry&) = delete;

    void add(PointingDevice& device) { devices_.push_back(&device); }

    void remove(PointingDevice& device) {
        devices_.erase(std::remove(devices_.begin(), devices_.end(), &device),
                       devices_.end());
    }

    // In the order they were added.
    std::vector<PointingDevice*> devices() const { return devices_; }

    // The device with this id, or null.
    PointingDevice* find(std::string_view device_id) const {
        for (auto* device : devices_) {
            if (device->device_id() == device_id) return device;
        }
        return nullptr;
    }

private:
    std::vector<PointingDevice*> devices_;
};

}  // namespace beebium

#endif  // BEEBIUM_EXTENSION_POINTING_DEVICE_REGISTRY_HPP
