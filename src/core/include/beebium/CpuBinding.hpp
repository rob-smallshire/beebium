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

#include "BusStretching.hpp"
#include "ClockTypes.hpp"
#include "Types.hpp"
#include <6502/6502.h>
#include <concepts>
#include <functional>
#include <vector>

namespace beebium {

// A memory policy whose routing depends on the instruction being executed, as
// the B+'s shadow RAM does: it latches state at each opcode fetch
// (note_opcode_fetch) and routes the CPU's accesses by it (cpu_read and
// cpu_write).
template<typename T>
concept HasOpcodeFetchLatch = requires(T& m, uint16_t addr, uint8_t val) {
    { m.note_opcode_fetch(addr) } -> std::same_as<void>;
    { m.cpu_read(addr) } -> std::same_as<uint8_t>;
    { m.cpu_write(addr, val) } -> std::same_as<void>;
};


// A memory policy whose 1 MHz bus differs from the Model B family's, as the
// Master's I/O controller does: it states which SHEILA registers are 1 MHz
// devices and whether FRED and JIM are on the 1 MHz bus now.
template<typename T>
concept HasOwnOneMhzMap = requires(const T& m, uint8_t offset) {
    { m.sheila_is_1mhz(offset) } -> std::same_as<bool>;
    { m.fred_jim_on_1mhz_bus() } -> std::same_as<bool>;
};

// Whether an access to `addr` waits for the 1 MHz clock: the frame every
// machine shares (BusStretching.hpp is_1mhz_access), with the policy's own
// SHEILA map and FRED/JIM rule where it has them, else the Model B family's
// (FRED and JIM always).
template<typename MemoryPolicy>
bool is_1mhz_access_for(const MemoryPolicy& memory, uint16_t addr) {
    if constexpr (HasOwnOneMhzMap<MemoryPolicy>) {
        return is_1mhz_access(addr, memory.fred_jim_on_1mhz_bus(),
                              [&memory](uint8_t offset) { return memory.sheila_is_1mhz(offset); });
    } else {
        (void)memory;
        return is_1mhz_access(addr, true, model_b_sheila_is_1mhz);
    }
}

// Instruction callback for PC histogram
using CpuInstructionCallback = std::function<void(uint16_t pc)>;

// Watchpoint hit callback type for CpuBinding inline checking. `pc` is the address of the
// instruction that made the access (CpuDebugTarget::WatchpointHitCallback).
using CpuWatchpointHitCallback =
    std::function<void(const WatchpointEntry& wp, uint32_t addr, uint8_t value, bool is_write, uint32_t pc)>;

// CpuBinding wraps M6502 + MemoryPolicy for clock subscription.
//
// The CPU executes at 2MHz on every cycle (both edges of the clock).
// Memory access is handled internally after each CPU cycle.
//
// For 1MHz bus accesses (VIAs, CRTC, etc.), the binding implements
// bus stretching by pre-synchronizing the VIAs before the memory
// operation completes. This ensures the CPU sees the correctly
// synchronized device state.
//
// Optional debugging callbacks:
// - instruction_callback_: Called at start of each instruction
// - watchpoint_callback_: Called after each memory access
//
template<typename MemoryPolicy>
class CpuBinding {
public:
    M6502& cpu;
    MemoryPolicy& memory;

    // CPU executes every 2MHz cycle - needs both edges
    static constexpr ClockEdge clock_edges = ClockEdge::Both;
    static constexpr ClockRate clock_rate = ClockRate::Rate_2MHz;

    CpuBinding(M6502& cpu, MemoryPolicy& memory)
        : cpu(cpu), memory(memory), current_cycle_(0) {}

    // Execute CPU cycle - called on both rising and falling edges
    void tick_rising() {
        execute_cycle();
    }

    void tick_falling() {
        execute_cycle();
    }

    // Runtime configuration
    void set_instruction_callback(CpuInstructionCallback cb) {
        instruction_callback_ = std::move(cb);
    }

    void clear_instruction_callback() { instruction_callback_ = nullptr; }

