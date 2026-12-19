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

#ifndef BEEBIUM_MACHINE_HPP
#define BEEBIUM_MACHINE_HPP

#include "BatteryBackedUnit.hpp"
#include "BusStretching.hpp"
#include "Clock.hpp"
#include "ClockBinding.hpp"
#include "CpuBinding.hpp"
#include "DebugVariable.hpp"
#include "ProgramCounterHistogram.hpp"
#include "Types.hpp"
#include "Via6522.hpp"
#include "VideoBinding.hpp"
#include "WakeSignal.hpp"
#include "econet/EconetConcepts.hpp"
#include "serial/SerialConcepts.hpp"

#include <6502/6502.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace beebium {

// IRQ device mask for M6502_SetDeviceIRQ
// The 6502 library supports multiple IRQ sources; each bit represents one source.
// Bit 0: System VIA IRQ, Bit 1: User VIA IRQ, Bit 2: Tube HIRQ
constexpr uint8_t kIrqDeviceMask = 0x07;

// NMI device mask for M6502_SetDeviceNMI
// The 6502 library supports multiple NMI sources; we use separate bits for each source.
// Bit 0: Disc controller NMI (WD1770 INTRQ on Model B+, 8271 on Model B)
// Bit 1: Econet ADLC NMI (MC6854 IRQ gated through INTON/INTOFF flip-flop)
constexpr uint8_t kDiscNmiDeviceMask = 0x01;
constexpr uint8_t kEconetNmiDeviceMask = 0x02;

// Breakpoint hit callback: called on the rare path when a breakpoint address matches.
// Receives the entry (for condition evaluation) and the PC.
using BreakpointHitCallback = std::function<void(const BreakpointEntry& bp, uint32_t pc)>;

// Machine reset callback: invoked at the end of reset()/soft_reset() so a client
// can learn the emulated machine has been reset (however initiated - the Break
// key, a Reset RPC, power-on) and resync, the same way it does at boot. `hard`
// is true for a power-on/hard reset() and false for a soft_reset() (Break). The
// callback fires when the reset is applied, before the MOS re-initialisation
// code runs, so an observer that needs the re-initialised state should let it
// settle (as the boot-time resync already does).
using MachineResetCallback = std::function<void(bool hard)>;

// Called on the emulation thread when the guest first asks for typed input
// after a reset (see Machine::note_guest_ready()).
using GuestReadyCallback = std::function<void()>;

// Watchpoint hit callback: same type as CpuBinding's inline check callback
using WatchpointHitCallback = CpuWatchpointHitCallback;

// Machine state that can be serialized/deserialized.
// Parameterized by MemoryPolicy to include memory state.
template<typename MemoryPolicy>
struct MachineState {
    M6502 cpu{};
    MemoryPolicy memory;
    uint64_t cycle_count = 0;
};

// Core BBC Micro emulator, parameterized by CPU and Memory policies.
//
// CpuPolicy must provide:
//   - static constexpr const M6502Config* config
//
// MemoryPolicy must provide:
//   - uint8_t read(uint16_t addr) const
//   - void write(uint16_t addr, uint8_t value)
//   - void reset()
//   - system_via, user_via members (Via6522)
//   - irq_aggregator() method returning aggregator with poll()
//
template<typename CpuPolicy, typename MemoryPolicy>
class Machine {
public:
    // Policy type aliases for external access
    using Cpu = CpuPolicy;
    using Memory = MemoryPolicy;

    // A 6522's interrupt reaches the 6502 one 2 MHz cycle after the VIA
    // raises it, on the Model B as on the Master. Measured on a real Master
    // (the bus trial disc's test 4, #303) and on a real Model B (Tom Walker's
    // timer test, Stardot "Nightshade protection [technical]" p4855, run by
    // BeebInC p4857/p4860: &4004 = &07, &4005 = &14; #327).
    static constexpr unsigned IRQ_INPUT_DELAY_CYCLES = 1;

    using State = MachineState<MemoryPolicy>;
    using CpuBindingType = CpuBinding<MemoryPolicy>;
    using VideoBindingType = VideoBinding<MemoryPolicy>;

    // System clock type: CPU, VIAs, and video all subscribe
    using SystemClockType = Clock<
        ClockBinding<CpuBindingType>,
        ClockBinding<Via6522>,
        ClockBinding<Via6522>,
        ClockBinding<VideoBindingType>
    >;

    Machine()
        : state_()
        , cpu_binding_(state_.cpu, state_.memory)
        , video_binding_(state_.memory)
        , system_clock_(make_system_clock())
    {
        // Stamp each vsync edge -- in the pixel stream, and for the beam
        // position -- with the emulated cycle.
        video_binding_.set_cycle_source(&state_.cycle_count);
        setup_callbacks();
        reset();
    }

    // VideoBinding is constructed explicitly, taking Hardware by reference, and
    // owns a VideoRenderer for pixel generation.

    ~Machine() {
        M6502_Destroy(&state_.cpu);
    }

    // Non-copyable (contains M6502 with pointers)
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // =========================================================================
    // Reset methods
    // =========================================================================

    // Power-on reset: clear RAM and reset all devices including System VIA.
    // This is the full initialization state, equivalent to powering off and on.
    // MOS will detect the cleared System VIA and perform full initialization.
    void reset() {
        M6502_Init(&state_.cpu, CpuPolicy::config);
        M6502_Reset(&state_.cpu);
        state_.memory.reset();
        video_binding_.reset();
        state_.cycle_count = 0;
        reset_cycle_.store(0, std::memory_order_relaxed);
        irq_delay_line_ = false;
        in_reset_ = false;
        in_nmi_handler_ = false;
        in_irq_handler_ = false;
        step_over_breakpoints_ = false;
        begin_type_ahead_reset();
        ++sequence_;
        if (on_reset_) on_reset_(/*hard=*/true);
    }

    // Soft reset (Break key): reset CPU and peripherals, but preserve System VIA.
    // The System VIA's preserved state allows MOS to detect this as a warm reset.
    // Does NOT clear RAM - programs and variables survive.
    // This is what happens when the Break key is released.
    //
    // The CPU goes through M6502_Reset only. A 6502 RES preserves A, X, Y and the
    // N V D Z C flags, sets the interrupt-disable flag, lowers S by three (three
    // dummy stack reads) and loads PC from the reset vector at &FFFC. M6502_Init
    // is a power-on state (it memsets the CPU) and must not be used for a reset;
    // config/fns/interrupt_tfn were established by the power-on reset() and
    // persist across a soft reset.
    void soft_reset() {
        // Break pressed has already begun the type-ahead reset, and anything
        // typed while it was held is for the new session.
        if (!in_reset_) begin_type_ahead_reset();
        M6502_Reset(&state_.cpu);
        state_.memory.soft_reset();
        video_binding_.reset();
        // Do NOT reset cycle_count - maintains timing continuity
        reset_cycle_.store(state_.cycle_count, std::memory_order_relaxed);
        in_reset_ = false;
        in_nmi_handler_ = false;
        in_irq_handler_ = false;
        step_over_breakpoints_ = false;
        ++sequence_;
        if (on_reset_) on_reset_(/*hard=*/false);
    }

    // =========================================================================
    // Break key handling (directly connected to reset circuit)
    // =========================================================================

