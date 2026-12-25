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

// Tube32016: the 32016 board on the far side of Beebium's Tube. It owns the board (an Ns32016Board,
// either Acorn board) and the NS32016 core, converts the host's clock to the core's CPU clocks, and runs
// the core in step with the BBC. Beebium's own Tube chip, TubeUla, is linked and called through the
// TubePort, never copied.
//
// The Tube-ordering rule is the core's, at bus-cycle granularity (design 3.6): run_until loops
// Cpu::step(deadline) while the core's clock is before the deadline; a step that returns Deferred
// (its next time-ordered Tube cycle would fall past the deadline) or Waiting (a WAIT reached the
// deadline) ends the batch, and the next batch resumes it with no cycle repeated. Instructions
// without a time-ordered cycle may overshoot the deadline; the overshoot is carried, because the
// core's clock is the true spent-clock count and the deadline is absolute.

#pragma once

#include "../Ns32016Board.hpp"
#include "ns32k/Cpu.hpp"

#include <beebium/tube/Coprocessor.hpp>
#include <beebium/tube/CoprocessorClock.hpp>
#include <beebium/tube/TubeUla.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

// The debugger's breakpoints and watchpoints, as an interface so that Tube32016 needs nothing from
// the debugger. Debug32016 implements it; Tube32016 calls it around each instruction it runs while
// any breakpoint or watchpoint is set. A debugger's step does not call it.
class TubeStops {
public:
    virtual ~TubeStops() = default;
    // Called with the address of the instruction about to run. A breakpoint that fires pauses the
    // core through the hit callback; Tube32016 then sees is_paused() and stops the batch.
    virtual void before_instruction(uint32_t pc) = 0;
    // Called when the instruction has finished (or one element of a string, or an interrupt entry),
    // not when it is deferred part-way. It may pause the core in the same way.
    virtual void after_instruction() = 0;
};

// The 32016 as Beebium runs it: a Coprocessor Beebium drives against the host clock, and a TubePort
// through which the board reaches the Tube chip. Extension owns it; Debug32016 works through it.
class Tube32016 : public beebium::Coprocessor, public TubePort {
public:
    // The board `make_board` makes, reaching the Tube chip `ula` through this object.
    Tube32016(const BoardFactory& make_board, beebium::TubeUla& ula);

    // The ROM image: from the file the rom setting names, or given directly by a test.
    bool load_rom() { return board_->load_rom(); }
    void set_rom(std::vector<uint8_t> image) { board_->set_rom(std::move(image)); }

    // Beebium's Coprocessor interface.
    void run_until(uint64_t host_cycle) override;
    void pause() override { count_event(); paused_ = true; }
    void resume() override { count_event(); paused_ = false; }
    bool is_paused() const override { return paused_; }
    void reset() override;
    beebium::BoardTiming board_timing() const override { return board_label(profile_.clock_mhz); }
    // What Beebium is told of a board at this clock (6, 8 or 10 MHz on the co-processor, 8 or 10 on
    // the Workstation's board): the crystal ticks per host cycle, from which it derives the clock.
    static beebium::BoardTiming board_label(int clock_mhz);

    // TubePort: the board's register accesses, passed on to Beebium's Tube chip.
    uint8_t read(int reg) override { return ula_.coprocessor_read(static_cast<uint8_t>(reg)); }
    void write(int reg, uint8_t value) override { ula_.coprocessor_write(static_cast<uint8_t>(reg), value); }
    uint8_t peek(int reg) const override { return ula_.coprocessor_peek(static_cast<uint8_t>(reg)); }

    // The debugger's step: one instruction (or interrupt entry), returning the CPU clocks it cost.
    uint64_t step_one();
    void set_stops(TubeStops* stops) { stops_ = stops; }

    // For the debugger and the tests.
    ns32k::Cpu& cpu() { return cpu_; }
    const ns32k::Cpu& cpu() const { return cpu_; }
    Ns32016Board& board() { return *board_; }
    const Ns32016Board& board() const { return *board_; }
    const BoardProfile& profile() const { return profile_; }
    uint64_t clocks_spent() const { return static_cast<uint64_t>(cpu_.clock()); }
    uint64_t instructions() const { return instructions_; }
    // The debugger's sequence number: the instructions run plus the control events (pause, resume,
    // restart, a step PRST held, and the debugger's register and memory writes). A stop with no
    // instruction run since the last is therefore still a new one to a client waiting for it.
    uint64_t sequence() const { return instructions_ + events_; }
    void count_event() { ++events_; }
    bool nmi_latched() const { return cpu_.nmi_pending(); }
    bool int_asserted() const { return cpu_.int_asserted(); }
    bool in_nmi_handler() const { return cpu_.in_nmi_handler(); }

private:
    // Follows the host's PRST line; true while it holds the board. On release, restarts the board.
    bool held_by_prst();
    // Resets the core and the board together (the reset line pulsed, the boot latch set again).
    void restart();
    // Samples PIRQ (a level) into INT and the asserting edge of PNMI into NMI, through the one-clock
    // IC5 synchroniser. Called at the start of a batch (the host has just touched the Tube), before
    // each instruction, and from the board when a coprocessor Tube access changes the lines.
    void sample_interrupts();
    // One instruction with breakpoints or watchpoints set; false if one stopped the core.
    bool step_watched(ns32k::Clock deadline);

    // A finite horizon for a single debugger step: larger than any one instruction or string
    // element, so none defers, but finite so a stepped WAIT caps its clock jump here instead of
    // running to an infinite deadline (the core moves the clock to the deadline in WAIT).
    static constexpr ns32k::Clock kStepHorizon = 1 << 20;

    beebium::TubeUla& ula_;
    std::unique_ptr<Ns32016Board> board_;  // before cpu_: the core keeps a reference to it.
    BoardProfile profile_;
    ns32k::Cpu cpu_;
    beebium::CoprocessorClock clock_;
    // The core may run until its clock reaches ticks_due_ / 2 CPU clocks. ticks_due_ is in crystal
    // ticks (6, 8 or 10 per 2 MHz host cycle), and a CPU clock is two ticks, so the division is
    // exact. The core's own clock carries any overshoot between batches.
    uint64_t ticks_due_ = 0;
    bool prst_was_active_ = false;
    bool prev_pnmi_level_ = false;  // for the PNMI edge (the model's PNMI is active high).
    uint64_t instructions_ = 0;
    std::atomic<uint64_t> events_{0};  // atomic, as paused_ is: the debugger pauses from its own thread.
    TubeStops* stops_ = nullptr;
    std::atomic<bool> paused_ = false;
};
