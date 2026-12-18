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

// The board's memory map (Board.hpp). The decode equations are design 3.3, repeated here as code:
//
//   RAM    = not A23 and not BOOTING
//   ROM    = not A19 and (A23 or BOOTING)
//   CONFIG = A23 and A19 and not A18 and read
//   TUBE   = A23 and A19 and A18 and ST3
//
// A20 to A22 are ignored, so RAM repeats through the bottom 8 MB and the top megabyte's devices
// repeat from 800000 up; the Tube decodes A1 to A3 only, so its 16 bytes repeat through 256 KB. The
// four equations are mutually exclusive (RAM needs not A23, the others A23 or, for ROM, not A19),
// so decode returns exactly one device or None.

#include "Board.hpp"

#include <algorithm>
#include <fstream>

namespace {
// A power of two at least as large as the fitted RAM, so that `& (bytes - 1)` wraps the address:
// the fitted sizes 128, 256, 512 and 1024 KB are all powers of two already.
uint32_t fitted_from_kbytes(int kbytes) { return static_cast<uint32_t>(kbytes) * 1024u; }
}  // namespace

Board::Board(const Options& options, TubePort& tube)
    : opt_(options), tube_(tube), fitted_bytes_(fitted_from_kbytes(options.ram_kbytes)) {
    ram_.assign(fitted_bytes_, 0);
    reset();
}

bool Board::load_rom() { return load_rom(opt_.rom); }

