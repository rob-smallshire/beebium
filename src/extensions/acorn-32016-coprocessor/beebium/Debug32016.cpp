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

// Debug32016 (Debug32016.hpp): the debugger's link to the NS32016.

#include "Debug32016.hpp"

#include <beebium/MemoryRegion.hpp>

#include <stdexcept>
#include <string>

namespace {
using beebium::cpu::RegisterRole;

// The debugger's memory regions, at the CPU's own addresses (one copy of each, though the board
// repeats them): RAM from 0, the links at F90000, the Tube's 16 bytes at FFFFF0, the ROM at F00000.
constexpr uint32_t kRomBase = 0xF00000, kLinksBase = 0xF90000, kTubeBase = 0xFFFFF0, kTubeBytes = 16;

RegisterRole role_of(ns32k::Register id) {
    switch (id) {
        case ns32k::Register::PC: return RegisterRole::ProgramCounter;
        case ns32k::Register::SP: return RegisterRole::StackPointer;
        case ns32k::Register::PSR: return RegisterRole::Flags;
        default: return RegisterRole::None;
    }
}

// The PSR's flag names, bit 0 first (design 3.8: C T L - - F Z N U S P I), to the register's width.
std::vector<std::string> psr_flags(uint8_t width_bits) {
    std::vector<std::string> names(width_bits);
    auto put = [&](uint32_t mask, const char* name) {
        for (uint8_t bit = 0; bit < width_bits; ++bit) {
            if (mask == (1u << bit)) names[bit] = name;
        }
    };
    put(ns32k::psr::C, "C"); put(ns32k::psr::T, "T"); put(ns32k::psr::L, "L");
    put(ns32k::psr::F, "F"); put(ns32k::psr::Z, "Z"); put(ns32k::psr::N, "N");
    put(ns32k::psr::U, "U"); put(ns32k::psr::S, "S"); put(ns32k::psr::P, "P");
    put(ns32k::psr::I, "I");
    return names;
}

beebium::cpu::CpuDescriptor describe() {
    beebium::cpu::CpuDescriptor d;
    d.family = "ns32016";
    d.address_bits = 24;
    d.little_endian = true;
    for (const ns32k::RegisterInfo& info : ns32k::registers()) {
        beebium::cpu::RegisterDescriptor reg;
        reg.name = std::string(info.name);
        reg.width_bits = info.width_bits;
        reg.role = role_of(info.id);
        if (info.id == ns32k::Register::PSR) reg.flag_names = psr_flags(info.width_bits);
        d.registers.push_back(std::move(reg));
    }
    d.signals = {"INT", "NMI"};
    return d;
}

}  // namespace

const beebium::cpu::CpuDescriptor& Debug32016::cpu_descriptor() const {
    static const beebium::cpu::CpuDescriptor d = describe();
    return d;
}

uint64_t Debug32016::register_value(size_t index) const {
    const auto regs = ns32k::registers();
    if (index >= regs.size()) return 0;
    return tube_.cpu().get(regs[index].id);
}

void Debug32016::set_register_value(size_t index, uint64_t value) {
    const auto regs = ns32k::registers();
    if (index >= regs.size()) return;
    tube_.cpu().set(regs[index].id, static_cast<uint32_t>(value));
    tube_.count_event();
}

bool Debug32016::write(uint32_t addr, uint8_t value) {
    if (!tube_.board().poke(addr, value)) return false;
    tube_.count_event();
    return true;
}

// INT is a maskable level (pending when asserted and PSR.I lets it through); NMI is latched until
// it is taken, and the core says when it is in the NMI handler.
beebium::cpu::SignalStateValue Debug32016::signal_state(size_t index) const {
    const ns32k::Cpu& cpu = tube_.cpu();
    if (index == 0) {
        const bool asserted = cpu.int_asserted();
        const bool enabled = (cpu.get(ns32k::Register::PSR) & ns32k::psr::I) != 0;
        return {asserted, asserted && enabled, false};
    }
    if (index == 1) {
        return {cpu.nmi_pending(), cpu.nmi_pending(), cpu.in_nmi_handler()};
    }
    return {};
}

void Debug32016::finish_instruction() {
    if (!tube_.cpu().mid_instruction()) return;
    tube_.step_one();
    watch_hits_.clear();  // a stop reports no watchpoint (CpuDebugTarget's contract)
}

uint64_t Debug32016::step_instruction() {
    // A step does not ask about breakpoints, so it notes the instruction for itself.
    if (!tube_.cpu().mid_instruction()) instruction_pc_ = tube_.cpu().get(ns32k::Register::PC);
    const uint64_t clocks = tube_.step_one();
    // The core is paused for a step already, so a pause says nothing about a hit: report them all,
    // and the debugger keeps the first that its condition lets stop.
    if (!tube_.cpu().mid_instruction()) report_watch_hits(/*until_paused=*/false);
    return clocks;
}

void Debug32016::with_execution_stopped(const std::function<void()>& fn) {
    if (quiescer_) {
        quiescer_(fn);
    } else {
        fn();
    }
}

