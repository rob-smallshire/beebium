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

#pragma once

#include "../BankBinding.hpp"
#include "EmptySlot.hpp"
#include "PalpromCarrier.hpp"
#include <array>
#include <cstdint>
#include <tuple>
#include <utility>

namespace beebium {

// BankedMemory: 16 ROM/RAM banks with compile-time typed devices and
// runtime bank selection via ROMSEL.
//
// Design:
// - Slot contents are configured at compile time (design-time configuration)
// - Bank selection (ROMSEL) is runtime, using function pointer dispatch
// - Unpopulated banks automatically return 0xFF (empty slot behavior)
// - Supports recursive composition: any MemoryMappedDevice can be a bank,
//   including nested MemoryMaps (e.g., PALPROM = PAL overlaying ROM)
//
// Usage:
//   Rom<16384> basic_rom, dfs_rom;
//   Ram<16384> sideways_ram;
//
//   BankedMemory sideways{
//       make_bank<0>(basic_rom),
//       make_bank<1>(dfs_rom),
//       make_bank<4>(sideways_ram)
//   };
//
//   sideways.select_bank(0);
//   uint8_t byte = sideways.read(0x0000);  // Reads from basic_rom
//
template<typename... BankBindings>
class BankedMemory {
    static_assert(sizeof...(BankBindings) <= 16, "Maximum 16 banks allowed");

    std::tuple<BankBindings...> bindings_;
    uint8_t selected_bank_ = 0;

    // Function pointer types for dispatch
    using ReadFn = uint8_t (*)(const void*, uint16_t);
    using WriteFn = void (*)(void*, uint16_t, uint8_t);
    using CarrierFn = const PalpromCarrier* (*)(const void*);

    // Dispatch tables and device pointers for all 16 banks
    std::array<ReadFn, 16> read_table_{};
    std::array<ReadFn, 16> peek_table_{};
    std::array<WriteFn, 16> write_table_{};
    std::array<CarrierFn, 16> carrier_table_{};
    std::array<void*, 16> device_ptrs_{};

    // Empty slot handlers
    static uint8_t empty_read(const void*, uint16_t) { return 0xFF; }
    static void empty_write(void*, uint16_t, uint8_t) {}
    static const PalpromCarrier* no_carrier(const void*) { return nullptr; }

    // A device's PALPROM carrier, where it is a slot that can hold one.
    template<typename DeviceType>
    static const PalpromCarrier* device_carrier(const void* ptr) {
        const auto* device = static_cast<const DeviceType*>(ptr);
        if constexpr (requires { device->carrier().get(); }) {
            return device->carrier().get();
        } else {
            return nullptr;
        }
    }

    // A device's read for inspection: its peek where it has one (a slot
    // holding a PALPROM carrier switches on read, not on peek), else read.
    template<typename DeviceType>
    static uint8_t device_peek(const void* ptr, uint16_t offset) {
        const auto* device = static_cast<const DeviceType*>(ptr);
        if constexpr (requires { device->peek(offset); }) {
            return device->peek(offset);
        } else {
            return device->read(offset);
        }
    }

public:
    static constexpr size_t num_banks = 16;
    static constexpr size_t bank_size = 16384;

    explicit BankedMemory(BankBindings... bindings)
        : bindings_{std::move(bindings)...}
    {
        // Initialize all 16 banks to empty
        for (size_t i = 0; i < 16; ++i) {
            read_table_[i] = empty_read;
            peek_table_[i] = empty_read;
            carrier_table_[i] = no_carrier;
            write_table_[i] = empty_write;
            device_ptrs_[i] = nullptr;
        }

        // Override with provided bindings
        init_banks(std::make_index_sequence<sizeof...(BankBindings)>{});
    }

    // MemoryMappedDevice interface
    uint8_t read(uint16_t offset) const {
        return read_table_[selected_bank_](device_ptrs_[selected_bank_], offset);
    }

    // A read for inspection, switching nothing (MemoryMap's peek).
    uint8_t peek(uint16_t offset) const {
        return peek_table_[selected_bank_](device_ptrs_[selected_bank_], offset);
    }

    void write(uint16_t offset, uint8_t value) {
        write_table_[selected_bank_](device_ptrs_[selected_bank_], offset, value);
    }

    // Bank selection (via ROMSEL)
    uint8_t selected_bank() const { return selected_bank_; }

    void select_bank(uint8_t bank) {
        selected_bank_ = bank & 0x0F;  // Mask to 0-15
    }

    // Check if a bank is populated (not empty)
    bool is_bank_populated(uint8_t bank) const {
        return bank < 16 && device_ptrs_[bank] != nullptr;
    }