    // Assert Break key (hold reset line low, halting CPU)
    // While Break is held, the CPU is frozen - step() will not execute instructions.
    //
    // Called from the KeyboardService gRPC thread; the emulation loop may be
    // mid-cycle calling cpu.tfn. Pause and drain the loop before mutating CPU
    // state so we don't race against `(*cpu.tfn)(&cpu)`. Restore the original
    // paused state on exit so a debugger pause is preserved.
    void break_down() {
        with_emulation_paused([this] {
            in_reset_ = true;
            M6502_Halt(&state_.cpu);
            reset_cycle_.store(state_.cycle_count, std::memory_order_relaxed);
            // A key down when Break is released is a reset option, not input,
            // and a line typed into the old session must not finish in the
            // new one: type-ahead stops here and discards what is queued.
            begin_type_ahead_reset();
            ++sequence_;
        });
    }

    // Release Break key (begin reset sequence)
    // This always performs a soft reset - hardware does NOT distinguish Ctrl-Break.
    // The System VIA is preserved, and MOS checks the keyboard matrix during its
    // reset sequence. If Ctrl is held, MOS itself clears the VIA configuration
    // to force a "hard reset" behavior.
    //
    // soft_reset() mutates CPU state (tfn, S, flags), so it MUST run while the
    // emulation loop is idle: otherwise a torn read of cpu.tfn, or a call through
    // a half-updated tfn, races against `(*cpu.tfn)(&cpu)` and can crash the
    // server (issues #27 / #39). with_emulation_paused() provides that exclusion.
    void break_up() {
        with_emulation_paused([this] {
            soft_reset();
        });
    }

    // Emulated cycles since the last reset began: power-on, or Break pressed
    // and then released. A client budgets its wait for the guest to become
    // ready for input against it.
    uint64_t cycles_since_reset() const {
        return state_.cycle_count - reset_cycle_.load(std::memory_order_relaxed);
    }

    // Check if Break key is currently held (CPU halted)
    bool is_in_reset() const {
        return in_reset_;
    }

    // Each of the machine's Tube sockets: the Tube, and a second one where
    // the machine has it (the Master's internal Tube). Both run in host time
    // whichever the host can reach, so a coprocessor on the other one runs on
    // unreached.
    template <typename F>
    void for_each_tube_socket(F&& f) {
        f(state_.memory.tube_socket);
        if constexpr (requires { state_.memory.internal_tube_socket; }) {
            f(state_.memory.internal_tube_socket);
        }
    }

    // Notified each time the machine publishes its progress (see
    // publish_progress()), so a consumer of the video output, the server's
    // render loop, can sleep until there is output to take.
    WakeSignal& progress_signal() { return progress_signal_; }

    // Execute one CPU cycle, its count in the sequence number and its pixel
    // batches published at once.
    void step() {
        step_cycle();
        publish_progress();
    }

private:
    // Execute one CPU cycle. Its count in the sequence number waits in
    // unpublished_steps_, and its pixel batches are staged in the video
    // output queue, until publish_progress(): run() publishes before every
    // point where a debugger or the frame renderer can observe the machine,
    // and step() at once.
    void step_cycle() {
        // Advance host time in the Tube socket, as the first action on every
        // path. cycle_count advances by exactly one per step(). The socket runs
        // the coprocessor in batches of up to MAX_COPROCESSOR_SKEW host cycles
        // (Step 3), and exactly before any host register access; between those
        // points the coprocessor lags by fewer than that bound, which the skew
        // contract permits.
        for_each_tube_socket([&](auto& socket) { socket.host_cycle(state_.cycle_count); });

        // Clock devices on an expansion board (e.g. the Integra-B real-time
        // clock) on every cycle, including stretch cycles.
        if constexpr (requires { state_.memory.tick_expansion_devices(); }) {
            state_.memory.tick_expansion_devices();
        }

        // Handle 1MHz bus stretch cycles.
        // During stretch, CPU is halted. VIAs have already been pre-ticked
        // by CpuBinding before the memory access, so we only tick video here.
        if (stretch_cycles_remaining_ > 0) {
            tick_stretch_cycle();
            --stretch_cycles_remaining_;
            ++state_.cycle_count;
            ++unpublished_steps_;
            return;
        }

        // The coprocessor has already been run forward to this host cycle at
        // the top of step(), so its register writes are visible before the
        // host CPU ticks (B2 ordering).

        // Pass current cycle to CpuBinding for 1MHz synchronization calculations
        cpu_binding_.set_current_cycle(state_.cycle_count);

        // Tick host CPU - this may pre-tick VIAs for 1MHz synchronization
        const bool is_rising = (state_.cycle_count & 1) != 0;
        if (is_rising) {
            cpu_binding_.tick_rising();
        } else {
            cpu_binding_.tick_falling();
        }

        // Tick order matters for same-cycle vsync detection:
        // - On rising edge: VIA ticks (no video)
        // - On falling edge: Video ticks FIRST (updates vsync), then VIA (detects edge)
        // This matches jsbeeb where setVBlankInt() is called from video.polltime()
        // and immediately triggers VIA CA1 edge detection on the same cycle.
        if (is_rising) {
            // Rising edge: VIA + video (in 2MHz character clock modes)
            // In 2MHz mode the CRTC must tick every 2MHz cycle, not just
            // on falling edges. Without this, bitmap modes produce 25 Hz
            // VSYNC instead of 50 Hz.
            if (video_binding_.clock_rate() == ClockRate::Rate_2MHz) {
                video_binding_.tick_falling();
            }
            if (!cpu_binding_.system_via_pre_ticked()) {
                state_.memory.system_via.tick_rising();
            }
            if (!cpu_binding_.user_via_pre_ticked()) {
                state_.memory.user_via.tick_rising();
            }
        } else {
            // Falling edge: Video first (updates vsync), then VIA (detects edge)
            video_binding_.tick_falling();
            // Skip only the VIA that was pre-ticked by CpuBinding
            if (!cpu_binding_.system_via_pre_ticked()) {
                state_.memory.system_via.tick_falling();
            }
            if (!cpu_binding_.user_via_pre_ticked()) {
                state_.memory.user_via.tick_falling();
            }
        }

        // Tick sound chip at 2 MHz if audio output is enabled (stretch cycles
        // tick it in tick_stretch_cycle)
        if (state_.memory.audio_buffer) {
            state_.memory.sound_chip.tick(state_.memory.audio_frames);
        }

        // Tick the type-ahead queue to process queued keystrokes
        note_guest_ready();
        state_.memory.system_via_peripheral.tick_type_ahead();

        // Tick Econet ADLC at 2MHz (no-op when socket is empty).
        // The ADLC sits on the 2MHz bus at &FEA0-&FEBF and needs clocking
        // on every E-clock edge to drive the byte trickle timer.
        if constexpr (HasEconetSocket<MemoryPolicy>) {
            if (is_rising) {
                state_.memory.econet_socket.tick_rising();
            } else {
                state_.memory.econet_socket.tick_falling();
            }
        }

        // Tick the serial ACIA + Serial ULA at 2MHz. The Serial ULA owns the
        // transmit/receive bit clocks; exactly one of tick_rising/tick_falling
        // fires per 2MHz cycle, so the bit clock advances once per CPU cycle.
        // The ACIA IRQ is sampled below via poll_irq() (shared CPU IRQ line).
        if constexpr (HasSerialSocket<MemoryPolicy>) {
            if (is_rising) {
                state_.memory.serial_socket.tick_rising();
            } else {
                state_.memory.serial_socket.tick_falling();
            }
        }

        // Check if the CPU's memory access triggered bus stretching
        if (cpu_binding_.needs_stretch()) {
            // The accessed VIA (if any) was pre-ticked by CpuBinding for
            // synchronization. During stretch cycles, we must continue ticking
            // the non-accessed VIA(s) so their timers don't lose cycles.
            stretch_cycles_remaining_ = cpu_binding_.stretch_cycle_count();
            stretch_via_pre_tick_mask_ = cpu_binding_.via_pre_tick_mask();
            cpu_binding_.clear_stretch();
        }

        // IRQ handling - poll aggregator and set CPU IRQ line
        update_irq(delayed_irq(irq_level()));

        // NMI handling — disc controller at 1MHz, Econet at 2MHz.
        //
        // Disc NMI: only update on 1MHz clock edges (every other 2MHz cycle).
        // The WD1770 disc controller runs at 1MHz. Updating NMI every 2MHz cycle
        // causes DRQ to toggle too rapidly: after the NMI handler reads the data
        // register (clearing DRQ), the next tick() would immediately set DRQ for
        // the next byte, creating a new falling edge on /NMI before the handler
        // completes RTI. This causes NMIs to stack up infinitely.
        if ((state_.cycle_count & 1) == 0) {
            update_disc_nmi(state_.memory.poll_nmi() != 0);
        }

        // Econet NMI: update every 2MHz cycle (ADLC is a 2MHz device).
        // The ADLC IRQ output is gated through the INTON/INTOFF flip-flop
        // in EconetSocket::nmi_pending(). When all three conditions are met
        // (socket enabled, NMI flip-flop set, ADLC IRQ active), NMI is asserted.
        if constexpr (HasEconetSocket<MemoryPolicy>) {
            update_econet_nmi();
        }

        // Interrupt handler tracking: detect entry via M6502ReadType_Interrupt
        // and exit via RTI (opcode $40).  NMI has priority: if nmi_flags is
        // set at interrupt entry, it's an NMI; otherwise it's IRQ/BRK.
        if (state_.cpu.read == M6502ReadType_Interrupt) {
            if (state_.cpu.nmi_flags != 0) {
                in_nmi_handler_ = true;
            } else {
                in_irq_handler_ = true;
            }
        }
        if (M6502_IsAboutToExecute(&state_.cpu) && state_.cpu.dbus == 0x40) {
            // RTI: NMI exit takes priority (NMI can nest inside IRQ).
            if (in_nmi_handler_) {
                in_nmi_handler_ = false;
            } else if (in_irq_handler_) {
                in_irq_handler_ = false;
            }
        }

        ++state_.cycle_count;
        ++unpublished_steps_;
    }

public:
    // Publish what the machine has done since the last publish: the pixel
    // batches staged in the video output queue (one release store), and the
    // cycles run, added to the sequence number. Called only by the thread
    // executing the machine, or with it quiesced, as are the steps it
    // publishes. The relaxed add is ordered for other readers by the same
    // handover (a quiesce, a pause) that makes the machine state itself safe
    // to read, and, being a read-modify-write, loses nothing to a concurrent
    // pause() or resume(). The emulation thread only parks, for a pause or a
    // quiesce, after run() has returned, so a stopped machine has no batch
    // left unpublished.
    //
    // Between publishes the staged batches hold their slots; the renderer also
    // publishes every VideoRenderer::kMaxStagedBatches, so a long run holds
    // no more than that of the queue's 262,144.
    //
    // A consumer waiting on progress_signal() (the server's render loop) is
    // woken by each publish; one that is not waiting costs a fence and a load.
    void publish_progress() {
        video_binding_.publish_output();
        progress_signal_.notify();
        if (unpublished_steps_ == 0) return;
        sequence_.fetch_add(unpublished_steps_, std::memory_order_relaxed);
        unpublished_steps_ = 0;
    }

