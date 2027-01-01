// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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
#include <memory>
#include <span>
#include <string_view>

#include "Bus.hpp"
#include "Step.hpp"
#include "Timings.hpp"

namespace ns32k {

// The registers, in the debugger's display order.
enum class Register : uint8_t {
    R0, R1, R2, R3, R4, R5, R6, R7,
    PC,
    SP,             // the stack pointer that PSR.S selects: an alias of SP0 or SP1
    SP0, SP1, FP, SB, MOD, INTBASE, PSR, CFG, FSR,
    F0, F1, F2, F3, F4, F5, F6, F7,
};

struct RegisterInfo {
    Register id;
    std::string_view name;
    // 24 for PC, SP0, SP1, FP, SB and INTBASE: the NS32016 has no more, and the top eight bits always
    // read as zero (DOC: ISR 2-2 and the datasheet; MEASURED for SP: PROBE6 test 313).
    uint8_t width_bits;
};

// All of them, indexed by Register.
std::span<const RegisterInfo> registers();

namespace psr {
inline constexpr uint32_t C = 1u << 0, T = 1u << 1, L = 1u << 2, F = 1u << 5, Z = 1u << 6, N = 1u << 7,
                          U = 1u << 8, S = 1u << 9, P = 1u << 10, I = 1u << 11;
}

// The revisions of the NS32016 and NS32081, as printed on the chips, for which there are fitted clocks. The
// instructions behave the same on both; only their clocks differ.
enum class ChipRevision : uint8_t {
    KD,     // an NS32016 Rev. K and an NS32081 Rev. D: the 6 MHz board that was measured
    RE,     // an NS32016 Rev. R and an NS32081 Rev. E: a 10 MHz board's
};

constexpr const clocks::Table& chip_clocks(ChipRevision revision) {
    return revision == ChipRevision::RE ? clocks::kRevisionRE : clocks::kRevisionKD;
}

// Behaviour on which chips or opinions differ. The defaults are the board that was measured:
// an NS32016 Rev. K with an NS32081 Rev. D and no MMU.
struct CpuOptions {
    // Whose clocks the instructions take.
    ChipRevision revision = ChipRevision::KD;
    // Without one, every floating-point instruction takes Trap (UND), whatever CFG says.
    bool has_fpu = true;
    // MOVLF looks at no more than its source's exponent: all ones is an overflow, and all zeros an underflow,
    // so that NaNs, infinities, denormals and zeros are not told apart (MEASURED: PROBE, PROBE4 and PROBE8,
    // Rev. D). When false, zero is exact and the others are reserved operands.
    bool fpu_movlf_checks_exponent_only = true;
    // ROUNDfi, TRUNCfi and FLOORfi of some whole numbers report inexact (MEASURED, Rev. D; only the
    // values tried are known).
    bool fpu_false_inexact = true;
    // ROUNDfi, TRUNCfi and FLOORfi of some negative fractions do not report inexact (MEASURED: PROBE8 and
    // CONFORM, Rev. D; the rule is INFERRED from a few numbers).
    bool fpu_missed_inexact = true;
    // Take an NMI at any instruction boundary, its own handler's included (DOC: the datasheet). When
    // false, an NMI that arrives in the NMI handler waits until RETT or RETI has finished.
    bool nmi_nests = true;
};

enum class StepStatus : uint8_t {
    // An instruction, or the entry to an interrupt or a trace trap, finished.
    Completed,
    // A string instruction finished an element and has more. PC is still its address. The next step
    // carries on, or takes an interrupt that has arrived.
    BetweenElements,
    // The next cycle is time-ordered and falls after the deadline. Call step again with a later one,
    // and it resumes there. No cycle is ever performed twice.
    Deferred,
    // WAIT is waiting for an interrupt, and the clock has reached the deadline.
    Waiting,
};

class Cpu {
public:
    // `memory` must outlive the core. The core starts as reset() leaves it, other registers zero.
    Cpu(Memory& memory, const BoardTiming& board, const CpuOptions& options = {});
    ~Cpu();
    Cpu(const Cpu&) = delete;
    Cpu& operator=(const Cpu&) = delete;

    // The whole of a reset pulse as one event: PC, PSR, CFG and FSR become zero, pending interrupts
    // and any unfinished instruction are dropped, and the queue is emptied. Other registers keep
    // their values. The clock does not go back.
    void reset();

    // Runs one instruction, one element of a string, or one interrupt entry, or resumes one that was
    // deferred. It starts whatever clock() says, so the caller loops while clock() < its deadline.
    //
    // `deadline` is the last clock at which a time-ordered cycle may happen. An instruction without
    // such cycles may finish after it. With one, every such cycle is at or before the deadline, and
    // the step stops in front of the first that is not.
    StepStatus step(Clock deadline);

    // The execution unit's clock: when the next instruction may start. A deferred instruction has
    // not moved it.
    Clock clock() const;

    // For StepStatus::Deferred: the clock of the cycle that must wait, the least deadline that helps.
    Clock deferred_until() const;

    // True after Deferred, until the instruction finishes. The debugger must not write registers then.
    bool mid_instruction() const;
    bool is_waiting() const;            // in WAIT

    // The interrupt inputs, as the CPU sees them after the board's synchroniser. Both may be called
    // from within Memory::read and write. INT is a level. An NMI is latched until it is taken.
    void set_int(bool asserted);
    void signal_nmi();
    bool int_asserted() const;
    bool nmi_pending() const;
    bool in_nmi_handler() const;        // from the entry until the next RETT or RETI

    // Any register, cut to its width. Writing PC empties the queue; writing SP writes SP0 or SP1.
    uint32_t get(Register id) const;
    void set(Register id, uint32_t value);

    // When not null, each instruction or interrupt entry is described in `*step` as it completes. A
    // string is described after each element, as far as it has got.
    void record_to(Step* step);

    // A name for each path with modelled, not measured, timing that has run since the last clear.
    std::span<const std::string_view> unmeasured_paths() const;
    void clear_unmeasured_paths();
    // Every name that unmeasured_paths() can give, on any core: the complete set.
    static std::span<const std::string_view> all_unmeasured_paths();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace ns32k
