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

// AcwBoard (AcwBoard.hpp): the Workstation board's decoding and its devices.

#include "AcwBoard.hpp"

#include <algorithm>

AcwBoard::AcwBoard(const AcwOptions& options, TubePort& tube) : opt_(options), tube_(tube) {
    ram_.assign(opt_.ram_bytes(), 0);
    reset();
}

// The clock, the core's bus timing (refresh link S12 and wait link MLW1A, AcwOptions.hpp) and the
// chips' switches, with the FPU present as link S1 says.
BoardProfile AcwBoard::profile() const {
    const ns32k::BoardTiming timing{opt_.refresh_clocks, opt_.wait_states()};
    return {opt_.clock_mhz, timing, opt_.cpu_options((opt_.links & 0x01) != 0)};
}

void AcwBoard::power_on() {
    std::fill(ram_.begin(), ram_.end(), uint8_t{0});
    reset();
}

// The Tube's PRST sets the boot latch, as on the co-processor; DRAM keeps its contents [T; e].
void AcwBoard::reset() { boot_latch_ = true; }

AcwBoard::Decoded AcwBoard::decode(uint32_t address, ns32k::BusStatus status, bool is_write) const {
    (void)status;  // No ST3 in this board's decoding [T; section e].
    address &= ns32k::kAddressMask;
    // While booting, IC5 selects the ROM whatever the address [T; section a]. What else answers
    // there at the same time is not worked out; Pandora runs one instruction at 0 and then writes,
    // so the ROM alone is taken.
    if (boot_latch_) return {Device::Rom, address & (kRomBytes - 1)};
    if (address < kRamLimit) {
        if (address < opt_.ram_bytes()) return {Device::Ram, address};
        return {Device::EmptyBank, 0};
    }
    if ((address >> 20) != 0xF) return {Device::None, 0};
    switch ((address >> 16) & 7) {
        case 0: return {Device::Rom, address & (kRomBytes - 1)};
        case 1: return is_write ? Decoded{Device::None, 0} : Decoded{Device::Config, 0};
        case 7: return {Device::Tube, static_cast<uint32_t>(tube_register(address))};
        default: return {Device::None, 0};  // IC7's Y2 to Y6, marked NC.
    }
}

ns32k::CycleTraits AcwBoard::traits(uint32_t address, ns32k::BusStatus status, bool is_write) const {
    ns32k::CycleTraits t;
    if (decode(address, status, is_write).device == Device::Tube) {
        // Time-ordered, as on the co-processor: the register acts when the strobe ends (design 3.6).
        // The acknowledge cycles are Tube cycles here too.
        t.is_time_ordered = true;
        t.extra_clocks = static_cast<uint8_t>(opt_.tube_access_clocks());
    }
    return t;
}

uint8_t AcwBoard::memory_byte(const Decoded& d) const {
    switch (d.device) {
        case Device::Ram: return ram_[d.offset];
        case Device::EmptyBank: return opt_.empty_bank_byte;
        case Device::Rom: return rom().empty() ? opt_.undriven_byte : rom()[d.offset];
        case Device::Config: return config_byte();
        case Device::Tube:
        case Device::None: break;
    }
    return opt_.undriven_byte;
}

uint16_t AcwBoard::read(const ns32k::BusCycle& cycle) {
    const uint32_t address = cycle.address & ns32k::kAddressMask;
    const Decoded d = decode(address, cycle.status, false);
    uint16_t value = 0;
    if (d.device == Device::Tube) {
        value = read_tube(cycle, static_cast<int>(d.offset));
    } else if (d.device == Device::Config) {
        // The links drive AD0 to AD7; the high byte of a word is undriven [T; section e].
        value = cycle.size == 1 ? config_byte() : static_cast<uint16_t>((opt_.undriven_byte << 8) | config_byte());
    } else {
        value = memory_byte(d);
        if (cycle.size == 2) {
            const uint32_t next = (address + 1) & ns32k::kAddressMask;
            value = static_cast<uint16_t>(value | (memory_byte(decode(next, cycle.status, false)) << 8));
        }
    }
    if (data_watch() && ns32k::st3(cycle.status)) data_watch()->data_cycle(cycle, value);
    return value;
}

void AcwBoard::write(const ns32k::BusCycle& cycle, uint16_t value) {
    // Decoded with the boot latch as it stands, then the latch is cleared by any CPU write, as on
    // the co-processor. Whether a first write aimed at RAM is stored is not known; Pandora's first
    // write goes to F90000 [section a].
    const uint32_t address = cycle.address & ns32k::kAddressMask;
    const Decoded d = decode(address, cycle.status, true);
    switch (d.device) {
        case Device::Ram:
            ram_[d.offset] = static_cast<uint8_t>(value & 0xFF);
            if (cycle.size == 2 && d.offset + 1 < ram_.size()) ram_[d.offset + 1] = static_cast<uint8_t>(value >> 8);
            break;
        case Device::Tube:
            tube_.write(static_cast<int>(d.offset), static_cast<uint8_t>(value & 0xFF));
            tube_accessed(cycle.clock);
            break;
        case Device::EmptyBank:  // Lost: no chips.
        case Device::Rom:
        case Device::Config:
        case Device::None:
            break;
    }
    boot_latch_ = false;
    if (data_watch() && ns32k::st3(cycle.status)) data_watch()->data_cycle(cycle, value);
}

void AcwBoard::fetch(uint32_t address, std::span<uint8_t> bytes) const {
    // A fetch has no side effect, so the Tube window reads undriven, strobing nothing.
    for (size_t i = 0; i < bytes.size(); ++i) {
        const uint32_t at = (address + static_cast<uint32_t>(i)) & ns32k::kAddressMask;
        bytes[i] = memory_byte(decode(at, ns32k::BusStatus::SequentialFetch, false));
    }
}

uint8_t AcwBoard::peek(uint32_t address) const {
    address &= ns32k::kAddressMask;
    const Decoded d = decode(address, ns32k::BusStatus::Data, false);
    if (d.device == Device::Tube) return tube_.peek(static_cast<int>(d.offset));
    return memory_byte(d);
}

bool AcwBoard::poke(uint32_t address, uint8_t value) {
    address &= ns32k::kAddressMask;
    const Decoded d = decode(address, ns32k::BusStatus::Data, true);
    if (d.device != Device::Ram) return false;
    ram_[d.offset] = value;
    return true;
}

uint16_t AcwBoard::read_tube(const ns32k::BusCycle& cycle, int reg) {
    // The lane rules are the co-processor's, the Tube sitting on AD0 to AD7 of the processor bus
    // [T; section c]: an odd address strobes the register below it and reads the undriven high
    // lane; a word gives the register in the low byte.
    const uint8_t driven = tube_.read(reg);
    tube_accessed(cycle.clock);
    const bool even = (cycle.address & 1) == 0;
    const uint8_t low = even ? driven : opt_.undriven_byte;
    if (cycle.size == 1) return low;
    return static_cast<uint16_t>((opt_.undriven_byte << 8) | low);
}