    // Execute for the given number of cycles, or until paused (e.g., by a
    // breakpoint, a watchpoint or the debugger's Stop).
    //
    // A run always ends at an instruction boundary (or on a halted CPU, which
    // has none): a debugger never presents a partial instruction (issue #79).
    // Reaching the cycle target part-way through an instruction runs on to the
    // end of it, so a run can overshoot its target by up to one instruction; the
    // pacing loop charges the cycles actually run. A pause part-way through an
    // instruction -- a Stop, or a watchpoint firing on one of its bus accesses --
    // completes that instruction with breakpoint and watchpoint callbacks
    // suppressed, so a stop reports post-instruction state, the access a
    // watchpoint reports has already happened, and an RMW instruction's second
    // access cannot fire the watchpoint again. Only single-cycle step() calls
    // (the debugger's StepCycle) leave the CPU mid-instruction.
    void run(uint64_t cycles) {
        // Raising in_run_ and then testing paused_ pairs with a quiescer's
        // raising paused_ and then testing in_run_ (wait_until_idle): both
        // stores and both loads are seq_cst, so at least one thread sees the
        // other's flag (see wait_until_idle).
        struct RunGuard {
            std::atomic<bool>& flag;
            RunGuard(std::atomic<bool>& f) : flag(f) { flag.store(true, std::memory_order_seq_cst); }
            ~RunGuard() { flag.store(false, std::memory_order_release); }
        } guard{in_run_};

        // A step-over with no breakpoints to step over is spent: left armed, it
        // would skip a breakpoint added later at an instruction reached at the
        // same cycle count (issue #202). Tested only when not paused, which
        // the in_run_ handshake makes safe to read and write.
        if (step_over_breakpoints_ && breakpoint_entries_.empty() && !paused_.load())
            step_over_breakpoints_ = false;

        const uint64_t target = state_.cycle_count + cycles;
        while (!paused_.load()) {
            if (state_.cycle_count >= target && !mid_instruction()) break;
            // Breakpoint evaluation. Nothing here runs when no breakpoints are
            // installed, so an unwatched machine pays nothing per cycle.
            if (!breakpoint_entries_.empty()) {
                if (M6502_IsAboutToExecute(&state_.cpu)) {
                    // Running: check breakpoints before step(), when all register
                    // updates from the previous instruction have been applied by
                    // the T0 tfn that set read=Opcode. Use opcode_pc (the address
                    // of the opcode about to be decoded), not pc (already advanced
                    // past it by M6502_NextInstruction's post-increment). A
                    // running CPU only ever stops at an instruction boundary, so
                    // a `cycles >= N` condition can be up to one instruction late
                    // and the state is always that of a completed instruction.
                    // The instruction a resume stepped over is not evaluated.
                    const bool stepping_over =
                        std::exchange(step_over_breakpoints_, false) &&
                        state_.cycle_count == step_over_cycle_;
                    uint16_t pc = state_.cpu.opcode_pc.w;
                    bool hit_stop = false;
                    for (auto& bp : breakpoint_entries_) {
                        if (stepping_over || bp.start > pc) break;  // sorted by start
                        if (bp.matches(pc)) {
                            if (!bp.condition) publish_progress();
                            if (on_breakpoint_hit_) on_breakpoint_hit_(bp, pc);
                            if (paused_.load()) { hit_stop = true; break; }
                        }
                    }
                    if (hit_stop) break;  // fall through to the sync below
                } else if (M6502_IsHalted(&state_.cpu)) {
                    // Halted (Break held, or jammed on a KIL opcode): there are
                    // no instruction boundaries, so ONLY a whole-address-space
                    // conditional breakpoint is evaluated -- and then every cycle,
                    // because a cycle budget is a property of emulated time, not
                    // of an address. A halted CPU has no instruction in flight, so
                    // stopping at an exact cycle is well defined. Unconditional or
                    // partial-range breakpoints are skipped here: the PC is static
                    // while halted and they would fire spuriously (issue #79). The
                    // hit_count of an evaluated breakpoint still increments per
                    // cycle here, consistent with it being evaluated. The running
                    // path above pays only one M6502_IsHalted() test on the cycles
                    // that are not opcode fetches, and no condition evaluation.
                    bool hit_stop = false;
                    for (auto& bp : breakpoint_entries_) {
                        if (bp.start == 0 && bp.end == 0x10000 && bp.condition) {
                            if (on_breakpoint_hit_)
                                on_breakpoint_hit_(bp, state_.cpu.opcode_pc.w);
                            if (paused_.load()) { hit_stop = true; break; }
                        }
                    }
                    if (hit_stop) break;
                }
            }

            step_cycle();
        }
        publish_progress();

        // Paused part-way through an instruction: complete it quietly.
        finish_instruction();

        // The host has stopped (chunk finished, paused, or a breakpoint/
        // watchpoint hit). Sync the coprocessor to the host so a stopped
        // machine presents both processors at the same time to the debugger
        // and to GetTubeState.
        for_each_tube_socket([&](auto& socket) { socket.run_coprocessor_until(state_.cycle_count); });
    }

