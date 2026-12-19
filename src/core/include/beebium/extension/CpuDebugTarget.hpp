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

#include "Export.hpp"
#include "CpuDescriptor.hpp"
#include "beebium/DebugVariable.hpp"
#include "beebium/MemoryRegion.hpp"
#include "beebium/Types.hpp"

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace beebium {

// The whole debugger contract for a CPU, family- and side-agnostic. Both the
// coprocessor's runner and the host's own CPU (through a thin adapter over the
// Machine) implement it, so the one debugger service is a concrete class over a
// CpuDebugTarget& rather than a template. It names no CPU family and carries no
// M6502 reference: the CPU describes its own registers and interrupt signals
// via cpu_descriptor(), and register and signal values are read and written by
// index into that description.
//
// Exported (BEEBIUM_EXT_API) with an out-of-line key function so its typeinfo
// is a single symbol across the plugin boundary, which the server's
// dynamic_cast requires.
class BEEBIUM_EXT_API CpuDebugTarget {
public:
    virtual ~CpuDebugTarget();

    using BreakpointHitCallback =
        std::function<void(const BreakpointEntry& bp, uint32_t pc)>;
    // `pc` is the address of the instruction that made the access, which the
    // stopped CPU's own PC is past by the time the stop is seen. An interrupt's
    // entry is not an instruction: an access it makes gives the address of the
    // last one fetched before it.
    using WatchpointHitCallback =
        std::function<void(const WatchpointEntry& wp, uint32_t addr, uint8_t value, bool is_write, uint32_t pc)>;

    // --- CPU description and register/signal access by index ---

    // The CPU's registers and interrupt signals, in display order. Stable for
    // the life of the target; the service reads it once and caches it.
    virtual const cpu::CpuDescriptor& cpu_descriptor() const = 0;

    // Register value by index into cpu_descriptor().registers.
    virtual uint64_t register_value(size_t index) const = 0;
    virtual void set_register_value(size_t index, uint64_t value) = 0;

    // Signal state by index into cpu_descriptor().signals.
    virtual cpu::SignalStateValue signal_state(size_t index) const = 0;

    // --- Execution control ---
    virtual uint64_t cycle_count() const = 0;
    // Numbers the states that this target passes through, so that a client can
    // tell a new stop from one it has seen: a client reads it while the target
    // is stopped, does something, and waits for a stop with a strictly higher
    // number. It never goes down, not even across reset(). It is strictly
    // greater than it was after each of these:
    //  - any instruction run, by running or by stepping, and any single step();
    //  - any pause() or resume(), even if no instruction runs between them: a
    //    resume that stops at once, on a breakpoint at the current PC, is a
    //    new stop;
    //  - any reset();
    //  - any register or memory write made through this interface.
    // So a count of instructions or of cycles is not enough: nothing runs in
    // most of those. It may go up by more than one, and only comparisons mean
    // anything, not differences.
    virtual uint64_t sequence() const = 0;
    virtual bool is_paused() const = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    // Have the next resume step over the breakpoints at the instruction the
    // CPU is stopped on, as a debugger's continue does: they stay enabled but
    // are not evaluated, so not reported again, for that one instruction. A
    // CPU stopped part-way through an instruction is unaffected: the next
    // instruction's breakpoints are evaluated. Called while paused.
    virtual void step_over_breakpoints_once() = 0;
    virtual void reset() = 0;
    virtual void step() = 0;
    virtual uint64_t step_instruction() = 0;
    // True while an instruction is part-way through its cycles, which only
    // single-cycle step()s leave behind. The debugger refuses register writes
    // then: the in-flight instruction would fetch its remaining operands from,
    // or overwrite, the written state. A halted CPU has no instruction in
    // flight. The default suits a target whose step() runs whole instructions.
    virtual bool mid_instruction() const { return false; }
    // Complete an instruction left part-way through, with breakpoint and
    // watchpoint callbacks suppressed, so a stopped CPU is presented at an
    // instruction boundary. The debugger calls it with execution stopped. The
    // default suits a target that never stops part-way through an instruction.
    virtual void finish_instruction() {}
    virtual void prepare_for_step() = 0;
    virtual void wait_until_idle() = 0;
    // Run fn with this CPU's execution halted and the executing thread idle, then
    // restore the prior run/pause state. For the host that is pausing the
    // emulation thread; for a coprocessor, whose only execution happens on the
    // host thread that drives run_until, it is quiescing that driving thread.
    // The debugger uses this to mutate the breakpoint/watchpoint entry vectors
    // (which the executing thread iterates) safely. It must NOT be called from
    // the executing thread (it would wait for itself forever).
    virtual void with_execution_stopped(const std::function<void()>& fn) = 0;
    // The server supplies a quiescer that halts the thread executing this CPU,
    // for a target whose execution runs on a thread it does not own (a
    // coprocessor, driven on the host emulation thread). Targets that own their
    // executing thread -- the host, via its Machine -- ignore it. Default no-op;
    // an extension author never calls this.
    virtual void set_execution_quiescer(
        std::function<void(const std::function<void()>&)> /*quiescer*/) {}
    // Called by the debugger after a single-step batch, the partner of
    // prepare_for_step(). A coprocessor target has nothing to resync and leaves
    // it empty; the host adapter runs the coprocessor to the stopped host time.
    virtual void finish_step() {}

    // --- Flat memory access (CPU address space) ---
    // Addresses are 32-bit so any family (a 24-bit 32016, a 32-bit CPU) is
    // served; the descriptor's address_bits bounds the meaningful range and a
    // narrower CPU's implementation truncates internally.
    virtual uint8_t read(uint32_t addr) = 0;
    virtual uint8_t peek(uint32_t addr) const = 0;
    // True when the byte landed; false when the target did not take it (an
    // address with no writable memory behind it, a ROM), which the debugger
    // reports to the client as a refused write.
    virtual bool write(uint32_t addr, uint8_t value) = 0;

    // PC-aware access, for memory maps whose routing depends on the program
    // counter (the host's shadow-RAM modes). The default ignores the PC; the
    // host adapter overrides it. peek_with_pc is the side-effect-free routing
    // used to inspect banked memory as the CPU would see it at that PC.
    virtual uint8_t read_with_pc(uint32_t addr, uint32_t /*pc*/) { return read(addr); }
    virtual uint8_t peek_with_pc(uint32_t addr, uint32_t /*pc*/) const { return peek(addr); }
    virtual bool write_with_pc(uint32_t addr, uint8_t value, uint32_t /*pc*/) { return write(addr, value); }

    // --- Memory-region model ---
    virtual std::vector<MemoryRegionDescriptor> get_memory_regions() const = 0;
    virtual uint8_t peek_region(std::string_view name, uint32_t address) const = 0;
    virtual uint8_t read_region(std::string_view name, uint32_t address) = 0;
    virtual void write_region(std::string_view name, uint32_t address, uint8_t value) = 0;
    // The machine's identity, e.g. "model-b-romram" or "Tube65C02". Distinct
    // from cpu_descriptor().family (the CPU family, "6502"): kept separate.
    virtual std::string_view machine_type() const = 0;

    // --- Breakpoints ---
    virtual const std::vector<BreakpointEntry>& breakpoint_entries() const = 0;
    virtual void set_breakpoint_entries(std::vector<BreakpointEntry> entries) = 0;
    virtual void set_breakpoint_hit_callback(BreakpointHitCallback cb) = 0;

    // --- Watchpoints ---
    virtual const std::vector<WatchpointEntry>& watchpoint_entries() const = 0;
    virtual void set_watchpoint_entries(std::vector<WatchpointEntry> entries) = 0;
    virtual void set_watchpoint_hit_callback(WatchpointHitCallback cb) = 0;

    // The values, beyond the CPU's registers, that a breakpoint or watchpoint
    // condition can name on this target: its paging latches and the like (see
    // DebugVariable). Empty for a target with none, as a coprocessor has.
    virtual std::vector<DebugVariable> debug_variables() const { return {}; }

    // Count the cycles run so far in sequence(). A run need not have done so
    // when it calls back for a conditional breakpoint or watchpoint, so the
    // debugger calls this, on the thread running the target, before it reports
    // a stop. A target whose sequence() is always up to date has nothing to do.
    virtual void publish_progress() {}
};

}  // namespace beebium
