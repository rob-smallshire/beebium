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

// Tube32016 (Tube32016.hpp): runs the NS32016 in step with the BBC through Beebium's Tube.

#include "Tube32016.hpp"

#include <algorithm>

// Crystal ticks per 2 MHz host cycle: the crystal is twice the CPU clock (12, 16 or 20 MHz), so
// {6, 1}, {8, 1} or {10, 1} (the design's ClockRatio). A CPU clock (CTTL) is two ticks, so ticks are
// always even per host cycle and the halving to CPU clocks is exact. The crystal-tick granularity is
// what the clock pause (design 3.5) will need.
//
// What Beebium is told of the board's timing: {ticks per host cycle, read ticks, write ticks,
// refresh period, refresh hold}. Only a label; the real board timing is the core's ns32k::Bus. Two
// ticks a read gives nominal_clock_hz = 2 MHz * clock_mhz / 2, so 6, 8 or 10 MHz. Refresh is 0 here
// (it lives in the core's Bus, as kAcorn32016Board, whose count is in CPU clocks at every clock).
beebium::BoardTiming Tube32016::board_label(int clock_mhz) {
    const beebium::ClockRatio ticks_per_host_cycle{static_cast<uint32_t>(clock_mhz), 1};
    return {ticks_per_host_cycle, 2, 2, 0, 1};
}

ns32k::CpuOptions Tube32016::cpu_options(const Options& options) {
    ns32k::CpuOptions cpu;
    cpu.has_fpu = true;  // Link H is made on the board as drawn; Pandora runs SETCFG [F] (design 3.3).
    cpu.fpu_movlf_checks_exponent_only = options.fpu_movlf_checks_exponent_only;
    cpu.fpu_false_inexact = options.fpu_false_inexact;
    cpu.fpu_missed_inexact = options.fpu_missed_inexact;
    cpu.nmi_nests = options.nmi_nesting;
    return cpu;
}

Tube32016::Tube32016(const Options& options, beebium::TubeUla& ula)
    : opt_(options),
      ula_(ula),
      board_(opt_, *this),
      cpu_(board_, ns32k::kAcorn32016Board, cpu_options(opt_)),
      clock_(board_label(opt_.clock_mhz).ticks_per_host_cycle) {
    // The board tells us, from within a coprocessor Tube access, that PIRQ or PNMI may have moved,
    // so the core sees the change at the next instruction boundary (design 3.6; IC5 synchroniser).
    board_.on_tube_access([this](ns32k::Clock) { sample_interrupts(); });
}

// Beebium's reset: restart the board and core, discard the time base (the overshoot carried over
// belonged to the program just stopped), and line the budget up with the core's clock, which a
// reset does not wind back.
void Tube32016::reset() {
    restart();
    clock_.rebase();
    prst_was_active_ = false;
    prev_pnmi_level_ = ula_.pnmi_level();
    ticks_due_ = static_cast<uint64_t>(cpu_.clock()) * 2;
}

void Tube32016::restart() {
    cpu_.reset();
    board_.reset();
    count_event();
}

// Follows the Tube chip's PRST line (the host's P flag). While it is active the board is held and
// nothing steps, so the core's reset fetches at climbing addresses cannot reach the Tube; when it
// ends, the board and core restart.
bool Tube32016::held_by_prst() {
    const bool active = ula_.coprocessor_reset_active();
    const bool ended = prst_was_active_ && !active;
    prst_was_active_ = active;
    if (ended) restart();
    return active;
}

void Tube32016::sample_interrupts() {
    // PIRQ is a level into INT (non-vectored, dispatch entry 0). PNMI is edge-triggered into NMI
    // (entry 1); the model's PNMI is active high, so the asserting edge is low to high, detected
    // here as the 6502 coprocessor does from pnmi_level(). The core latches the NMI until it takes
    // it and recognises both at instruction boundaries and between string elements.
    cpu_.set_int(ula_.pirq());
    const bool nmi_now = ula_.pnmi_level();
    if (nmi_now && !prev_pnmi_level_) cpu_.signal_nmi();
    prev_pnmi_level_ = nmi_now;
}

void Tube32016::run_until(uint64_t host_cycle) {
    const uint64_t due_ticks = clock_.cycles_due(host_cycle);
    // PRST is read even while paused, so the board restarts as soon as it ends; nothing steps.
    if (paused_) {
        held_by_prst();
        return;
    }
    if (held_by_prst()) return;
    ticks_due_ += due_ticks;
    // The host has just accessed the Tube before this call (TubeSocket runs the coprocessor up to
    // host time before every host register access), so resample the interrupt lines now.
    sample_interrupts();
    const ns32k::Clock deadline = static_cast<ns32k::Clock>(ticks_due_ / 2);
    while (cpu_.clock() < deadline) {
        sample_interrupts();
        if (stops_) {
            if (!step_watched(deadline)) break;
            continue;
        }
        const ns32k::StepStatus status = cpu_.step(deadline);
        ++instructions_;
        // Deferred: the next time-ordered Tube cycle would fall past the deadline, so stop and let
        // the next batch resume it. Waiting: WAIT has reached the deadline with no interrupt.
        if (status == ns32k::StepStatus::Deferred || status == ns32k::StepStatus::Waiting) break;
    }
}

uint64_t Tube32016::step_one() {
    if (ula_.coprocessor_reset_active()) {  // held by PRST.
        count_event();
        return 0;
    }
    sample_interrupts();
    const ns32k::Clock before = cpu_.clock();
    // A finite deadline far past any one instruction, so a Tube cycle is never deferred (nothing is
    // due with the host paused, and the next host batch pays off the clocks spent). It must be
    // finite because WAIT moves the clock to the deadline (the core's interface note), so an
    // infinite one would run the clock away; kStepHorizon caps a stepped WAIT's jump instead.
    cpu_.step(before + kStepHorizon);
    ++instructions_;
    return static_cast<uint64_t>(cpu_.clock() - before);
}

bool Tube32016::step_watched(ns32k::Clock deadline) {
    // A breakpoint is asked at the instruction boundary, before the instruction runs; the hit
    // callback pauses the core, which stops the batch. A mid-instruction resume is not a boundary.
    if (!cpu_.mid_instruction()) {
        stops_->before_instruction(cpu_.get(ns32k::Register::PC));
        if (paused_) {
            ticks_due_ = std::min(ticks_due_, static_cast<uint64_t>(cpu_.clock()) * 2);
            return false;
        }
    }
    const ns32k::StepStatus status = cpu_.step(deadline);
    ++instructions_;
    if (status != ns32k::StepStatus::Deferred) stops_->after_instruction();
    if (paused_) {
        ticks_due_ = std::min(ticks_due_, static_cast<uint64_t>(cpu_.clock()) * 2);
        return false;
    }
    return status != ns32k::StepStatus::Deferred && status != ns32k::StepStatus::Waiting;
}