    // True while an instruction is part-way through its cycles: neither about
    // to fetch an opcode nor halted (a halted CPU has no instruction in flight).
    bool mid_instruction() const {
        return !M6502_IsAboutToExecute(&state_.cpu) && !M6502_IsHalted(&state_.cpu);
    }

    // Complete an instruction left part-way through, with watchpoint callbacks
    // suppressed (breakpoints are only checked by run(), never here). A no-op at
    // an instruction boundary or on a halted CPU. Call only from the thread
    // executing the machine, or with it quiesced.
    void finish_instruction() {
        if (!mid_instruction()) return;
        cpu_binding_.set_watchpoints_suppressed(true);
        do {
            step();
        } while (mid_instruction());
        cpu_binding_.set_watchpoints_suppressed(false);
    }

    // Execute one complete instruction (variable cycles)
    // Returns the number of cycles taken
    uint64_t step_instruction() {
        in_run_.store(true, std::memory_order_seq_cst);
        const uint64_t start = state_.cycle_count;
        do {
            step();
        } while (!M6502_IsAboutToExecute(&state_.cpu));
        in_run_.store(false, std::memory_order_release);
        return state_.cycle_count - start;
    }

    // Called by the debugger after a single-step batch (StepInstruction /
    // StepCycle), the symmetric partner of prepare_for_step(). Syncs the
    // coprocessor to the host so a single-stepped machine shows both processors
    // within a cycle of each other. (CpuDebugTarget provides a no-op
    // finish_step(); only the host has a coprocessor to sync.)
    void finish_step() {
        for_each_tube_socket([&](auto& socket) { socket.run_coprocessor_until(state_.cycle_count); });
    }

    // State access
    const State& state() const { return state_; }
    State& state() { return state_; }

    // The machine's battery-backed units (BatteryBackedUnit), or none for a
    // machine whose hardware keeps nothing while it is switched off.
    std::vector<BatteryBackedUnit*> battery_units() {
        if constexpr (requires(MemoryPolicy& memory) { memory.battery_units(); }) {
            return state_.memory.battery_units();
        } else {
            return {};
        }
    }

    // CPU access
    const M6502& cpu() const { return state_.cpu; }
    M6502& cpu() { return state_.cpu; }

    // Memory access
    const MemoryPolicy& memory() const { return state_.memory; }
    MemoryPolicy& memory() { return state_.memory; }

    // Cycle counter
    uint64_t cycle_count() const { return state_.cycle_count; }

    // Sequence counter (increments on any mutation, for change detection).
    // Emulated cycles are counted after a step(), after a run(), and before
    // the callback for an unconditional breakpoint or watchpoint; a conditional
    // one's callback publishes for itself (set_breakpoint_hit_callback).
    // A read from another thread while the machine runs sees a value up to one
    // run behind.
    uint64_t sequence() const { return sequence_.load(); }

    // Debug pause/resume for debugger integration.
    //
    // Pause state has two independent sources, kept apart so neither can lose
    // the other's intent (see paused_ and the members below):
    //  - user_paused_: the logical pause a debugger client sets with pause()
    //    and clears with resume(). is_paused() reports this.
    //  - quiesce_depth_: raised by with_emulation_paused while a caller mutates
    //    machine state the emulation thread would otherwise touch.
    // The emulation loop reads the derived flag paused_ == (user_paused_ ||
    // quiesce_depth_ > 0), recomputed under debug_mutex_ whenever either source
    // changes. Reporting only the logical state means a transient quiesce does
    // not make the machine look stopped to a client, and a resume() cannot
    // release a machine another caller is still quiescing.
    bool is_paused() const { return user_paused_.load(std::memory_order_acquire); }

    void pause() {
        std::lock_guard<std::mutex> lock(debug_mutex_);
        user_paused_.store(true, std::memory_order_release);
        recompute_paused_locked();
        // Present both processors at the same cycle when we can prove the
        // emulation thread is idle and no quiescer owns the machine. The lock is
        // held across the sync so a quiescing caller cannot begin touching
        // machine state while we drive the coprocessor. When the emulation loop
        // owns execution (in_run_/emulation_busy_) or a quiesce is in progress,
        // that owner is responsible for the coprocessor instead.
        if (!in_run_.load(std::memory_order_acquire) &&
            !emulation_busy_.load(std::memory_order_acquire) &&
            quiesce_depth_ == 0) {
            for_each_tube_socket([&](auto& socket) { socket.run_coprocessor_until(state_.cycle_count); });
        }
        ++sequence_;
    }

    void resume() {
        {
            std::lock_guard<std::mutex> lock(debug_mutex_);
            user_paused_.store(false, std::memory_order_release);
            recompute_paused_locked();
        }
        // Wake wait_if_paused so it re-tests paused_: it stays parked if a
        // quiesce is still in progress, and runs on otherwise.
        debug_cv_.notify_all();
        ++sequence_;
    }

    // Called by the debugger before a single-step batch, the partner of
    // finish_step(). The host has nothing to resync before stepping.
    void prepare_for_step() {}

