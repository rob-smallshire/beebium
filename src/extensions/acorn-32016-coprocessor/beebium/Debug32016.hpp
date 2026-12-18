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

// Debug32016: Beebium's debugger reads and sets the NS32016 through this -- the registers and
// signals (from ns32k::registers()), memory, steps and reset, and breakpoints. It implements
// Beebium's CpuDebugTarget and TubeStops (Tube32016.hpp, asked before each instruction while any
// breakpoint is set). Extension makes it over the Tube32016.
//
// Watchpoints are stored but not yet fired: the core's interface exposes no per-access hook, so
// data watchpoints wait for phase 7, when the Step record the core already produces can be scanned.

#pragma once

#include "Tube32016.hpp"

#include <beebium/extension/CpuDebugTarget.hpp>

#include <functional>
#include <string_view>
#include <vector>

class Debug32016 : public beebium::CpuDebugTarget, public TubeStops {
public:
    explicit Debug32016(Tube32016& tube) : tube_(tube) {}

    // Registers and signals.
    const beebium::cpu::CpuDescriptor& cpu_descriptor() const override;
    uint64_t register_value(size_t index) const override;
    void set_register_value(size_t index, uint64_t value) override;
    beebium::cpu::SignalStateValue signal_state(size_t index) const override;

    // In CPU clocks (CTTL), the core's own clock; the ARM-less equivalent of a cycle count.
    uint64_t cycle_count() const override { return tube_.clocks_spent(); }
    uint64_t sequence() const override { return tube_.instructions(); }
    bool is_paused() const override { return tube_.is_paused(); }
    void pause() override { tube_.pause(); }
    void resume() override { tube_.resume(); }
    void with_execution_stopped(const std::function<void()>& fn) override;
    void set_execution_quiescer(std::function<void(const std::function<void()>&)> quiescer) override {
        quiescer_ = std::move(quiescer);
    }

    // A step runs one whole instruction or string element, so a cycle step is an instruction step.
    // mid_instruction is true only after a deferred step; finish_instruction completes it.
    void reset() override { tube_.reset(); }
    void step() override { tube_.step_one(); }
    uint64_t step_instruction() override { return tube_.step_one(); }
    bool mid_instruction() const override { return tube_.cpu().mid_instruction(); }
    void finish_instruction() override;
    void prepare_for_step() override {}
    void wait_until_idle() override {}
    void step_over_breakpoints_once() override;

    // Memory as the CPU sees it, with no side effect (read is peek). A flat write lands only in RAM;
    // anywhere else returns false and the debugger reports a refused write.
    uint8_t read(uint32_t addr) override { return peek(addr); }
    uint8_t peek(uint32_t addr) const override { return tube_.board().peek(addr); }
    bool write(uint32_t addr, uint8_t value) override { return tube_.board().poke(addr, value); }
    std::vector<beebium::MemoryRegionDescriptor> get_memory_regions() const override;
    uint8_t peek_region(std::string_view name, uint32_t address) const override;
    uint8_t read_region(std::string_view name, uint32_t address) override { return peek_region(name, address); }
    void write_region(std::string_view name, uint32_t address, uint8_t value) override;
    std::string_view machine_type() const override { return "Tube32016"; }

    // Breakpoints fire before an instruction. Watchpoints are stored only (see the file comment).
    const std::vector<beebium::BreakpointEntry>& breakpoint_entries() const override { return breakpoints_; }
    void set_breakpoint_entries(std::vector<beebium::BreakpointEntry> entries) override;
    void set_breakpoint_hit_callback(BreakpointHitCallback cb) override { breakpoint_hit_ = std::move(cb); }
    const std::vector<beebium::WatchpointEntry>& watchpoint_entries() const override { return watchpoints_; }
    void set_watchpoint_entries(std::vector<beebium::WatchpointEntry> entries) override;
    void set_watchpoint_hit_callback(WatchpointHitCallback cb) override { watchpoint_hit_ = std::move(cb); }

    // TubeStops: asked before each instruction while any breakpoint is set.
    void before_instruction(uint32_t pc) override;

private:
    void attach_hooks();

    Tube32016& tube_;
    std::function<void(const std::function<void()>&)> quiescer_;
    std::vector<beebium::BreakpointEntry> breakpoints_;
    std::vector<beebium::WatchpointEntry> watchpoints_;
    BreakpointHitCallback breakpoint_hit_;
    WatchpointHitCallback watchpoint_hit_;
    bool skip_once_ = false;
    uint32_t skip_pc_ = 0;
};
