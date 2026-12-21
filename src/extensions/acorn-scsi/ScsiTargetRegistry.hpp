// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_SCSI_TARGET_REGISTRY_HPP
#define BEEBIUM_SCSI_TARGET_REGISTRY_HPP

#include "ScsiConstants.hpp"
#include "ScsiTarget.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace beebium {

class ScsiBus;

// Holds the logical units of the SCSI targets (IDs 0-7, units 0-7 at each).
// Owns their lifetime and enumerates them for gRPC discovery.
class ScsiTargetRegistry {
public:
    struct TargetInfo {
        uint8_t id;
        uint8_t lun;
        bool present;
        std::string_view device_type;
        std::string_view description;
    };

    // Install a unit at the given SCSI ID and logical unit. Takes ownership.
    void install(uint8_t id, std::unique_ptr<ScsiTarget> target, uint8_t lun = 0) {
        if (in_range(id, lun)) units_[id][lun] = std::move(target);
    }

    // Remove and return a unit.
    std::unique_ptr<ScsiTarget> remove(uint8_t id, uint8_t lun = 0) {
        return in_range(id, lun) ? std::move(units_[id][lun]) : nullptr;
    }

    // Query a unit (non-owning).
    ScsiTarget* target(uint8_t id, uint8_t lun = 0) const {
        return in_range(id, lun) ? units_[id][lun].get() : nullptr;
    }

    bool has_target(uint8_t id, uint8_t lun = 0) const { return target(id, lun) != nullptr; }

    // Enumerate every installed unit, by target then logical unit.
    std::vector<TargetInfo> enumerate() const {
        std::vector<TargetInfo> infos;
        for (uint8_t id = 0; id < scsi::MAX_TARGETS; ++id) {
            for (uint8_t lun = 0; lun < scsi::MAX_LUNS; ++lun) {
                if (const auto& unit = units_[id][lun]) {
                    infos.push_back({id, lun, unit->is_present(), unit->device_type(),
                                     unit->description()});
                }
            }
        }
        return infos;
    }

    // Connect all installed units to a ScsiBus instance.
    void wire_to_bus(ScsiBus& bus) const;

private:
    static bool in_range(uint8_t id, uint8_t lun) {
        return id < scsi::MAX_TARGETS && lun < scsi::MAX_LUNS;
    }

    std::array<std::array<std::unique_ptr<ScsiTarget>, scsi::MAX_LUNS>, scsi::MAX_TARGETS> units_;
};

}  // namespace beebium

#endif  // BEEBIUM_SCSI_TARGET_REGISTRY_HPP