    const CpuInstructionCallback& instruction_callback() const { return instruction_callback_; }


    // Pre-tick tracking: which VIA(s) were pre-ticked during bus stretching.
    // Only the VIA being accessed is pre-ticked; the other VIA must continue
    // ticking normally during the access cycle and stretch cycles.
    static constexpr uint8_t kPreTickNone      = 0;
    static constexpr uint8_t kPreTickSystemVia = 1;
    static constexpr uint8_t kPreTickUserVia   = 2;

    // 1MHz bus stretch detection
    // After each cycle, check if the memory access was to a 1MHz peripheral.
    // If so, the Machine should insert additional cycles for bus synchronization.
    bool needs_stretch() const { return needs_stretch_; }

    // Get number of stretch cycles used (for Machine to account for extra VIA ticks)
    uint8_t stretch_cycle_count() const { return stretch_count_; }

    // Returns bitmask of which VIAs were pre-ticked (don't tick those again)
    uint8_t via_pre_tick_mask() const { return via_pre_tick_mask_; }

    // The accessed VIA's IRQ level before the last CPU cycle's access acted
    // (false when it accessed no VIA). It holds through that access's stretch
    // cycles, on which the CPU does not run, and clears at the next CPU
    // cycle; the Machine keeps the CPU's IRQ input at least at this level.
    bool irq_held_through_access() const { return irq_held_through_access_; }
    bool system_via_pre_ticked() const { return via_pre_tick_mask_ & kPreTickSystemVia; }
    bool user_via_pre_ticked() const { return via_pre_tick_mask_ & kPreTickUserVia; }

    // Reset the stretch flag after Machine has handled it
    void clear_stretch() { needs_stretch_ = false; stretch_count_ = 0; via_pre_tick_mask_ = kPreTickNone; }

    // Set current cycle count (called by Machine before each tick)
    void set_current_cycle(uint64_t cycle) { current_cycle_ = cycle; }

    // Debugger watchpoint entries (pointer to Machine's vector, checked inline)
    void set_watchpoint_entries(const std::vector<WatchpointEntry>* entries) {
        watchpoint_entries_ = entries;
    }

    void set_watchpoint_hit_callback(const CpuWatchpointHitCallback* cb) {
        on_watchpoint_hit_ = cb;
    }

    // While set, watchpoints are not checked. Machine sets it while completing
    // an instruction after a stop, so that instruction's remaining accesses (an
    // RMW's second access, say) cannot fire a watchpoint again.
    void set_watchpoints_suppressed(bool suppressed) { watchpoints_suppressed_ = suppressed; }

private:
    CpuInstructionCallback instruction_callback_;
    const std::vector<WatchpointEntry>* watchpoint_entries_ = nullptr;
    const CpuWatchpointHitCallback* on_watchpoint_hit_ = nullptr;
    bool watchpoints_suppressed_ = false;
    bool needs_stretch_ = false;
    uint8_t via_pre_tick_mask_ = kPreTickNone;
    uint8_t stretch_count_ = 0;
    uint64_t current_cycle_ = 0;
    bool irq_held_through_access_ = false;