bool Board::load_rom(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::vector<uint8_t> image((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (image.size() != kRomBytes) return false;
    rom_ = std::move(image);
    return true;
}

void Board::power_on() {
    std::fill(ram_.begin(), ram_.end(), uint8_t{0});
    reset();
}

// A reset sets the boot latch again (RSTO sets it [T]); DRAM keeps its contents, so RAM is not
// cleared here.
void Board::reset() { boot_latch_ = true; }

Board::Decoded Board::decode(uint32_t address, ns32k::BusStatus status, bool is_write) const {
    address &= ns32k::kAddressMask;
    const bool a23 = (address >> 23) & 1;
    const bool a19 = (address >> 19) & 1;
    const bool a18 = (address >> 18) & 1;
    const bool read = !is_write;
    const bool st3 = ns32k::st3(status);

    if (!a23 && !boot_latch_) return {Device::Ram, ram_offset(address)};
    // While booting, RAM is off and the ROM answers wherever A19 is low, so the CPU finds the ROM at
    // address 0; the whole 32 KB image repeats, the 4 KB is not repeated on its own [R].
    if (!a19 && (a23 || boot_latch_)) return {Device::Rom, address & (kRomBytes - 1)};
    if (a23 && a19 && !a18 && read) return {Device::Config, 0};
    // The acknowledge cycles (InterruptAcknowledge, EndOfInterrupt) have ST3 low, so although their
    // address is in the Tube's area the Tube is not selected [T]; st3() makes them fall through here.
    if (a23 && a19 && a18 && st3) return {Device::Tube, static_cast<uint32_t>(tube_register(address))};
    return {Device::None, 0};
}

ns32k::CycleTraits Board::traits(uint32_t address, ns32k::BusStatus status, bool is_write) const {
    ns32k::CycleTraits t;
    if (decode(address, status, is_write).device == Device::Tube) {
        // A Tube access is time-ordered: its register acts when the strobe ends, so the core must
        // perform it at or before the batch's deadline (design 3.6). It costs the read penalty
        // beyond a RAM cycle: at least 1.7 clocks measured for a read, cause unknown [M]; writes
        // were not measured and are given the same by guess [G]. The option turns it off (0).
        t.is_time_ordered = true;
        t.extra_clocks = static_cast<uint8_t>(opt_.tube_read_penalty);
    }
    return t;
}

uint16_t Board::read(const ns32k::BusCycle& cycle) {
    const uint16_t value = read_device(cycle);
    if (data_watch_ && ns32k::st3(cycle.status)) data_watch_->data_cycle(cycle, value);
    return value;
}

uint16_t Board::read_device(const ns32k::BusCycle& cycle) {
    const Decoded d = decode(cycle.address, cycle.status, false);
    const uint32_t hi = (opt_.undriven_byte << 8);
    switch (d.device) {
        case Device::Ram: {
            const uint8_t low = ram_[d.offset];
            if (cycle.size == 1) return low;
            return static_cast<uint16_t>((ram_[(d.offset + 1) & (fitted_bytes_ - 1)] << 8) | low);
        }
        case Device::Rom: {
            const uint8_t low = rom_.empty() ? opt_.undriven_byte : rom_[d.offset];
            if (cycle.size == 1) return low;
            const uint8_t high = rom_.empty() ? opt_.undriven_byte : rom_[(d.offset + 1) & (kRomBytes - 1)];
            return static_cast<uint16_t>((high << 8) | low);
        }
        case Device::Config: {
            // The links drive AD0 and AD1 only; the rest of the byte, and the high byte of a word,
            // are undriven [T].
            if (cycle.size == 1) return config_byte();
            return static_cast<uint16_t>(hi | config_byte());
        }
        case Device::Tube:
            return read_tube(cycle, static_cast<int>(d.offset));
        case Device::None:
            return undriven_word(cycle.size);
    }
    return undriven_word(cycle.size);
}

void Board::write(const ns32k::BusCycle& cycle, uint16_t value) {
    // Decode with the boot latch as it stands for this cycle, then clear it: any CPU write clears
    // the latch [R]. Pandora's clearing write (MOVQB 0, @H'F90000) is aimed at the links, which
    // ignore writes, so whether the clearing cycle is decoded before or after makes no difference
    // for it; a first write aimed at RAM is decoded while still booting, so it is not stored. The
    // real board never settled this -- whether a first write aimed at RAM is stored is listed as
    // not known (acorn-32016-coprocessor.md section 11) -- and Pandora's first write goes to
    // F90000, so nothing depends on it; the overlay-faithful choice is taken [UNKNOWN].
    const Decoded d = decode(cycle.address, cycle.status, true);
    switch (d.device) {
        case Device::Ram:
            ram_[d.offset] = static_cast<uint8_t>(value & 0xFF);
            if (cycle.size == 2) ram_[(d.offset + 1) & (fitted_bytes_ - 1)] = static_cast<uint8_t>(value >> 8);
            break;
        case Device::Rom:     // The ROM ignores writes.
        case Device::Config:  // The links ignore writes [T].
        case Device::None:    // Undriven: nothing answers.
            break;
        case Device::Tube:
            write_tube(cycle, static_cast<int>(d.offset), value);
            break;
    }
    boot_latch_ = false;
    if (data_watch_ && ns32k::st3(cycle.status)) data_watch_->data_cycle(cycle, value);
}

void Board::fetch(uint32_t address, std::span<uint8_t> bytes) const {
    for (size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = fetch_byte((address + static_cast<uint32_t>(i)) & ns32k::kAddressMask);
    }
}

uint8_t Board::fetch_byte(uint32_t address) const {
    // An instruction fetch is a read with ST3 high; the boot overlay applies through decode. It
    // must have no side effect, so a fetch from the Tube window reads undriven, strobing nothing.
    const Decoded d = decode(address, ns32k::BusStatus::SequentialFetch, false);
    switch (d.device) {
        case Device::Ram: return ram_[d.offset];
        case Device::Rom: return rom_.empty() ? opt_.undriven_byte : rom_[d.offset];
        case Device::Config: return config_byte();
        case Device::Tube:
        case Device::None: return opt_.undriven_byte;
    }
    return opt_.undriven_byte;
}

uint8_t Board::peek(uint32_t address) const {
    const Decoded d = decode(address, ns32k::BusStatus::Data, false);
    switch (d.device) {
        case Device::Ram: return ram_[d.offset];
        case Device::Rom: return rom_.empty() ? opt_.undriven_byte : rom_[d.offset];
        case Device::Config: return config_byte();
        case Device::Tube: return tube_.peek(static_cast<int>(d.offset));
        case Device::None: return opt_.undriven_byte;
    }
    return opt_.undriven_byte;
}

bool Board::poke(uint32_t address, uint8_t value) {
    // A data write with the latch as it stands, but with no timing and without clearing the latch:
    // the debugger must change nothing but the one byte. RAM only; everything else refuses.
    if (decode(address, ns32k::BusStatus::Data, true).device != Device::Ram) return false;
    ram_[ram_offset(address)] = value;
    return true;
}

uint8_t Board::config_byte() const {
    uint8_t byte = static_cast<uint8_t>(opt_.undriven_byte & ~uint8_t{0x03});
    if (kLinkFpu) byte |= 0x01;
    if (kLinkMmu) byte |= 0x02;
    return byte;
}

uint16_t Board::read_tube(const ns32k::BusCycle& cycle, int reg) {
    // The Tube's chip select ignores A0 and HBE, so an odd address still strobes the register below
    // it; the register always acts [T]. On an even address the Tube drives the low lane (AD0 to
    // AD7); on an odd one the CPU reads the undriven high lane instead, though the register was
    // still strobed [I]. A word read gives the register in the low byte and an undriven high byte.
    const uint8_t driven = tube_.read(reg);
    if (tube_observer_) tube_observer_(cycle.clock);
    const bool even = (cycle.address & 1) == 0;
    const uint8_t low = even ? driven : opt_.undriven_byte;
    if (cycle.size == 1) return low;
    return static_cast<uint16_t>((opt_.undriven_byte << 8) | low);
}

void Board::write_tube(const ns32k::BusCycle& cycle, int reg, uint16_t value) {
    // The register is strobed whatever A0 is [T]; the byte written is the low, right-justified lane
    // the interface gives us. A word write drives the register from the low byte; the high byte goes
    // nowhere (the Tube has no AD8 to AD15).
    tube_.write(reg, static_cast<uint8_t>(value & 0xFF));
    if (tube_observer_) tube_observer_(cycle.clock);
}

uint16_t Board::undriven_word(uint8_t size) const {
    if (size == 1) return opt_.undriven_byte;
    return static_cast<uint16_t>((opt_.undriven_byte << 8) | opt_.undriven_byte);
}
