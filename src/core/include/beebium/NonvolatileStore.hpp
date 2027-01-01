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

// A machine's non-volatile configuration store: the small battery-backed
// memory a firmware keeps its start-up options in (the Master 128's 50 bytes
// of CMOS RAM, the Integra-B's 128, in its clock and its board RAM). It is bytes and no
// more: what they mean belongs to the firmware, and nothing here knows it.
//
// A hardware policy with a store names its size and the battery-backed unit
// each address is kept in (the Integra-B's store spans two), gives its seed,
// and reads and writes it by address. What a launch
// configures (configure_nvram) is laid over the seed, and like the seed gives
// way to what a saved machine kept.

#pragma once

#include <concepts>
#include <cstdint>
#include <map>
#include <string_view>

namespace beebium {

// Some bits of one byte: those `mask` has set take `value`'s.
struct NvramBits {
    std::uint8_t mask = 0;
    std::uint8_t value = 0;

    std::uint8_t over(std::uint8_t byte) const {
        return static_cast<std::uint8_t>((byte & ~mask) | (value & mask));
    }
    bool operator==(const NvramBits&) const = default;
};

// Bits to lay over a store, by byte address. A byte not named, and a bit not
// in its mask, is left as it is.
using NvramOverlay = std::map<std::uint8_t, NvramBits>;

// Lay `bits` over what `overlay` already has for the byte at `address`.
inline void lay_over(NvramOverlay& overlay, std::uint8_t address, NvramBits bits) {
    auto& existing = overlay[address];
    existing.value = bits.over(existing.value);
    existing.mask |= bits.mask;
}

// Lay all of `upper` over `overlay`.
inline void lay_over(NvramOverlay& overlay, const NvramOverlay& upper) {
    for (const auto& [address, bits] : upper) lay_over(overlay, address, bits);
}

// A hardware policy with a non-volatile configuration store.
template <typename Memory>
concept HasNonvolatileStore =
    requires(Memory& m, const Memory& cm, std::uint8_t address, const NvramOverlay& overlay) {
        { Memory::NVRAM_SIZE } -> std::convertible_to<int>;
        { Memory::nvram_unit_name(address) } -> std::convertible_to<std::string_view>;
        Memory::nvram_seed();
        { cm.peek_nvram(address) } -> std::convertible_to<std::uint8_t>;
        m.poke_nvram(address, address);
        m.configure_nvram(overlay);
    };

}  // namespace beebium
