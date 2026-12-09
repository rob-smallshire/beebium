// Copyright 2026 James Sargent <acheton1984@letterboxes.org>
//
// This file is part of AESulator, a plugin for Beebium.
//
// AESulator is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. AESulator is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with AESulator.
// If not, see <https://www.gnu.org/licenses/>.

// AESulator: the Acorn ARM Evaluation System, a Beebium plugin.
// AesMemory.cpp, the board's memory map, ROM swap and Tube addresses
// version 2.3.1, 9 December 2026.

// AesMemory: the board's memory and I/O as the ARM core sees it, through ArmBus (the core's
// interface to memory, ArmCore.hpp). Every access the core makes comes here, goes to RAM, the ROM,
// the Tube or nowhere by its address, and is passed to AesTiming (the board's clock) to be costed.
//
// The map. Address bits A25 and A24 pick one of four regions:
//   &0000000  RAM, repeating every 4 MB, with 2 MB fitted as with 4. After reset the ROM answers reads here
//             instead, until the first write of any kind (the boot latch, boot.latch), so that the
//             ARM can start from address 0.
//   &1000000  the Tube's eight registers, repeating every 32 bytes up to &17FFFFF; nothing
//             answers above, and a read there sees the bus's last word.
//   &2000000  region 10: nothing answers; a read sees the bus's last word, a write is lost.
//   &3000000  the 16 KB Executive ROM, repeating every 16 KB.
//
// Lanes. The 32-bit data bus is four lanes, each one byte wide: lane 0 is bits 0-7 and carries
// the byte whose address ends in binary 00, lane 1 bits 8-15 (01), lane 2 bits 16-23 (10), lane 3
// bits 24-31 (11). A byte access uses the lane its address selects. A device only one byte wide,
// such as the Tube chip, answers on lane 0 alone, and the other lanes are undriven: they keep the
// bus's last word, as the real AES showed (test 35). Every other read nothing answers sees it too.

#include "AesMemory.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>

namespace {

// Address masks: 1 MB; the ARM's 26 address bits; the offset within a region; the Tube region's
// upper half.
const uint32_t kMb = 0x100000;
const uint32_t kAddress = 0x03FFFFFF;
const uint32_t kRegion = 0x00FFFFFF;
const uint32_t kUpperHalf = 0x00800000;
// The Tube's registers and the ROM, at the addresses the Executive uses for them.
const uint32_t kTube = 0x01000000, kTubeBytes = 32;
const uint32_t kRom = 0x03000000;

// Which of the Tube's eight registers an address picks: address bits A2-A4.
int tube_register(uint32_t addr) { return (addr >> 2) & 7; }

// A word from a byte image, lowest address in the low byte (lane 0; see the map).
uint32_t word_at(const std::vector<uint8_t>& bytes, uint32_t at) {
    return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | uint32_t(bytes[at + 3]) << 24;
}

}  // namespace

// The emulator's RAM array is 4 MB whatever the machine has, so every RAM address the board can
// produce lands inside it and none needs checking against its size. The ram setting says how much
// is fitted (2 or 4 MB); the rest behaves as missing RAM. Anything but 2 or 4 is a programming
// error, stopped here.
AesMemory::AesMemory(const AesOptions& options, AesTiming& timing, TubePort& tube)
    : opt_(options), timing_(timing), tube_(tube), ram_(4 * kMb), rom_(kRomBytes) {
    const int mb = opt_.ram;
    if (mb != 2 && mb != 4) throw std::invalid_argument("ram: 2 or 4");
    fitted_bytes_ = uint32_t(mb) * kMb;
    power_on();
}

// Reads the ROM image from the file the rom setting names; none is built in.
bool AesMemory::load_rom() { return load_rom(opt_.rom); }

// Reads a ROM image from `path`. False if it is missing, is not a regular file (a folder, say),
// cannot be read, or is not exactly 16 KB, so that the caller can say why the machine did not
// start; the old image is then kept. It never throws: the C++ library may report a failed read by
// throwing (libstdc++ does, reading a folder), and the caller's message is what the user should see.
bool AesMemory::load_rom(const std::string& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return false;
    const uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size != kRomBytes) return false;
    std::vector<uint8_t> image(kRomBytes);
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file.read(reinterpret_cast<char*>(image.data()), std::streamsize(kRomBytes))) return false;
    } catch (const std::ios_base::failure&) {
        return false;
    }
    rom_ = image;
    return true;
}