    void execute_cycle() {
        // Reset stretch flag at start of each cycle
        needs_stretch_ = false;
        via_pre_tick_mask_ = kPreTickNone;
        stretch_count_ = 0;
        irq_held_through_access_ = false;

        // Instruction callback at start of new instruction
        if (instruction_callback_ && M6502_IsAboutToExecute(&cpu)) {
            instruction_callback_(cpu.pc.w);
        }

        // Execute one CPU cycle (determines address and r/w direction)
        (*cpu.tfn)(&cpu);

        // Get the address for this memory access
        const uint16_t addr = cpu.abus.w;

        // For 1MHz accesses, pre-synchronize VIAs BEFORE the memory operation.
        // This implements Option B: split the cycle into sub-phases where
        // synchronization happens before data is read/written.
        //
        // On real hardware:
        //   1. CPU puts address on bus
        //   2. Bus controller detects 1MHz device
        //   3. Waits for 1MHz clock alignment (VIAs continue ticking)
        //   4. Memory access completes
        //
        // We model this by ticking VIAs for the stretch amount BEFORE
        // completing the memory read/write.
        if (is_1mhz_access_for(memory, addr)) {
            stretch_count_ = stretch_cycles(current_cycle_);
            needs_stretch_ = true;

            // Determine which VIA (if any) is being accessed
            const bool is_system_via = (addr >= 0xFE40 && addr <= 0xFE5F);
            const bool is_user_via = (addr >= 0xFE60 && addr <= 0xFE7F);

            // Pre-tick only the VIA being accessed for synchronization.
            // Other 1MHz devices (CRTC, ACIA) don't need VIA pre-ticking.
            // Track which VIA was pre-ticked so Machine::step() can continue
            // ticking the non-accessed VIA during the stretch period.
            //
            // The pre-tick must include cycle N (the current cycle) as well as
            // the stretch cycles. Without cycle N, a timer timeout detected on
            // a trailing edge in the pre-tick may never be processed by its
            // corresponding leading edge, because Machine::step() skips the
            // pre-ticked VIA's normal tick. This causes PB7 to never toggle,
            // breaking games like Planetoid and Snapper that poll PB7.
            if (is_system_via || is_user_via) {
                via_pre_tick_mask_ = is_system_via ? kPreTickSystemVia : kPreTickUserVia;
                for (uint8_t i = 0; i <= stretch_count_; ++i) {
                    bool is_rising = ((current_cycle_ + i) & 1) != 0;
                    if (is_system_via) {
                        if (is_rising) memory.system_via.tick_rising();
                        else memory.system_via.tick_falling();
                    }
                    if (is_user_via) {
                        if (is_rising) memory.user_via.tick_rising();
                        else memory.user_via.tick_falling();
                    }
                }

                // The 6522 acts on an access at the end of its 1 MHz phi2,
                // so the IRQ level it had before this access holds through the
                // access's stretched cycle: a read or write that clears a flag
                // leaves IRQ asserted while the CPU samples it, and an RMW's
                // dummy write cannot hide a time-out from the final cycle
                // (Stardot "Nightshade protection [technical]" p4855, p4947).
                irq_held_through_access_ = is_system_via ? memory.system_via.irq_pending()
                                                         : memory.user_via.irq_pending();

                // For timer reads, skip prediction since we pre-ticked
                if (cpu.read) {
                    if (is_system_via) memory.system_via.skip_next_timer_prediction();
                    if (is_user_via) memory.user_via.skip_next_timer_prediction();
                }
            }
        }

        // Memory access. A policy that latches state at each opcode fetch (the
        // B+'s shadow RAM) is told of the fetch before it is made; an
        // interrupt's dummy fetch is not an opcode fetch.
        uint8_t value;
        if constexpr (HasOpcodeFetchLatch<MemoryPolicy>) {
            if (cpu.read == M6502ReadType_Opcode) {
                memory.note_opcode_fetch(addr);
            }
            if (cpu.read) {
                value = memory.cpu_read(addr);
                cpu.dbus = value;
            } else {
                value = cpu.dbus;
                memory.cpu_write(addr, value);
            }
        } else {
            // Model B and other machines with simple memory mapping
            if (cpu.read) {
                value = memory.read(addr);
                cpu.dbus = value;
            } else {
                value = cpu.dbus;
                memory.write(addr, value);
            }
        }

        // Inline debugger watchpoint check (sorted by start, early-exit)
        if (!watchpoints_suppressed_ && watchpoint_entries_ && !watchpoint_entries_->empty()) {
            const bool is_write = !cpu.read;
            for (const auto& wp : *watchpoint_entries_) {
                if (wp.start > addr) break;
                if (wp.matches(addr, is_write)) {
                    if (on_watchpoint_hit_ && *on_watchpoint_hit_) {
                        (*on_watchpoint_hit_)(wp, addr, value, is_write, cpu.opcode_pc.w);
                    }
                    break;
                }
            }
        }

    }
};

} // namespace beebium
