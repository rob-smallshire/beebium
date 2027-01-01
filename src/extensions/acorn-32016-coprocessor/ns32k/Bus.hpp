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
#include <cstddef>
#include <cstdint>
#include <span>

namespace ns32k {

// CPU clocks (CTTL periods) since the core was constructed. Every time in the model is whole.
using Clock = int64_t;

// The NS32016 drives 24 address bits.
inline constexpr uint32_t kAddressMask = 0x00FFFFFF;

// Why the CPU is running a bus cycle: ST3 to ST0, ST0 least significant (DOC: NS32016 datasheet 3.4.2).
// Only the codes of cycles that reach the memory bus are here. The codes for interrupts have ST3 low.
enum class BusStatus : uint8_t {
    InterruptAcknowledge = 0b0100,
    InterruptAcknowledgeCascaded = 0b0101,
    EndOfInterrupt = 0b0110,
    EndOfInterruptCascaded = 0b0111,
    SequentialFetch = 0b1000,
    NonSequentialFetch = 0b1001,
    Data = 0b1010,
    ReadForModify = 0b1011,
    ReadForAddress = 0b1100,
};

inline constexpr bool st3(BusStatus status) { return (static_cast<uint8_t>(status) & 0b1000) != 0; }

// One data cycle on the bus: a byte at any address, or a word at an even one. A double word is two
// cycles at an even address and three at an odd one, low address first.
struct BusCycle {
    uint32_t address;       // 24 bits
    uint8_t size;           // 1 or 2 bytes
    bool is_write;
    BusStatus status;
    // When the strobe ends, at the start of T4. A read is sampled just before it, and a write is
    // valid until then (DOC: NS32016 datasheet 3.4.1). This is the time of any side effect.
    Clock clock;
};

// What the core must know about a data cycle before it runs.
struct CycleTraits {
    // The cycle has an effect, or a value, that depends on when it happens, as at the Tube. The core
    // performs it only when its clock is no later than the deadline given to Cpu::step.
    bool is_time_ordered = false;
    // Clocks this cycle takes beyond the board's usual length.
    uint8_t extra_clocks = 0;
};

// Everything outside the chips. The board implements it.
//
// Values are right-justified: a byte is in bits 0 to 7 whichever half of the bus carried it.
class Memory {
public:
    virtual ~Memory() = default;

    // Asked before each data cycle, and again if the cycle was deferred. It must have no side effect.
    virtual CycleTraits traits(uint32_t address, BusStatus status, bool is_write) const = 0;

    // Data cycles, each performed exactly once, in order of clock. They may change the CPU's
    // interrupt inputs, as reading a Tube register does.
    virtual uint16_t read(const BusCycle& cycle) = 0;
    virtual void write(const BusCycle& cycle, uint16_t value) = 0;

    // Instruction bytes from `address` on, wrapping at 24 bits. The core reads them when it decodes;
    // the bus model times the fetches separately, and never sees the bytes. It may ask for bytes
    // beyond the instruction, so this must have no side effect.
    virtual void fetch(uint32_t address, std::span<uint8_t> bytes) const = 0;
};

// What the board adds to the chips' own timing (bus.py's Board).
struct BoardTiming {
    // Clocks the refresh counter counts before it asks for a refresh. 0 means no refresh.
    int refresh_count = 0;
    // Added to every bus cycle: 1 for an MMU, or the number of wait states.
    int bus_extra = 0;
    // Added to each cycle, fetch or data, whose address the board decodes to the ROM (is_rom): the
    // wait states of the co-processor's LK3, 1 at PW1 and 2 at PW2. Refresh still waits only for a
    // cycle's T2 and T3.
    int rom_wait = 0;
};

// Whether Acorn's 32016 Co-Processor selects its ROM for `address`: A19 low, and A23 high or the board
// still booting. Booting ends at the CPU's first write (bus.py's is_rom).
constexpr bool is_rom(uint32_t address, bool booting) {
    return (address & 0x080000) == 0 && ((address & 0x800000) != 0 || booting);
}

inline constexpr BoardTiming kIdealBoard{};
// LK7 at B, as drawn, and no wait states (MEASURED: ns32k-probe).
inline constexpr BoardTiming kAcorn32016Board{64, 0};

// The bus, the prefetch queue and DRAM refresh: a port of ns32k_probe/timing/bus.py. `time()` is the
// execution unit's clock. Prefetching happens behind it whenever the bus is free and the queue has
// room. It holds times only, never data, and is a plain value, so that the core can copy it.
class Bus {
public:
    static constexpr int kQueueBytes = 8;
    static constexpr int kCycleClocks = 4;

    // `booting` as the board is after a reset: see is_rom.
    explicit Bus(const BoardTiming& board, uint32_t start_address = 0, bool booting = false);

    Clock time() const { return time_; }
    // Internal work in the execution unit. May be negative: some fitted costs are savings.
    void wait(Clock clocks) { time_ += clocks; }
    void wait_until(Clock clock) { time_ = time_ < clock ? clock : time_; }

    // Takes instruction bytes from the queue, waiting for them if need be.
    void take(int count);

    // Lets the prefetches that come before a data operand start. Call once before its first cycle.
    void prefetch() { prefetch_until(time_); }
    // Runs one data cycle at `address`, requested now; returns when its T1 starts, after any hold for
    // refresh. The execution unit's clock does not move. A write ends booting, after its own cycle.
    Clock data_cycle(uint32_t address, bool is_write = false, int extra_clocks = 0);
    // When the last cycle ends: its length is included.
    Clock free() const { return free_; }

    // Empties the queue and starts fetching at `address`.
    void flush(uint32_t address);

    // A reset starts the board booting again.
    void boot() { booting_ = true; }
    bool booting() const { return booting_; }

private:
    struct Arrival {
        Clock clock;
        int bytes;
    };

    Clock cycle(Clock at, uint32_t address, int extra_clocks);
    void fetch();
    void prefetch_until(Clock until);

    BoardTiming board_;
    Clock time_ = 0;
    Clock free_ = 0;            // when the bus is next free
    Clock room_ = 0;            // when the queue last gained room
    Clock t2_;                  // when the last cycle's T2 began
    Clock refresh_due_;
    uint32_t fetch_address_;
    int queued_ = 0;
    std::array<Arrival, kQueueBytes> arrivals_{};       // a ring
    int first_ = 0;
    int count_ = 0;
    bool booting_;
};

}  // namespace ns32k