// Power-on: fills RAM, then resets. By ram.power_on, RAM is filled with zeros, the default, an
// emulator aid, not hardware; or with random bytes from a fixed seed, so that two runs can be
// compared.
void AesMemory::power_on() {
    if (opt_.ram_power_on == AesOptions::RamPowerOn::Random) {
        std::mt19937 random(1);
        for (uint8_t& byte : ram_) byte = uint8_t(random());
    } else {
        std::fill(ram_.begin(), ram_.end(), 0);
    }
    reset();
}

// Reset: sets the boot latch again, so that the ROM answers at address 0, and turns abort strict
// back to lax, because the Executive's start-up probes memory in privileged modes and would
// otherwise be aborted.
void AesMemory::reset() {
    boot_latch_ = true;
    strict_on_ = false;
}

// Where a region-00 address lands in RAM: address bits A20 and A21 pick the 1 MB bank and A22 and
// A23 are ignored, so RAM repeats every 4 MB. An address in a bank that is not fitted (bank 2 or 3
// on a 2 MB board) comes back marked unfitted: it is no repeat of banks 0 and 1. Decided by the
// real AES: test 4 part 1 on 4 MB (15 Nov 2026), and test 37 on 2 MB, banks 0 and 1 at +4, +8 and
// +12 MB, nothing at +2, +3, +6 or +7 MB (docs/arm1-and-aes.md, B7; was ram.repeat).
AesMemory::Target AesMemory::ram_target(uint32_t addr) const {
    const uint32_t offset = addr & (4 * kMb - 1);
    if (offset < fitted_bytes_) return {Kind::Ram, offset, true};
    return {Kind::Ram, offset, false};
}

// Where an address lands in the ROM: only its low 14 bits count, so the ROM repeats every 16 KB.
AesMemory::Target AesMemory::rom_target(uint32_t addr) {
    return {Kind::Rom, (addr & kRegion) & (kRomBytes - 1), true};
}

// Whether an address is outside abort strict's map. abort strict is an emulator aid, not
// hardware: it helps find program faults by allowing only fitted RAM, the Tube's 32 bytes and
// the 16 KB ROM; every repeat counts as outside.
bool AesMemory::outside_strict_map(uint32_t addr) const {
    const bool in_ram = addr < fitted_bytes_;
    const bool in_tube_regs = addr >= kTube && addr < kTube + kTubeBytes;
    const bool in_rom = addr >= kRom && addr < kRom + kRomBytes;
    return !in_ram && !in_tube_regs && !in_rom;
}

// Sends an address to the device that answers it, by the map. `for_write` matters because the boot
// latch sends reads and writes at low addresses to different places.
AesMemory::Target AesMemory::decode(uint32_t addr, bool for_write) const {
    addr &= kAddress;
    // Under abort strict, once checking has started, an address outside its map reaches nothing.
    if (strict_on_ && outside_strict_map(addr)) {
        return {Kind::Empty, addr, false};
    }
    switch (addr >> 24) {
        case 0:
            // While the boot latch is set, reads get the ROM; a write goes to RAM, and clears the
            // latch (note_write).
            return boot_latch_ && !for_write ? rom_target(addr) : ram_target(addr);
        case 1:
            // The Tube answers only in the region's lower half; in the upper half the access
            // still counts as a Tube cycle but nothing answers. Decided by the real AES, test 35's
            // U1 (docs/arm1-and-aes.md, B17; was tube.addr_decode).
            return {Kind::Tube, addr, !(addr & kUpperHalf)};
        case 2:
            // Region 10 reaches nothing, read or write. A write there is lost: decided by the
            // real AES, test 31 (docs/arm1-and-aes.md, B8; was region10.write).
            return {Kind::Region10, addr, false};
        default:
            return rom_target(addr);
    }
}