    // Wait until the emulation thread is idle: neither inside run() (in_run_)
    // nor doing per-iteration work outside run() under an EmulationBusyScope
    // (emulation_busy_). Call from a quiescing thread after raising the pause so
    // the body that follows runs single-threaded against machine state.
    //
    // The quiescer stores paused_ and then loads in_run_; run() stores in_run_
    // and then loads paused_. That is the store-buffer pattern: with only
    // release stores and acquire loads each thread may read the other's flag
    // before its own store is visible, so run() starts unpaused while the
    // quiescer sees it idle and mutates under it (#177; on arm64 an acquire
    // load compiles to LDAPR, which may complete before an earlier STLR). All
    // four operations are seq_cst, which forbids that outcome: one of the two
    // loads sees the other thread's store. emulation_busy_ needs no such care
    // -- EmulationBusyScope sets it under debug_mutex_, which orders it -- but
    // its load is seq_cst too so the loop reads as one argument.
    void wait_until_idle() {
        while (in_run_.load(std::memory_order_seq_cst) ||
               emulation_busy_.load(std::memory_order_seq_cst)) {
            std::this_thread::yield();
        }
    }

    // Run `f` with the emulation thread guaranteed not to be touching machine
    // state. The machine is quiesced for the duration of `f` and its prior
    // logical pause state is left untouched afterwards, so a debugger that had
    // stopped the machine stays stopped and one that was running runs on.
    //
    // Use this from any thread (a gRPC service, an extension dispatcher) that
    // mutates CPU/memory/device state the emulation loop may read or write.
    // Never call it from the emulation thread itself: it waits for that thread
    // to go idle and would wait for itself forever.
    template<typename F>
    void with_emulation_paused(F&& f) {
        // Serialise distinct quiescing callers, so only one body runs against
        // machine state at a time. The mutex is RECURSIVE by necessity, not
        // convenience: a quiescing body may legitimately call a Machine mutator
        // that itself quiesces on the same thread -- e.g. DebuggerService's
        // with_execution_change wraps a handler that calls
        // Machine::set_watchpoint_entries, which is itself a with_emulation_paused.
        // A non-recursive mutex would self-deadlock on that nesting. Do not
        // "fix" it to std::mutex.
        std::lock_guard<std::recursive_mutex> quiesce_lock(quiesce_mutex_);
        begin_quiesce();
        wait_until_idle();
        // Restore the derived pause flag however `f` returns (including by
        // throwing), so an exception in a mutator cannot strand the machine
        // paused.
        struct EndQuiesceGuard {
            Machine* machine;
            ~EndQuiesceGuard() { machine->end_quiesce(); }
        } end_guard{this};
        f();
    }

    // Block until not paused - call from emulation loop.
    // Returns immediately if shutdown is requested, allowing clean exit.
    /// Block while the debugger has paused execution. Returns true if it
    /// actually blocked (the machine was paused), so the caller can re-anchor
    /// timing that must not count the paused interval (see the pacing clock).
    // `on_wake` runs on each pass of the wait, so housekeeping the emulation
    // loop would otherwise perform every iteration keeps running while the
    // machine is paused. A safe eject, for instance, must still complete on a
    // paused machine: the drive is standing still, which is precisely when it
    // is safe to let the disc go.
    bool wait_if_paused(const std::function<void()>& on_wake = {}) {
        std::unique_lock<std::mutex> lock(debug_mutex_);
        bool blocked = false;
        while (paused_.load() && !shutdown_requested_.load()) {
            blocked = true;
            // Run housekeeping only when the pause is purely logical. While a
            // quiescer holds the machine (quiesce_depth_ > 0) its body may be
            // mutating exactly the device state on_wake would touch (e.g. a disc
            // controller being ejected vs. a drive tick), so on_wake must stand
            // down. The busy flag is raised under debug_mutex_ so a quiescer
            // that acquires the lock next sees us busy and wait_until_idle waits
            // for on_wake to finish before its body runs.
            if (on_wake && quiesce_depth_ == 0) {
                emulation_busy_.store(true, std::memory_order_release);
                lock.unlock();
                on_wake();
                emulation_busy_.store(false, std::memory_order_release);
                lock.lock();
                if (!paused_.load() || shutdown_requested_.load()) {
                    break;
                }
            }
            debug_cv_.wait_for(lock, std::chrono::milliseconds(100));
        }
        return blocked;
    }

    // Request clean shutdown - unblocks wait_if_paused()
    void request_shutdown() {
        shutdown_requested_.store(true);
        debug_cv_.notify_all();  // Wake up any blocked wait_if_paused()
    }

    // Check if shutdown has been requested
    bool shutdown_requested() const { return shutdown_requested_.load(); }

    // CPU register accessors (debugger convenience)
    uint8_t a() const { return state_.cpu.a; }
    uint8_t x() const { return state_.cpu.x; }
    uint8_t y() const { return state_.cpu.y; }
    uint8_t sp() const { return state_.cpu.s.b.l; }
    uint16_t pc() const { return state_.cpu.opcode_pc.w; }
    uint8_t p() const { return state_.cpu.p.value; }

    // Interrupt handler tracking
    bool in_nmi_handler() const { return in_nmi_handler_; }
    bool in_irq_handler() const { return in_irq_handler_; }

    // CPU register setters (for debugger) - each increments sequence_
    void set_a(uint8_t value) { state_.cpu.a = value; ++sequence_; }
    void set_x(uint8_t value) { state_.cpu.x = value; ++sequence_; }
    void set_y(uint8_t value) { state_.cpu.y = value; ++sequence_; }
    void set_sp(uint8_t value) { state_.cpu.s.b.l = value; ++sequence_; }
    // Setting the PC stands for the opcode fetch at it: the opcode is loaded
    // here, so a policy that latches state at opcode fetches (the B+'s shadow
    // RAM) is told, as CpuBinding tells it of a fetch the CPU makes.
    void set_pc(uint16_t value) {
        state_.cpu.opcode_pc.w = value;
        state_.cpu.pc.w = value + 1;
        if constexpr (HasOpcodeFetchLatch<MemoryPolicy>) {
            state_.memory.note_opcode_fetch(value);
        }
        state_.cpu.dbus = state_.memory.peek(value);
        ++sequence_;
    }
    void set_p(uint8_t value) { state_.cpu.p.value = value; ++sequence_; }

    // Direct memory access (convenience)
    // Note: read() is non-const because some devices have read side effects (e.g., VIA interrupt flags)
    uint8_t read(uint16_t addr) { return state_.memory.read(addr); }
    void write(uint16_t addr, uint8_t value) { state_.memory.write(addr, value); ++sequence_; }
    // For a memory policy whose routing depends on the program counter.
    void write_with_pc(uint16_t addr, uint8_t value, uint16_t pc) {
        state_.memory.write_with_pc(addr, value, pc);
        ++sequence_;
    }
    void write_region(std::string_view name, uint32_t address, uint8_t value) {
        state_.memory.write_region(name, address, value);
        ++sequence_;
    }

    // Side-effect-free read for debugger inspection
    uint8_t peek(uint16_t addr) const { return state_.memory.peek(addr); }

    // Breakpoint entry management. The emulation loop iterates this vector every
    // instruction boundary, so the swap must happen with that thread idle:
    // with_emulation_paused parks it across the swap. It must therefore NOT be
    // called from the emulation thread itself (it would wait for itself forever);
    // the breakpoint/watchpoint hit callbacks, which run on that thread, only
    // read entries and increment hit_count -- they never call these mutators.
    void set_breakpoint_entries(std::vector<BreakpointEntry> entries) {
        std::sort(entries.begin(), entries.end(),
                  [](const BreakpointEntry& a, const BreakpointEntry& b) {
                      return a.start < b.start;
                  });
        with_emulation_paused([&] { breakpoint_entries_ = std::move(entries); });
    }