std::vector<beebium::MemoryRegionDescriptor> Debug32016::get_memory_regions() const {
    using F = beebium::RegionFlags;
    const Ns32016Board& board = tube_.board();
    const F shown = F::Readable | F::Populated;
    // RAM is shown as not active while the boot latch is set: the CPU's reads at low addresses then
    // reach the ROM, not RAM.
    return {
        {"ram", 0, board.ram_bytes(), shown | F::Writable | (board.booting() ? F::None : F::Active)},
        {"rom", kRomBase, Ns32016Board::kRomBytes, shown | F::Active},
        {"links", kLinksBase, 1, shown | F::Active},
        {"tube", kTubeBase, kTubeBytes, shown | F::Active},
    };
}

uint8_t Debug32016::peek_region(std::string_view name, uint32_t address) const {
    const Ns32016Board& board = tube_.board();
    if (name == "ram") {
        beebium::validate_region_address({name, 0, board.ram_bytes()}, address);
        return board.peek_ram(address);  // RAM itself, boot latch or not.
    }
    if (name == "rom") {
        beebium::validate_region_address({name, kRomBase, Ns32016Board::kRomBytes}, address);
    } else if (name == "links") {
        beebium::validate_region_address({name, kLinksBase, 1}, address);
    } else if (name == "tube") {
        beebium::validate_region_address({name, kTubeBase, kTubeBytes}, address);
    } else {
        throw std::invalid_argument("no region '" + std::string(name) + "' on the 32016 board");
    }
    return board.peek(address);
}

void Debug32016::write_region(std::string_view name, uint32_t address, uint8_t value) {
    if (name != "ram") {
        peek_region(name, address);  // reports a wrong name or address
        throw std::invalid_argument("region '" + std::string(name) +
                                    "' cannot be written by the debugger");
    }
    beebium::validate_region_address({name, 0, tube_.board().ram_bytes()}, address);
    tube_.board().poke_ram(address, value);
    tube_.count_event();
}

void Debug32016::set_breakpoint_entries(std::vector<beebium::BreakpointEntry> entries) {
    breakpoints_ = std::move(entries);
    attach_hooks();
}

void Debug32016::set_watchpoint_entries(std::vector<beebium::WatchpointEntry> entries) {
    watchpoints_ = std::move(entries);
    watch_hits_.clear();  // they index the old list
    attach_hooks();
}

// Ask to be called around each instruction while anything is set, and told of data cycles while any
// watchpoint is, so that the core pays one test of a null pointer for each when nothing is.
void Debug32016::attach_hooks() {
    const bool any = !breakpoints_.empty() || !watchpoints_.empty();
    tube_.set_stops(any ? this : nullptr);
    tube_.board().set_data_watch(watchpoints_.empty() ? nullptr : this);
}

void Debug32016::step_over_breakpoints_once() {
    skip_once_ = true;
    skip_pc_ = tube_.cpu().get(ns32k::Register::PC);
}

void Debug32016::before_instruction(uint32_t pc) {
    instruction_pc_ = pc;
    if (skip_once_ && pc == skip_pc_) {
        skip_once_ = false;
        return;
    }
    if (!breakpoint_hit_) return;
    for (const beebium::BreakpointEntry& bp : breakpoints_) {
        if (pc >= bp.start && pc < bp.end) breakpoint_hit_(bp, pc);
    }
}

// A watched range may hold only part of a word, and a double is two or three cycles, so each cycle
// is matched byte by byte. One cycle is one access to a watchpoint however many of its bytes match.
void Debug32016::data_cycle(const ns32k::BusCycle& cycle, uint16_t value) {
    const uint8_t kind = cycle.is_write ? beebium::WATCH_WRITE : beebium::WATCH_READ;
    for (size_t i = 0; i < watchpoints_.size(); ++i) {
        const beebium::WatchpointEntry& wp = watchpoints_[i];
        if (!(wp.type & kind)) continue;
        for (uint32_t byte = 0; byte < cycle.size; ++byte) {
            const uint32_t address = (cycle.address + byte) & ns32k::kAddressMask;
            if (address < wp.start || address >= wp.end) continue;
            watch_hits_.push_back({i, address, static_cast<uint8_t>(value >> (8 * byte)), cycle.is_write});
            break;
        }
    }
}

// The callback counts the hit, tests any condition and pauses the core. Once one has paused it the
// rest of the instruction's are dropped, as on the 6502 coprocessors: there is one stop to report.
void Debug32016::after_instruction() { report_watch_hits(/*until_paused=*/true); }

void Debug32016::report_watch_hits(bool until_paused) {
    if (watchpoint_hit_) {
        for (const WatchHit& hit : watch_hits_) {
            watchpoint_hit_(watchpoints_[hit.watchpoint], hit.address, hit.value, hit.is_write, instruction_pc_);
            if (until_paused && is_paused()) break;
        }
    }
    watch_hits_.clear();
}