// Which price AesTiming charges for a cycle, by where it went.
AesTiming::Place AesMemory::place_of(const Target& target, uint32_t addr) const {
    using Place = AesTiming::Place;
    // While the boot latch is set, every cycle with address bit A24 clear (region 00 and region 10)
    // is priced as a ROM cycle, writes included.
    if (boot_latch_ && !(addr & kA24)) return Place::Rom;
    // Every RAM bank is priced the same.
    if (target.kind == Kind::Ram) return Place::Ram;
    if (target.kind == Kind::Rom) return Place::Rom;
    if (target.kind == Kind::Tube) return Place::Tube;
    return Place::Nothing;
}

// The common part of every read and write: has the cycle costed, and raises the abort line if
// this access should abort.
void AesMemory::note_cycle(const Target& target, uint32_t addr, bool seq) {
    timing_.memory_cycle(seq, place_of(target, addr), addr);

    // abort strict, once checking has started: an access outside its map aborts.
    if (target.kind == Kind::Empty) abort_line = true;
}

// Starts abort strict's checking at the first access the core makes in user mode. Until then
// everything is lax, so that the start-up and the Executive's memory probe, which run in
// privileged modes, are never aborted.
void AesMemory::watch_mode() {
    if (user_mode && opt_.abort == AesOptions::MachineAbort::Strict) strict_on_ = true;
}

// The start of every read: abort strict's check, the address decoded, the cycle costed.
AesMemory::Target AesMemory::start_read(uint32_t addr, bool seq) {
    watch_mode();
    const Target target = decode(addr, false);
    note_cycle(target, addr, seq);
    return target;
}

// Reads a Tube register: its byte on lane 0; the other lanes are undriven and keep the bus's last
// word, the ARM's latest fetch. Decided by the real AES, test 35's
// W1 (docs/arm1-and-aes.md, B2; was tube.width).
uint32_t AesMemory::tube_lanes(uint32_t addr) {
    return (last_bus_ & ~0xFFu) | tube_.read(tube_register(addr));
}

// The word a read sees from anything but the Tube, whose reads have a side effect and are made
// apart.
uint32_t AesMemory::read_lanes(const Target& target) const {
    const uint32_t at = target.offset & ~3u;
    if (target.kind == Kind::Ram && target.fitted) return word_at(ram_, at);
    if (target.kind == Kind::Rom && target.fitted) return word_at(rom_, at);
    // Anything else nothing answers, so nothing drives the bus, which keeps its last word, the
    // ARM's latest fetch. Decided by the real AES: region 10, test 25 and 15 Nov's test 4b
    // (docs/arm1-and-aes.md, B8); the Tube's upper half, test 35's U1; a missing RAM bank on a
    // 2 MB board, test 36's R2, R3 and B2 (B7; was ram.absent_bank). abort
    // strict's empty addresses, an emulator aid, read the same.
    return last_bus_;
}

// A word read, for ArmBus. A word access to the Tube is suspect (see suspect()).
uint32_t AesMemory::read_word(uint32_t addr, bool seq) {
    const Target target = start_read(addr, seq);
    uint32_t value;
    if (target.kind == Kind::Tube) suspect();
    if (target.kind == Kind::Tube && target.fitted) {
        // A word read of a Tube register: its byte on lane 0, the rest the bus's last word.
        value = tube_lanes(addr);
    } else {
        value = read_lanes(target);
    }
    // Remembered as the bus's last value, which an undriven read sees later.
    last_bus_ = value;
    return value;
}

// A byte read, for ArmBus: the word on the bus, then the lane the address selects (see the map).
// The Tube register is read whatever the address's low two bits, so a byte read from the Tube at
// an address not ending in 00 gets an undriven lane.
uint32_t AesMemory::read_byte(uint32_t addr, bool seq) {
    const Target target = start_read(addr, seq);
    const uint32_t word = target.kind == Kind::Tube && target.fitted ? tube_lanes(addr) : read_lanes(target);
    // Remembered as the bus's last value, which an undriven read sees later.
    last_bus_ = word;
    return (word >> (8 * (target.offset & 3))) & 0xFF;
}

// boot.latch: notes a write's effect on the boot latch, and marks a ROM write as suspect.
// AnyWrite, the default, clears the latch on any write, Tube and ROM included; RamWritesOnly only
// on a RAM write.
void AesMemory::note_write(const Target& target) {
    if (opt_.boot_latch == AesOptions::BootLatch::AnyWrite || target.kind == Kind::Ram) {
        boot_latch_ = false;
    }
    if (target.kind == Kind::Rom) suspect();
}