    // The callback is made each time a breakpoint's address matches, and it is
    // the callback that evaluates a condition. An unconditional breakpoint
    // fires, so the run publishes its progress first. A conditional one may be
    // evaluated at every instruction and seldom fire, and each publication can
    // wake the render loop, so the callback calls publish_progress() itself,
    // once it finds the condition true and before it reports the stop (#353).
    void set_breakpoint_hit_callback(BreakpointHitCallback cb) {
        on_breakpoint_hit_ = std::move(cb);
    }

    // Register a callback invoked whenever the machine is reset (reset() /
    // soft_reset()). Set by the server bootstrap to surface a machine-reset
    // event to clients. Not set during construction, so the power-on reset() in
    // the constructor does not fire it.
    void set_guest_ready_callback(GuestReadyCallback cb) {
        on_guest_ready_ = std::move(cb);
    }

    void set_reset_callback(MachineResetCallback cb) {
        on_reset_ = std::move(cb);
    }

    const std::vector<BreakpointEntry>& breakpoint_entries() const { return breakpoint_entries_; }

    // Have the next run step over the breakpoints at the instruction the
    // machine is stopped on, as a debugger's continue does: they stay
    // enabled, but are not evaluated, so not reported again, for that one
    // instruction. Only a machine stopped at that instruction's boundary is
    // affected; one stopped part-way through an instruction runs on to the
    // next, whose breakpoints are evaluated. A run with no breakpoints, and a
    // reset, spend it. Call while paused, before resume().
    void step_over_breakpoints_once() {
        step_over_breakpoints_ = true;
        step_over_cycle_ = state_.cycle_count;
    }

    // Debugger watchpoint entry management. As with breakpoints, the swap runs
    // with the emulation loop paused (it iterates the vector on every bus
    // access); never call from the emulation thread.
    void set_watchpoint_entries(std::vector<WatchpointEntry> entries) {
        std::sort(entries.begin(), entries.end(),
                  [](const WatchpointEntry& a, const WatchpointEntry& b) {
                      return a.start < b.start;
                  });
        with_emulation_paused([&] {
            watchpoint_entries_ = std::move(entries);
            cpu_binding_.set_watchpoint_entries(&watchpoint_entries_);
        });
    }

    // A watchpoint is matched part-way through a cycle of a run. As for a
    // breakpoint, the run publishes its progress before the callback for an
    // unconditional one, and the callback publishes for a conditional one that
    // fires (see set_breakpoint_hit_callback).
    void set_watchpoint_hit_callback(WatchpointHitCallback cb) {
        if (cb) {
            on_watchpoint_hit_ = [this, cb = std::move(cb)](const WatchpointEntry& wp,
                                                            uint32_t addr, uint8_t value,
                                                            bool is_write, uint32_t pc) {
                if (!wp.condition) publish_progress();
                cb(wp, addr, value, is_write, pc);
            };
        } else {
            on_watchpoint_hit_ = nullptr;
        }
        cpu_binding_.set_watchpoint_hit_callback(&on_watchpoint_hit_);
    }

    const std::vector<WatchpointEntry>& watchpoint_entries() const { return watchpoint_entries_; }

    // Direct watchpoint entry management (for C++ tests and in-process use).
    // Adds an entry and re-sorts the vector.
    void add_watchpoint_entry(WatchpointEntry entry) {
        with_emulation_paused([&] {
            watchpoint_entries_.push_back(std::move(entry));
            std::sort(watchpoint_entries_.begin(), watchpoint_entries_.end(),
                      [](const WatchpointEntry& a, const WatchpointEntry& b) {
                          return a.start < b.start;
                      });
            cpu_binding_.set_watchpoint_entries(&watchpoint_entries_);
        });
    }

    void clear_watchpoint_entries() {
        with_emulation_paused([&] {
            watchpoint_entries_.clear();
            cpu_binding_.set_watchpoint_entries(&watchpoint_entries_);
        });
    }

    // PC histogram for instruction execution profiling
    void set_pc_histogram(ProgramCounterHistogram* histogram) { pc_histogram_ = histogram; }
    ProgramCounterHistogram* pc_histogram() const { return pc_histogram_; }

    // Access to bindings for testing/debugging
    CpuBindingType& cpu_binding() { return cpu_binding_; }
    VideoBindingType& video_binding() { return video_binding_; }
    const VideoBindingType& video_binding() const { return video_binding_; }

    // The values a debugger condition can name on this machine
    // (DebugVariable): its hardware's latches, and the beam -- the 6845's
    // position and the field -- common to every model. A condition is judged
    // within a cycle, after that cycle's CPU access and before its CRTC tick,
    // so the beam values are those in effect for the access being judged.
    std::vector<DebugVariable> debug_variables() const {
        auto variables = state_.memory.debug_variables();
        const auto& crtc = state_.memory.crtc;
        variables.insert(variables.end(), {
            {"crtc_row", "The character row the 6845 is scanning (0 to R4).",
             [&crtc] { return uint64_t{crtc.row()}; }},
            {"crtc_column", "The character column the 6845 is scanning (0 to R0).",
             [&crtc] { return uint64_t{crtc.column()}; }},
            {"raster", "The scanline within the character row (0 to R9).",
             [&crtc] { return uint64_t{crtc.raster()}; }},
            {"cycles_since_vsync", "CPU cycles since the field started (the last vsync).",
             [this] { return state_.cycle_count - video_binding_.last_vsync_cycle(); }},
            {"display_enabled", "1 while the 6845's DISPEN is asserted.",
             [&crtc] { return uint64_t{crtc.display_enabled()}; }},
            {"in_vsync", "1 during vertical sync.",
             [&crtc] { return uint64_t{crtc.in_vsync()}; }},
            {"odd_field", "1 during the odd (first) field of an interlaced frame.",
             [this] { return uint64_t{video_binding_.field_odd()}; }},
            {"field", "Vsyncs since the machine started; no reset, Break included, clears it.",
             [this] { return video_binding_.field_count(); }},
        });
        return variables;
    }

    // RAII scope the emulation thread holds around the per-iteration work it
    // performs outside run() -- ticking disc drives, adjusting emulation speed --
    // and the run() call itself. It generalises run()'s in_run_ guard so
    // wait_until_idle(), and therefore every quiescing caller, treats the
    // emulation thread as busy for everything it touches, not only run().
    //
    // Construction re-tests paused_ under debug_mutex_: if a quiescer raised the
    // pause in the window since the loop last checked, the scope is inactive and
    // the caller must skip the work and loop back to wait_if_paused rather than
    // touch machine state. Testing the flag and setting the busy flag under the
    // same lock closes the window between the loop's pause check and the work.
    class EmulationBusyScope {
    public:
        explicit EmulationBusyScope(Machine& machine) : machine_(&machine) {
            std::lock_guard<std::mutex> lock(machine_->debug_mutex_);
            if (machine_->paused_.load(std::memory_order_acquire)) {
                return;  // a quiescer owns the machine; stay out of its way
            }
            machine_->emulation_busy_.store(true, std::memory_order_release);
            active_ = true;
        }
        ~EmulationBusyScope() {
            if (active_) {
                machine_->emulation_busy_.store(false, std::memory_order_release);
            }
        }
        EmulationBusyScope(const EmulationBusyScope&) = delete;
        EmulationBusyScope& operator=(const EmulationBusyScope&) = delete;