    // Trait used by SidewaysService to detect that this device exposes
    // peek_bank() and the rest of the BankedMemory interface. B+ wiring
    // does alias ROM sockets to a pair of logical slots (IC71 -> 14/15 or
    // 0/1, IC68 -> 10/11, etc.) so this is true; the value is otherwise
    // unused by gRPC code on machines that pick this device.
    static constexpr bool has_aliasing = true;

    // Drop a bank's binding so it behaves as an empty slot (reads return
    // 0xFF, writes are ignored). Used by hardware policies whose physical
    // wiring depends on motherboard link state -- e.g. on the Model B+
    // link S13 selects which slot pair the IC71 (BASIC) socket responds
    // to, leaving the other pair electrically dead. The default
    // constructor binds every slot listed in the BankBindings template
    // pack; calling unbind_bank() at start-up applies the link state.
    void unbind_bank(uint8_t bank) {
        if (bank < 16) {
            read_table_[bank] = empty_read;
            peek_table_[bank] = empty_read;
            carrier_table_[bank] = no_carrier;
            write_table_[bank] = empty_write;
            device_ptrs_[bank] = nullptr;
        }
    }

    // Late-bind a bank to a device at run-time. Used by hardware policies
    // that need link-driven binding choices for slots that the template
    // pack can't resolve at construction (e.g. Model B+ 128K, where the
    // pair opposite IC71 hosts sideways RAM and the pair under IC71 hosts
    // BASIC - which pair is which is decided by link S13 at startup).
    //
    // Like unbind_bank, this is intended to be called once during start-
    // up; the typical pattern is to construct BankedMemory with the
    // bindings that are fixed regardless of link state, then run
    // rebind_bank() for each link-dependent slot before the BBC starts
    // executing.
    template<typename DeviceType>
    void rebind_bank(uint8_t bank, DeviceType& device) {
        if (bank >= 16) return;
        device_ptrs_[bank] = &device;
        read_table_[bank] = [](const void* ptr, uint16_t offset) -> uint8_t {
            return static_cast<const DeviceType*>(ptr)->read(offset);
        };
        peek_table_[bank] = &device_peek<DeviceType>;
        carrier_table_[bank] = &device_carrier<DeviceType>;
        write_table_[bank] = [](void* ptr, uint16_t offset, uint8_t value) {
            static_cast<DeviceType*>(ptr)->write(offset, value);
        };
    }

    // Direct bank access for debugger - side-effect free read
    uint8_t peek_bank(uint8_t bank, uint16_t offset) const {
        if (bank >= 16 || device_ptrs_[bank] == nullptr) return 0xFF;
        return peek_table_[bank](device_ptrs_[bank], offset);
    }

    // The PALPROM carrier answering on a bank, or nullptr.
    const PalpromCarrier* carrier_at(uint8_t bank) const {
        if (bank >= 16 || device_ptrs_[bank] == nullptr) return nullptr;
        return carrier_table_[bank](device_ptrs_[bank]);
    }

    // Direct bank access - normal read (may have side effects for exotic devices)
    uint8_t read_bank(uint8_t bank, uint16_t offset) {
        if (bank >= 16 || device_ptrs_[bank] == nullptr) return 0xFF;
        return read_table_[bank](device_ptrs_[bank], offset);
    }

    // Direct bank access - write
    void write_bank(uint8_t bank, uint16_t offset, uint8_t value) {
        if (bank >= 16 || device_ptrs_[bank] == nullptr) return;
        write_table_[bank](device_ptrs_[bank], offset, value);
    }

private:
    template<size_t... Is>
    void init_banks(std::index_sequence<Is...>) {
        (init_bank<Is>(), ...);
    }

    template<size_t I>
    void init_bank() {
        auto& binding = std::get<I>(bindings_);
        constexpr size_t bank_idx = std::decay_t<decltype(binding)>::bank_index;

        using DeviceType = typename std::decay_t<decltype(binding)>::device_type;

        device_ptrs_[bank_idx] = &binding.device;

        read_table_[bank_idx] = [](const void* ptr, uint16_t offset) -> uint8_t {
            return static_cast<const DeviceType*>(ptr)->read(offset);
        };
        peek_table_[bank_idx] = &device_peek<DeviceType>;
        carrier_table_[bank_idx] = &device_carrier<DeviceType>;

        write_table_[bank_idx] = [](void* ptr, uint16_t offset, uint8_t value) {
            static_cast<DeviceType*>(ptr)->write(offset, value);
        };
    }
};

// Deduction guide
template<typename... BankBindings>
BankedMemory(BankBindings...) -> BankedMemory<BankBindings...>;

// Type alias for BBC Micro's standard 16-bank configuration (empty by default)
// Note: For a configured system, use explicit template instantiation with make_bank()
using SidewaysMemory = BankedMemory<>;

} // namespace beebium