// The start of every write: abort strict's check, the address decoded, the cycle costed, the
// boot latch noted.
AesMemory::Target AesMemory::start_write(uint32_t addr, bool seq) {
    watch_mode();
    const Target target = decode(addr, true);
    note_cycle(target, addr, seq);
    note_write(target);
    return target;
}

// A word write, for ArmBus. Only a Tube register or fitted RAM keeps it; a write to unfitted RAM,
// the ROM, region 10 or an empty address is lost. A word access to the Tube is suspect.
void AesMemory::write_word(uint32_t addr, uint32_t value, bool seq) {
    const Target target = start_write(addr, seq);
    if (target.kind == Kind::Tube) {
        suspect();
        // A word write sends the value's low byte, on lane 0, to the register. Never tried on
        // the real AES (INF: the chip sees only D0-D7).
        if (target.fitted) tube_.write(tube_register(addr), uint8_t(value));
    } else if (target.kind == Kind::Ram && target.fitted) {
        // ram.absent_write: only fitted RAM keeps a write. Decided by the real AES: a write to a
        // missing bank is lost and lands nowhere else, test 36's W2 and W3.
        const uint32_t at = target.offset & ~3u;
        for (int i = 0; i < 4; i++) ram_[at + i] = uint8_t(value >> (8 * i));
    }
    // Remembered as the bus's last value, which an undriven read sees later.
    last_bus_ = value;
}

// A byte write, for ArmBus. Only a Tube register or fitted RAM keeps it, as for a word.
void AesMemory::write_byte(uint32_t addr, uint8_t value, bool seq) {
    const Target target = start_write(addr, seq);
    if (target.kind == Kind::Tube) {
        if (target.fitted) tube_.write(tube_register(addr), value);
    } else if (target.kind == Kind::Ram && target.fitted) {
        ram_[target.offset] = value;
    }
    // A byte write puts the byte on all four lanes; remembered as the bus's last value, which an
    // undriven read sees later.
    last_bus_ = value * 0x01010101u;
}

// An internal cycle, for ArmBus: it takes time like any other, and where its address points
// decides whether a refresh may start, so it is costed with its place.
void AesMemory::internal(uint32_t addr) {
    timing_.internal_cycle(place_of(decode(addr, false), addr), addr);
}

// The internal cycle after the data of a load into R15, for ArmBus: costed as any internal
// cycle, but marked: a refresh may start under it (AesTiming::internal_cycle).
void AesMemory::internal_load_pc(uint32_t addr) {
    timing_.internal_cycle(place_of(decode(addr, false), addr), addr, true);
}

// Notes a suspect access: a write to the ROM, or a word access to the Tube, which a program
// probably did not mean. By access.check, an emulator aid to help find program faults: Off does
// nothing; Log counts it; Abort counts it and aborts the access, unless the abort setting is off.
void AesMemory::suspect() {
    if (opt_.access_check == AesOptions::MachineCheck::Off) return;
    suspect_accesses_++;
    if (opt_.access_check == AesOptions::MachineCheck::Abort && !abort_tied()) abort_line = true;
}

// The debugger's look at one byte, as the core would read it, but with no time passing and
// nothing changed: the Tube chip is looked at, not read, because reading a Tube register takes its
// byte.
uint8_t AesMemory::peek(uint32_t addr) const {
    const Target target = decode(addr, false);
    const uint32_t lanes = target.kind == Kind::Tube && target.fitted
                               ? (last_bus_ & ~0xFFu) | tube_.peek(tube_register(addr))
                               : read_lanes(target);
    return (lanes >> (8 * (target.offset & 3))) & 0xFF;
}

// The debugger's write of one byte. Where the core's write would reach RAM, the byte goes there,
// with no time, no change to the latch and nothing on the bus. Anywhere else it is refused,
// because the ROM cannot be written and a write to a Tube register would act on the host's side.
bool AesMemory::poke(uint32_t addr, uint8_t value) {
    const Target target = decode(addr, true);
    if (target.kind != Kind::Ram || !target.fitted) return false;
    ram_[target.offset] = value;
    return true;
}