        // True when the scope holds the busy guard; false when a pause was in
        // effect at construction and the caller must not touch machine state.
        bool active() const { return active_; }

    private:
        Machine* machine_;
        bool active_ = false;
    };

private:
    // Recompute the derived pause flag the emulation loop reads. Must hold
    // debug_mutex_ so the two sources are sampled atomically together.
    void recompute_paused_locked() {
        // seq_cst: the quiescer's half of the store-buffer pair wait_until_idle
        // describes.
        paused_.store(user_paused_.load(std::memory_order_relaxed) || quiesce_depth_ > 0,
                      std::memory_order_seq_cst);
    }

    // Raise/lower the quiesce count around a with_emulation_paused body.
    void begin_quiesce() {
        std::lock_guard<std::mutex> lock(debug_mutex_);
        ++quiesce_depth_;
        recompute_paused_locked();
    }
    void end_quiesce() {
        bool now_running;
        {
            std::lock_guard<std::mutex> lock(debug_mutex_);
            --quiesce_depth_;
            recompute_paused_locked();
            now_running = !paused_.load(std::memory_order_relaxed);
        }
        // Only the last unwinding quiesce that leaves the machine logically
        // running needs to wake a parked wait_if_paused.
        if (now_running) {
            debug_cv_.notify_all();
        }
    }

    State state_;
    CpuBindingType cpu_binding_;
    VideoBindingType video_binding_;
    SystemClockType system_clock_;

    std::vector<BreakpointEntry> breakpoint_entries_;    // sorted by address, modified only while stopped
    BreakpointHitCallback on_breakpoint_hit_;           // rare-path callback
    // See step_over_breakpoints_once(); set only while paused, read by run().
    bool step_over_breakpoints_ = false;
    uint64_t step_over_cycle_ = 0;
    MachineResetCallback on_reset_;                     // fired on reset()/soft_reset()
    GuestReadyCallback on_guest_ready_;                 // fired by note_guest_ready()
    std::atomic<uint64_t> reset_cycle_{0};              // see cycles_since_reset()

    // The guest is ready for typed input from the first time, after a reset,
    // that it removes a character from the MOS keyboard buffer: an opcode
    // fetch at the address in the REMV vector (&022C) with X = 0 (the
    // keyboard buffer). Every MOS text-input path -- OSRDCH, OSWORD 0, INKEY
    // -- goes through it, whatever the language, and with a Tube the host
    // makes the call for the parasite's language. Reading the vector rather
    // than a fixed address follows a MOS or ROM that moves it (IBOS does).
    // Earlier, during the MOS's reset and its ROMs' reset service calls, a
    // key down is lost or read as a reset option. Costs a check of each
    // instruction boundary only until set, then a test of a plain bool a
    // cycle: guest_ready_seen_ mirrors the type-ahead queue's atomic flag on
    // this thread, which is the only one that sets or clears it (the queue's
    // begin_reset() and mark_guest_ready() are called only from here and
    // begin_type_ahead_reset(), on the thread executing the machine or with
    // it quiesced).
    void note_guest_ready() {
        if (guest_ready_seen_) return;
        auto& type_ahead = state_.memory.system_via_peripheral.type_ahead();
        if (type_ahead.guest_ready()) {
            guest_ready_seen_ = true;
            return;
        }
        if (!M6502_IsAboutToExecute(&state_.cpu)) return;
        const uint16_t remv = static_cast<uint16_t>(
            state_.memory.peek(0x022C) | (state_.memory.peek(0x022D) << 8));
        if (state_.cpu.opcode_pc.w != remv || state_.cpu.x != 0) return;
        type_ahead.mark_guest_ready();
        guest_ready_seen_ = true;
        if (on_guest_ready_) on_guest_ready_();
    }

    // The IRQ sources' level this cycle, with the accessed VIA's level held
    // through a 1 MHz access (CpuBinding::irq_held_through_access).
    bool irq_level() {
        return state_.memory.poll_irq() != 0 || cpu_binding_.irq_held_through_access();
    }

    // The IRQ level the CPU sees this cycle: the level of
    // IRQ_INPUT_DELAY_CYCLES cycles before.
    bool delayed_irq(bool level) {
        static_assert(IRQ_INPUT_DELAY_CYCLES == 1, "only a one-cycle IRQ delay is modelled");
        const bool seen = irq_delay_line_;
        irq_delay_line_ = level;
        return seen;
    }

    // Drive the CPU's IRQ input to the level of the IRQ sources, sampled
    // every cycle. M6502_SetDeviceIRQ sets or clears the device bits and
    // copies them to irq_flags; the core only ever sets irq_flags to
    // device_irq_flags, so when the device bits already hold the level the
    // call changes nothing. The CPU is therefore told only when the level
    // differs from its own record of the line -- never a copy of ours -- and
    // still sees it on the cycle it changes.
    void update_irq(bool wanted) {
        const bool asserted =
            (state_.cpu.device_irq_flags & kIrqDeviceMask) == kIrqDeviceMask;
        const bool released = (state_.cpu.device_irq_flags & kIrqDeviceMask) == 0;
        if (wanted ? !asserted : !released) {
            M6502_SetDeviceIRQ(&state_.cpu, kIrqDeviceMask, wanted ? 1 : 0);
        }
    }

    // Drive the CPU's disc NMI input to the disc socket's level, as sampled
    // on a 1 MHz edge (poll_nmi(), which also ticks the disc controller and
    // the 1 MHz bus, is still called on every such edge). As for Econet
    // below, the CPU is told only when the level differs from its own record
    // of the line, where M6502_SetDeviceNMI would change nothing.
    void update_disc_nmi(bool wanted) {
        const bool asserted = (state_.cpu.device_nmi_flags & kDiscNmiDeviceMask) != 0;
        if (wanted != asserted) {
            M6502_SetDeviceNMI(&state_.cpu, kDiscNmiDeviceMask, wanted ? 1 : 0);
        }
    }

    // Drive the CPU's Econet NMI input to the socket's level. The level is
    // sampled every cycle, but the CPU is told only when it differs from the
    // CPU's own record of the line (device_nmi_flags), which is exactly what
    // M6502_SetDeviceNMI would leave unchanged otherwise: so with no Econet
    // fitted, or nothing pending, a cycle costs the socket's three loads and
    // a compare rather than a call.
    void update_econet_nmi() {
        if constexpr (HasEconetSocket<MemoryPolicy>) {
            const bool wanted = state_.memory.econet_socket.nmi_pending();
            const bool asserted = (state_.cpu.device_nmi_flags & kEconetNmiDeviceMask) != 0;
            if (wanted != asserted) {
                M6502_SetDeviceNMI(&state_.cpu, kEconetNmiDeviceMask, wanted ? 1 : 0);
            }
        }
    }

