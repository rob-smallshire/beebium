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

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Cpu.hpp"

namespace ns32k::testing {

inline constexpr Clock kNoDeadline = std::numeric_limits<Clock>::max();

// 16 MB of memory, sparse: what was never written comes from `background`.
class TestMemory : public Memory {
public:
    struct Cycle {
        BusCycle bus;
        uint16_t value;
        bool operator==(const Cycle& other) const {
            return bus.address == other.bus.address && bus.size == other.bus.size &&
                   bus.is_write == other.bus.is_write && bus.status == other.bus.status &&
                   bus.clock == other.bus.clock && value == other.value;
        }
    };

    std::function<uint8_t(uint32_t)> background = [](uint32_t) { return uint8_t{0}; };
    std::function<CycleTraits(uint32_t, BusStatus, bool)> traits_hook;
    std::function<void(const BusCycle&)> cycle_hook;
    std::vector<Cycle>* log = nullptr;

    CycleTraits traits(uint32_t address, BusStatus status, bool is_write) const override {
        return traits_hook ? traits_hook(address, status, is_write) : CycleTraits{};
    }
    uint16_t read(const BusCycle& cycle) override {
        const auto value = static_cast<uint16_t>(peek(cycle.address, cycle.size));
        if (log) log->push_back({cycle, value});
        if (cycle_hook) cycle_hook(cycle);
        return value;
    }
    void write(const BusCycle& cycle, uint16_t value) override {
        poke(cycle.address, cycle.size, value);
        if (log) log->push_back({cycle, value});
        if (cycle_hook) cycle_hook(cycle);
    }
    void fetch(uint32_t address, std::span<uint8_t> bytes) const override {
        for (uint8_t& byte : bytes) byte = at(address++);
    }

    uint8_t at(uint32_t address) const {
        const auto found = written_.find(address & kAddressMask);
        return found == written_.end() ? background(address & kAddressMask) : found->second;
    }
    uint64_t peek(uint32_t address, int size) const {
        uint64_t value = 0;
        while (size--) value = value << 8 | at(address + static_cast<uint32_t>(size));
        return value;
    }
    void poke(uint32_t address, int size, uint64_t value) {
        for (; size--; value >>= 8) written_[address++ & kAddressMask] = static_cast<uint8_t>(value);
    }
    void load(uint32_t address, std::span<const uint8_t> bytes) {
        for (const uint8_t byte : bytes) poke(address++, 1, byte);
    }

private:
    std::unordered_map<uint32_t, uint8_t> written_;
};

// Where the machine below keeps things. Each vector's handler has an address of its own.
inline constexpr uint32_t kCodeAddress = 0x9000, kDispatchTable = 0xE000, kHandlerModule = 0xE100,
                          kHandlers = 0xF000;
constexpr uint32_t handler(Trap trap) { return kHandlers + 16 * static_cast<uint32_t>(trap); }

// A processor whose traps and interrupts are told apart by where they go.
struct Machine {
    TestMemory memory;
    Cpu cpu;

    explicit Machine(const BoardTiming& board = kIdealBoard, const CpuOptions& options = {})
        : cpu(memory, board, options) {
        for (uint32_t vector = 0; vector < 16; ++vector) {
            memory.poke(kDispatchTable + 4 * vector, 4, (16 * vector) << 16 | kHandlerModule);
        }
        memory.poke(kHandlerModule, 4, 0xE800);
        memory.poke(kHandlerModule + 8, 4, kHandlers);
        memory.poke(0x40, 4, 0x2000);
        cpu.set(Register::CFG, 2);          // the FPU is on
        cpu.set(Register::INTBASE, kDispatchTable);
        cpu.set(Register::MOD, 0x40);
        cpu.set(Register::SB, 0x2000);
        cpu.set(Register::FP, 0x3000);
        cpu.set(Register::SP0, 0x4000);
        cpu.set(Register::SP1, 0x5000);
        cpu.set(Register::PC, kCodeAddress);
    }

    // The trap whose handler the PC is at, if any.
    std::optional<Trap> trapped() const {
        const uint32_t pc = cpu.get(Register::PC);
        if (pc < kHandlers || pc > handler(Trap::UND) || pc % 16) return std::nullopt;
        return static_cast<Trap>((pc - kHandlers) / 16);
    }

    // One whole instruction: a string runs until it ends.
    StepStatus instruction(Clock deadline = kNoDeadline) {
        StepStatus status;
        do status = cpu.step(deadline);
        while (status == StepStatus::BetweenElements);
        return status;
    }
};

inline std::optional<Register> register_named(const std::string& wanted) {
    for (const RegisterInfo& info : registers()) {
        if (info.name == wanted) return info.id;
    }
    return std::nullopt;
}

inline uint32_t flag_named(const std::string& wanted) {
    static const std::map<std::string, uint32_t> kFlags{
        {"C", psr::C}, {"T", psr::T}, {"L", psr::L}, {"F", psr::F}, {"Z", psr::Z},
        {"N", psr::N}, {"U", psr::U}, {"S", psr::S}, {"P", psr::P}, {"I", psr::I}};
    const auto found = kFlags.find(wanted);
    return found == kFlags.end() ? 0 : found->second;
}

inline std::string trap_name(const std::optional<Trap>& trap) {
    static constexpr const char* kNames[] = {"NVI", "NMI", "ABT", "FPU", "ILL", "SVC",
                                             "DVZ", "FLG", "BPT", "TRC", "UND"};
    return trap ? kNames[static_cast<size_t>(*trap)] : "";
}

}  // namespace ns32k::testing
