// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#pragma once

#include "beebium/NonvolatileStore.hpp"
#include "beebium/server/NvramVocabulary.hpp"
#include "beebium/service/NonvolatileConfiguration.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace beebium::server {

// The configuration store of a running `MachineType` that has one: read and
// written with the emulation paused, its options by the firmware's vocabulary.
template <typename MachineType>
    requires HasNonvolatileStore<typename MachineType::Memory>
class NonvolatileConfigurationImpl final : public beebium::service::NonvolatileConfiguration {
public:
    using Memory = typename MachineType::Memory;

    explicit NonvolatileConfigurationImpl(MachineType& machine) : machine_(machine) {}

    Store store() const override {
        Store store;
        machine_.with_emulation_paused([&] {
            for (int address = 0; address < Memory::NVRAM_SIZE; ++address) {
                store.bytes.push_back(
                    machine_.state().memory.peek_nvram(static_cast<std::uint8_t>(address)));
            }
        });
        if (const auto* vocabulary = model().vocabulary) {
            store.vocabulary = vocabulary->name;
            for (const auto& option : vocabulary->options) {
                if (const auto value = decode_nvram_option(option, store.bytes)) {
                    store.configuration.emplace(option.key, nvram_value_to_text(*value));
                }
            }
        }
        return store;
    }

    std::string set_bytes(const std::map<std::uint32_t, std::uint32_t>& bytes) override {
        NvramOverlay overlay;
        for (const auto& [address, value] : bytes) {
            if (address >= static_cast<std::uint32_t>(Memory::NVRAM_SIZE)) {
                return "Byte " + std::to_string(address) +
                       " is beyond this model's non-volatile store, whose bytes are 0 to " +
                       std::to_string(Memory::NVRAM_SIZE - 1) + ".";
            }
            if (value > 0xFF) {
                return "Byte " + std::to_string(address) + "'s value must be from 0 to 255, not " +
                       std::to_string(value) + ".";
            }
            overlay[static_cast<std::uint8_t>(address)] = {0xFF, static_cast<std::uint8_t>(value)};
        }
        write(overlay);
        return {};
    }

    std::string set_configuration(
        const std::map<std::string, std::string>& configuration) override {
        NvramOverlay overlay;
        for (const auto& [key, text] : configuration) {
            const auto* vocabulary = model().vocabulary;
            const auto* option = vocabulary ? vocabulary->find(key) : nullptr;
            if (!option) {
                return vocabulary ? unknown_nvram_option(*vocabulary, key, true)
                                  : "This model's configuration has no named options.";
            }
            const auto encoded =
                encode_nvram_option(*option, nvram_value_from_text(*option, text));
            if (!encoded.ok()) return encoded.error;
            lay_over(overlay, encoded.bits);
        }
        write(overlay);
        return {};
    }

private:
    static const NvramModel& model() { return *nvram_model<Memory>(); }

    void write(const NvramOverlay& overlay) {
        std::optional<std::uint8_t> station;
        machine_.with_emulation_paused([&] {
            auto& memory = machine_.state().memory;
            for (const auto& [address, bits] : overlay) {
                memory.poke_nvram(address, bits.over(memory.peek_nvram(address)));
            }
            if constexpr (requires { memory.cmos_station(); }) {
                const auto now = memory.cmos_station();
                if (memory.econet_socket.enabled() && now != memory.econet_socket.station_id()) {
                    station = now;
                }
            }
        });
        // Econet's own number follows the store's, as EconetService's
        // SetStationId keeps the store's with Econet's. The guest goes on
        // using the old one until Break, when the socket takes the store's.
        if constexpr (requires(Memory& memory) { memory.cmos_station(); }) {
            if (station) machine_.state().memory.econet_socket.set_station_id(*station);
        }
    }

    MachineType& machine_;
};

}  // namespace beebium::server
