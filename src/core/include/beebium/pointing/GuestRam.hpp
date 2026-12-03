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

#ifndef BEEBIUM_POINTING_GUEST_RAM_HPP
#define BEEBIUM_POINTING_GUEST_RAM_HPP

#include "../MemoryRegion.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace beebium {

// Every byte of a machine's RAM, wherever it is paged, as one run of offsets.
// Reading it has no side effects.
class GuestRam {
public:
    struct Address {
        std::string region;
        uint32_t address;
    };

    virtual ~GuestRam() = default;

    virtual size_t size() const = 0;
    virtual uint8_t byte(size_t offset) const = 0;
    virtual void copy_to(std::vector<uint8_t>& bytes) const = 0;

    virtual Address address_of(size_t offset) const = 0;
    virtual std::optional<size_t> offset_of(std::string_view region, uint32_t address) const = 0;

    int word(size_t offset) const { return byte(offset) | (byte(offset + 1) << 8); }
};

// A machine's own: the regions its debugger can write. For the emulation
// thread.
template<typename Memory>
class MachineRam final : public GuestRam {
public:
    explicit MachineRam(const Memory& memory) : memory_(memory) {
        for (const auto& region : memory.get_memory_regions()) {
            if (!has_flag(region.flags, RegionFlags::Writable)) continue;
            regions_.push_back({region.name, region.base_address, region.size, size_});
            size_ += region.size;
        }
    }

    size_t size() const override { return size_; }

    uint8_t byte(size_t offset) const override {
        const auto& region = region_at(offset);
        return memory_.peek_region(region.name, address_in(region, offset));
    }

    void copy_to(std::vector<uint8_t>& bytes) const override {
        bytes.clear();
        bytes.reserve(size_);
        for (const auto& region : regions_) {
            for (uint32_t i = 0; i < region.size; ++i) {
                bytes.push_back(memory_.peek_region(region.name, region.base_address + i));
            }
        }
    }

    Address address_of(size_t offset) const override {
        const auto& region = region_at(offset);
        return {std::string(region.name), address_in(region, offset)};
    }

    std::optional<size_t> offset_of(std::string_view name, uint32_t address) const override {
        for (const auto& region : regions_) {
            if (region.name == name && address >= region.base_address &&
                address - region.base_address < region.size) {
                return region.offset + (address - region.base_address);
            }
        }
        return std::nullopt;
    }

private:
    struct Region {
        std::string_view name;
        uint32_t base_address;
        uint32_t size;
        size_t offset;
    };

    const Region& region_at(size_t offset) const {
        return *std::prev(std::find_if(regions_.begin(), regions_.end(),
                                       [&](const Region& r) { return r.offset > offset; }));
    }
    static uint32_t address_in(const Region& region, size_t offset) {
        return region.base_address + static_cast<uint32_t>(offset - region.offset);
    }

    const Memory& memory_;
    std::vector<Region> regions_;
    size_t size_ = 0;
};

}  // namespace beebium

#endif  // BEEBIUM_POINTING_GUEST_RAM_HPP