    // Begin the type-ahead queue's reset (it discards what is queued, and the
    // guest is not ready for input until note_guest_ready() sees it ask), and
    // forget this thread's note that the guest was ready.
    void begin_type_ahead_reset() {
        state_.memory.system_via_peripheral.type_ahead().begin_reset();
        guest_ready_seen_ = false;
    }
    bool guest_ready_seen_ = false;
    std::vector<WatchpointEntry> watchpoint_entries_;   // sorted by start, modified only while stopped
    WatchpointHitCallback on_watchpoint_hit_;           // rare-path callback
    ProgramCounterHistogram* pc_histogram_ = nullptr;

    // Debug pause/resume state (for debugger attach). debug_mutex_ guards the
    // relationship between the two pause sources and the derived flag; the
    // atomics are read lock-free by the emulation loop on its hot path.
    mutable std::mutex debug_mutex_;
    std::condition_variable debug_cv_;
    // Derived flag the emulation loop reads: user_paused_ || quiesce_depth_ > 0.
    // Written only via recompute_paused_locked() under debug_mutex_.
    std::atomic<bool> paused_{false};
    std::atomic<bool> user_paused_{false};  // Logical pause: pause()/resume()
    int quiesce_depth_ = 0;                  // with_emulation_paused nesting (debug_mutex_)
    // Serialises distinct with_emulation_paused callers; recursive so a
    // quiescing body may re-enter on the same thread (see with_emulation_paused).
    std::recursive_mutex quiesce_mutex_;
    std::atomic<bool> shutdown_requested_{false};  // For clean server shutdown
    std::atomic<bool> in_run_{false};              // True while run() is executing
    // True while the emulation thread does per-iteration work outside run()
    // under an EmulationBusyScope; wait_until_idle() waits on it too.
    std::atomic<bool> emulation_busy_{false};
    // Increments on any mutation. Emulated cycles reach it in bulk through
    // unpublished_steps_ (see publish_progress()), so the hot path pays a plain
    // increment, not an atomic read-modify-write, per cycle.
    std::atomic<uint64_t> sequence_{0};
    WakeSignal progress_signal_;      // Notified by publish_progress()
    uint64_t unpublished_steps_ = 0;  // Cycles run but not yet in sequence_

    // Break key state (true when Break is held, CPU halted)
    bool in_reset_ = false;

    // Interrupt handler tracking (for debugger)
    bool in_nmi_handler_ = false;
    bool in_irq_handler_ = false;
    bool irq_delay_line_ = false;  // see delayed_irq()

    // 1MHz bus stretch handling
    // When CPU accesses a 1MHz peripheral, we insert extra cycles
    // where peripherals tick but the CPU doesn't.
    // stretch_via_pre_tick_mask_ records which VIA(s) were pre-ticked
    // by CpuBinding so we can continue ticking the others during stretch.
    uint8_t stretch_cycles_remaining_ = 0;
    uint8_t stretch_via_pre_tick_mask_ = 0;

    SystemClockType make_system_clock() {
        return make_clock(
            make_clock_binding(cpu_binding_),
            make_clock_binding(state_.memory.system_via),
            make_clock_binding(state_.memory.user_via),
            make_clock_binding(video_binding_)
        );
    }

    // Tick peripherals during stretch cycles.
    // The accessed VIA (if any) was pre-ticked by CpuBinding for 1MHz
    // synchronization. Non-accessed VIAs must continue ticking so their
    // timers don't lose cycles. CPU is halted waiting for bus alignment.
    void tick_stretch_cycle() {
        const uint64_t cycle = state_.cycle_count;
        const bool is_rising = (cycle & 1) != 0;

        if (is_rising) {
            // Video ticks on rising edges too in 2MHz character clock modes
            if (video_binding_.clock_rate() == ClockRate::Rate_2MHz) {
                video_binding_.tick_falling();
            }
            // Tick VIAs that were NOT pre-ticked
            if (!(stretch_via_pre_tick_mask_ & CpuBindingType::kPreTickSystemVia)) {
                state_.memory.system_via.tick_rising();
            }
            if (!(stretch_via_pre_tick_mask_ & CpuBindingType::kPreTickUserVia)) {
                state_.memory.user_via.tick_rising();
            }
        } else {
            // Video always ticks on falling edges
            video_binding_.tick_falling();
            // Tick VIAs that were NOT pre-ticked
            if (!(stretch_via_pre_tick_mask_ & CpuBindingType::kPreTickSystemVia)) {
                state_.memory.system_via.tick_falling();
            }
            if (!(stretch_via_pre_tick_mask_ & CpuBindingType::kPreTickUserVia)) {
                state_.memory.user_via.tick_falling();
            }
        }

        // The VIAs run on while the CPU's clock is held, and the 6502 samples
        // IRQ through its stretched phi2, so the IRQ input follows the sources
        // on stretch cycles too; a time-out during the stretch is seen. The
        // level the accessed VIA had before the access holds until the
        // stretch ends (see CpuBinding::irq_held_through_access).
        update_irq(delayed_irq(irq_level()));

        // Tick Econet during stretch cycles. Both the FourWayHandshake
        // (network-layer protocol timers) and the ADLC (byte trickle)
        // must advance so that incoming frames can be received even when
        // the host CPU is halted by Tube or 1MHz bus stretch. The ADLC
        // handles FIFO-full conditions by stalling the byte trickle
        // (retrying on the next tick) rather than discarding bytes,
        // which prevents overrun during long stretch periods.
        if constexpr (HasEconetSocket<MemoryPolicy>) {
            if (is_rising) {
                state_.memory.econet_socket.tick_rising();
            } else {
                state_.memory.econet_socket.tick_falling();
            }
        }

        // Keep the serial bit clocks advancing during bus stretch cycles too,
        // so in-flight characters are not stalled while the CPU is halted.
        if constexpr (HasSerialSocket<MemoryPolicy>) {
            if (is_rising) {
                state_.memory.serial_socket.tick_rising();
            } else {
                state_.memory.serial_socket.tick_falling();
            }
        }

        // The sound chip is clocked from the 4MHz crystal, not the CPU, so it
        // runs through bus stretch cycles like any other: one tick per 2MHz
        // cycle keeps its output at exactly the declared sample rate per
        // emulated second, however much of the time the CPU spends on the 1MHz
        // bus (#126).
        if (state_.memory.audio_buffer) {
            state_.memory.sound_chip.tick(state_.memory.audio_frames);
        }

        // The disc controller runs on the 1MHz bus and must be ticked during
        // bus stretch cycles. Without this, the pulse-level WD1770 misses
        // ticks whenever the CPU accesses the I/O region, causing the disc
        // head to stall and byte timing to drift.
        if ((cycle & 1) == 0) {
            update_disc_nmi(state_.memory.poll_nmi() != 0);
        }

        // Econet NMI during stretch cycles
        if constexpr (HasEconetSocket<MemoryPolicy>) {
            update_econet_nmi();
        }
    }

    void setup_callbacks() {
        // Instruction callback - records PC histogram
        cpu_binding_.set_instruction_callback(
            [this](uint16_t pc) {
                if (pc_histogram_) {
                    pc_histogram_->record(pc);
                }
            }
        );
    }
};

} // namespace beebium

#endif // BEEBIUM_MACHINE_HPP
