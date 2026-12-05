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

#ifndef BEEBIUM_SERVER_POINTER_TRACE_HEADER_HPP
#define BEEBIUM_SERVER_POINTER_TRACE_HEADER_HPP

// What a pointer trace says about the machine it was made on, so that it can
// be replayed on the same one (#211): the server's version, the model, what
// each sideways slot holds, the pointing devices, and the machine's
// configuration as a preset, which names the MOS, the disc controller and
// every extension with its settings. Image names are file names only.

#include "beebium/SidewaysRomHeader.hpp"
#include "beebium/devices/ConfigurableSlot.hpp"
#include "beebium/extension/PointingDeviceRegistry.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace beebium::server {

inline const char* slot_type_name(SlotType type) {
    switch (type) {
        case SlotType::Rom: return "ROM";
        case SlotType::Ram: return "RAM";
        case SlotType::Empty: break;
    }
    return "empty";
}

// One line each, without the leading "# ". `preset` is the machine's
// configuration as a preset document, taken before assembly.
template <typename MachineType>
std::vector<std::string> pointer_trace_header(MachineType& machine,
                                              const PointingDeviceRegistry& devices,
                                              const std::optional<nlohmann::ordered_json>& preset,
                                              std::string_view version) {
    using Memory = typename MachineType::Memory;
    std::vector<std::string> lines;
    lines.push_back("server Beebium " + std::string(version));
    lines.push_back("model " + std::string(Memory::MACHINE_DISPLAY_NAME));
    auto& memory = machine.memory();
    if constexpr (requires {
                      Memory::slot_topology();
                      memory.slot_info(uint8_t{0});
                      memory.sideways.peek_bank(uint8_t{0}, uint16_t{0});
                  }) {
        // A socket wired to several slots is listed once, at its highest.
        for (const auto& socket : Memory::slot_topology().sockets) {
            if (socket.slots.empty()) continue;
            const int slot = *std::max_element(socket.slots.begin(), socket.slots.end());
            const auto info = memory.slot_info(static_cast<uint8_t>(slot));
            std::string line = "slot " + std::to_string(slot) + " (" + socket.label +
                               "): " + slot_type_name(info.type);
            if (!info.image_name.empty()) {
                line += " " + std::filesystem::path(info.image_name).filename().string();
            }
            if (info.type != SlotType::Empty) {
                std::vector<uint8_t> bytes(16384);
                for (uint16_t i = 0; i < 16384; ++i) {
                    bytes[i] = memory.sideways.peek_bank(static_cast<uint8_t>(slot), i);
                }
                const auto header = parse_sideways_rom_header(bytes);
                if (header.recognised) {
                    std::string title = header.title;
                    if (!header.version.empty()) title += " " + header.version;
                    while (!title.empty() && title.back() == ' ') title.pop_back();
                    line += " (" + title + ")";
                }
            }
            lines.push_back(line);
        }
    }
    if (preset) {
        const auto storage = preset->find("storage");
        std::string fdc = "none";
        if (storage != preset->end() && storage->contains("fdc_socket") &&
            (*storage)["fdc_socket"].contains("id")) {
            fdc = (*storage)["fdc_socket"]["id"].template get<std::string>();
        }
        lines.push_back("fdc " + fdc);
    }
    for (const auto* device : devices.devices()) {
        std::string line = "pointing device " + std::string(device->device_id()) + " (" +
                           std::string(device->display_name()) + ")";
        // Its configuration is its extension instance's, in the preset, found
        // by the instance id, which is the extension's name unless set.
        if (preset && preset->contains("extensions")) {
            for (const auto& extension : (*preset)["extensions"]) {
                auto config = extension.value("config", nlohmann::ordered_json::object());
                const std::string id = config.value("id", extension.value("name", ""));
                if (id != device->device_id()) continue;
                config.erase("id");
                line += " config " + (config.empty() ? std::string("default") : config.dump());
            }
        }
        lines.push_back(line);
    }
    if (preset) lines.push_back("preset " + preset->dump());
    return lines;
}

}  // namespace beebium::server

#endif  // BEEBIUM_SERVER_POINTER_TRACE_HEADER_HPP
