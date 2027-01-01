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


// The interpreter. It drives the bus model as it goes, so that each bus cycle has its own clock. The
// order of the waits and cycles is that of ns32k_probe/timing/chip.py, which is copyright 2026 Robert
// Smallshire and MIT-licensed (the notice is in Timings.hpp).
//
// One call of step() runs one unit: an instruction, an element of a string, or the entry to a trace trap
// or an interrupt. A unit that meets a time-ordered cycle beyond the deadline is undone: the registers and
// the bus model go back to its start, and it runs again from there on the next call. Cycles that were
// performed are then answered from a log, so that no device sees one twice, and since the bus model starts
// from the same state, the clocks come out as if nothing had happened.
//
// What an instruction does is DOC (the NS32000 Guide, after ISR 5) unless a comment says otherwise.

#include "Cpu.hpp"

#include <algorithm>
#include <bit>
#include <vector>

#include "Decoder.hpp"
#include "Fpu.hpp"
#include "Timing.hpp"
#include "Timings.hpp"

namespace ns32k {

namespace {

constexpr RegisterInfo kRegisters[] = {
    {Register::R0, "R0", 32},   {Register::R1, "R1", 32},   {Register::R2, "R2", 32},
    {Register::R3, "R3", 32},   {Register::R4, "R4", 32},   {Register::R5, "R5", 32},
    {Register::R6, "R6", 32},   {Register::R7, "R7", 32},   {Register::PC, "PC", 24},
    {Register::SP, "SP", 24},   {Register::SP0, "SP0", 24}, {Register::SP1, "SP1", 24},
    {Register::FP, "FP", 24},   {Register::SB, "SB", 24},   {Register::MOD, "MOD", 16},
    {Register::INTBASE, "INTBASE", 24}, {Register::PSR, "PSR", 16}, {Register::CFG, "CFG", 4},
    {Register::FSR, "FSR", 32}, {Register::F0, "F0", 32},   {Register::F1, "F1", 32},
    {Register::F2, "F2", 32},   {Register::F3, "F3", 32},   {Register::F4, "F4", 32},
    {Register::F5, "F5", 32},   {Register::F6, "F6", 32},   {Register::F7, "F7", 32},
};

// CFG's bits, in the order of SETCFG's list.
constexpr uint32_t kVectored = 1, kHasFpu = 2;

// The addresses of the interrupt controller. The datasheet gives both for an INT that is not vectored
// (3.4.2 and 3.8.7.1); this follows the second. Either way the byte is thrown away.
constexpr uint32_t kAcknowledge = 0xFFFF00, kController = 0xFFFE00;

// The processor registers, by their numbers in LPRi and SPRi.
enum : uint8_t { kUpsr = 0, kFp = 8, kSp = 9, kSb = 10, kPc = 11, kCfg = 12, kPsr = 13, kIntbase = 14, kMod = 15 };

constexpr uint64_t mask_of(int size) { return size >= 8 ? ~uint64_t{0} : (uint64_t{1} << 8 * size) - 1; }

constexpr int64_t sign_extend(uint64_t value, int size) {
    const int spare = 64 - 8 * size;
    return static_cast<int64_t>(value << spare) >> spare;
}

constexpr uint32_t low32(int64_t value) { return static_cast<uint32_t>(value); }

constexpr uint32_t merge(uint32_t old, uint64_t value, int size) {
    const auto mask = static_cast<uint32_t>(mask_of(std::min(size, 4)));
    return (old & ~mask) | (static_cast<uint32_t>(value) & mask);
}

constexpr bool is_float(Operation operation) {
    switch (operation) {
        case Operation::ADDf: case Operation::SUBf: case Operation::MULf: case Operation::DIVf:
        case Operation::CMPf: case Operation::MOVf: case Operation::NEGf: case Operation::ABSf:
        case Operation::MOVLF: case Operation::MOVFL: case Operation::MOVif: case Operation::ROUNDfi:
        case Operation::TRUNCfi: case Operation::FLOORfi: case Operation::LFSR: case Operation::SFSR:
            return true;
        default: return false;
    }
}

constexpr bool is_mmu(Operation operation) {
    return operation == Operation::RDVAL || operation == Operation::WRVAL || operation == Operation::LMR ||
           operation == Operation::SMR;
}

constexpr bool is_string(Operation operation) {
    switch (operation) {
        case Operation::MOVSi: case Operation::MOVST: case Operation::CMPSi: case Operation::CMPST:
        case Operation::SKPSi: case Operation::SKPST: return true;
        default: return false;
    }
}

constexpr bool is_pair(Operation operation) {
    return operation == Operation::MEIi || operation == Operation::DEIi;
}

// The deepest list is that of ENTER and EXIT: FP and eight registers. A vectored interrupt from a second
// controller makes nine too: three reads to find the vector, three pushes, and three tables.
static_assert(std::tuple_size_v<decltype(Step::accesses)> >= 1 + 8);

}  // namespace

std::span<const RegisterInfo> registers() { return kRegisters; }

struct Cpu::State {
    enum class Unit : uint8_t { Instruction, Trace, Int, Nmi };

    // All that a unit may change, and that its deferral puts back.
    struct Core {
        explicit Core(const BoardTiming& board) : bus(board) {}

        std::array<uint32_t, 8> r{}, f{};
        std::array<uint32_t, 2> stack{};                // SP0 and SP1
        uint32_t pc = 0, fp = 0, sb = 0, mod = 0, intbase = 0, psr = 0, cfg = 0, fsr = 0;
        bool in_nmi_handler = false;
        bool was_long = false;                          // the last instruction was one of is_long()
        bool in_string = false;                         // between the elements of the string at pc
        Bus bus;

        uint32_t& sp() { return stack[(psr & psr::S) != 0]; }
        void jump(uint32_t address) { pc = address & kAddressMask; }
    };

    struct LoggedCycle {
        uint16_t value;
        uint8_t extra_clocks;
    };

    State(Memory& memory_, const BoardTiming& board, const CpuOptions& options_)
        : memory(memory_), options(options_), clocks_(&chip_clocks(options_.revision)), core(board), start(board) {}

    Memory& memory;
    CpuOptions options;
    const clocks::Table* clocks_;                       // the chips' clocks, by options.revision
    Core core, start;                                   // now, and at the start of the unit

    Unit unit = Unit::Instruction;
    Instruction instruction;                            // the unit's, kept while it is deferred or a string
    Step record;
    Step* recorded_to = nullptr;

    Clock deadline = 0;
    bool deferred = false;                              // the unit is being abandoned: do nothing more
    bool is_resuming = false;
    Clock deferred_until = 0;
    std::vector<LoggedCycle> log;                       // the unit's data cycles so far
    size_t replayed = 0;

    std::optional<Trap> trap;                           // the instruction asked for this one
    // Divides only: the divisor is known to be zero, and the instruction is being timed as a trap.
    bool is_trapping = false;

    bool int_line = false, nmi_latch = false, waiting = false;
    std::vector<std::string_view> unmeasured;

    std::array<uint64_t, 2> values{};                   // the operands read

    // --- the clock and the bus ------------------------------------------------------------------

    void wait(int clocks) { core.bus.wait(clocks); }
    void wait(const Cost& cost) {
        core.bus.wait(cost.clocks);
        if (!cost.unmeasured.empty() && !deferred &&
            std::find(unmeasured.begin(), unmeasured.end(), cost.unmeasured.name()) == unmeasured.end()) {
            unmeasured.push_back(cost.unmeasured.name());
        }
    }

    uint16_t cycle(uint32_t address, int size, BusStatus status, bool is_write, uint16_t value) {
        const bool is_replayed = replayed < log.size();
        const CycleTraits traits = is_replayed ? CycleTraits{false, log[replayed].extra_clocks}
                                               : memory.traits(address, status, is_write);
        core.bus.data_cycle(address, is_write, traits.extra_clocks);
        const Clock clock = core.bus.free() - 1;        // the start of T4, however long the cycle
        if (is_replayed) return log[replayed++].value;
        if (traits.is_time_ordered && clock > deadline) {
            deferred = true;
            deferred_until = clock;
            return 0;
        }
        const BusCycle bus_cycle{address, static_cast<uint8_t>(size), is_write, status, clock};
        if (is_write) {
            memory.write(bus_cycle, value);
        } else {
            value = memory.read(bus_cycle);
        }
        log.push_back({value, traits.extra_clocks});
        ++replayed;
        return value;
    }

    // The cycles of one operand. The execution unit's clock does not move.
    uint64_t cycles(uint32_t address, int size, BusStatus status, bool is_write, uint64_t value) {
        core.bus.prefetch();
        uint64_t result = 0;
        for (int at = 0; at < size && !deferred;) {
            const uint32_t here = (address + static_cast<uint32_t>(at)) & kAddressMask;
            const int count = (here & 1) || size - at == 1 ? 1 : 2;
            const auto part = static_cast<uint16_t>(value >> 8 * at & mask_of(count));
            result |= (cycle(here, count, status, is_write, part) & mask_of(count)) << 8 * at;
            at += count;
        }
        return result;
    }

    uint64_t read(uint32_t address, int size, BusStatus status = BusStatus::Data) {
        if (deferred) return 0;
        const uint64_t value = cycles(address, size, status, false, 0);
        wait(static_cast<int>(core.bus.free() - clocks_->read_overlap - core.bus.time()));
        return value;
    }

    void write(uint32_t address, int size, uint64_t value) {
        if (deferred) return;
        cycles(address, size, BusStatus::Data, true, value);
        wait(static_cast<int>(core.bus.free() + clocks_->write_tail - core.bus.time()));
    }

    void note(bool is_write, uint32_t address, int size) {
        record.accesses[record.access_count++] = {is_write, static_cast<uint8_t>(size), address & kAddressMask};
    }
    uint32_t table(uint32_t address, int size) {
        note(false, address, size);
        return static_cast<uint32_t>(read(address, size));
    }
    void push(int size, uint32_t value) {
        uint32_t& sp = core.sp();
        sp = (sp - static_cast<uint32_t>(size)) & kAddressMask;
        note(true, sp, size);
        write(sp, size, value);
    }
    uint32_t pop(int size) {
        uint32_t& sp = core.sp();
        const uint32_t address = sp;
        sp = (sp + static_cast<uint32_t>(size)) & kAddressMask;
        return table(address, size);
    }
    void move_sp(uint32_t by) { core.sp() = (core.sp() + by) & kAddressMask; }

    // --- operands -------------------------------------------------------------------------------

    void displacement(int size) {
        core.bus.take(size);
        if (size == 4) wait(clocks_->displacement_4);
    }

    uint32_t base_of(Base base) const {
        switch (base) {
            case Base::FP: return core.fp;
            case Base::SP: return core.stack[(core.psr & psr::S) != 0];
            case Base::SB: return core.sb;
            case Base::PC: return start.pc;             // the instruction's first byte
            default: return core.r[static_cast<size_t>(base)];
        }
    }

    uint32_t pointer(Operand& operand, uint32_t address) {
        operand.pointers[operand.pointer_count++] = address & kAddressMask;
        const auto value = static_cast<uint32_t>(read(address, 4, BusStatus::ReadForAddress));
        wait(clocks_->pointer);
        return value;
    }

    // Works out where an operand is. The sum keeps all 32 bits, which ADDR can store (MEASURED: PROBE6,
    // for general registers and absolute addresses). It is cut to 24 on the bus or in a register.
    void find(size_t k) {
        const clocks::Table& c = *clocks_;
        const GeneralOperand& encoded = instruction.operands[k];
        Operand& operand = record.operands[k];
        operand.mode = encoded.mode;
        operand.access = encoded.access;
        operand.size = encoded.size;
        operand.scale = encoded.scale;
        operand.displacement_sizes = encoded.displacement_sizes;
        const auto first = static_cast<uint32_t>(encoded.displacements[0]);
        const auto second = static_cast<uint32_t>(encoded.displacements[1]);
        switch (encoded.mode) {
            case Mode::Register:
                operand.register_number = static_cast<uint8_t>(encoded.base);
                // Where an instruction needs an address, this is the register's contents.
                if (operand.access == Access::Address) operand.address = core.r[operand.register_number];
                return;
            case Mode::Immediate:
                // ADDR gives the address of the constant (MEASURED: PROBE6 operand.addr-immediate).
                operand.address = start.pc + instruction.basic;
                core.bus.take(operand.size);
                wait(c.immediate);
                if (operand.size >= 4) wait(c.immediate_4);
                // An index makes it read as 0 (MEASURED: PROBE6 operand.index-immediate).
                values[k] = operand.scale ? 0 : encoded.constant;
                return;
            case Mode::TopOfStack: {
                wait(operand.access == Access::Write ? c.tos_write : c.tos_read);
                uint32_t& sp = core.sp();
                operand.address = sp;
                if (operand.scale) break;
                if (operand.access == Access::Read) {
                    sp = (sp + operand.size) & kAddressMask;
                } else if (operand.access == Access::Write) {
                    sp = (sp - operand.size) & kAddressMask;
                    operand.address = sp;
                }
                break;
            }
            case Mode::Relative:
            case Mode::Absolute:
                displacement(operand.displacement_sizes[0]);
                wait(c.address);
                operand.address = first + (encoded.mode == Mode::Relative ? base_of(encoded.base) : 0);
                break;
            case Mode::MemoryRelative:
            case Mode::External: {
                displacement(operand.displacement_sizes[0]);
                wait(c.address);
                uint32_t found;
                if (encoded.mode == Mode::MemoryRelative) {
                    found = pointer(operand, base_of(encoded.base) + first);
                } else {
                    const uint32_t link_table = pointer(operand, core.mod + 4);
                    found = pointer(operand, link_table + 4 * first);
                }
                displacement(operand.displacement_sizes[1]);
                wait(c.pointer_displacement);
                operand.address = found + second;
                break;
            }
            case Mode::IndexedRegister:
                operand.register_number = static_cast<uint8_t>(encoded.base);
                operand.address = core.r[operand.register_number];
                break;
        }
        if (operand.scale) {
            wait(c.index);
            wait(operand.scale == 1   ? c.index_1
                 : operand.scale == 2 ? c.index_2
                 : operand.scale == 4 ? c.index_4
                                      : c.index_8);
            if (operand.access == Access::Address) wait(c.index_address);
            operand.address += core.r[encoded.index] * operand.scale;
        }
    }

    uint64_t from_registers(const Operand& operand, bool is_float_register) const {
        const size_t n = operand.register_number;
        if (is_float_register) {
            if (operand.size <= 4) return core.f[n] & mask_of(operand.size);
            // MEASURED: a double in an odd register reads as zero (PROBE6, NS32081 Rev. D).
            return n & 1 ? 0 : core.f[n] | uint64_t{core.f[n + 1]} << 32;
        }
        if (is_pair(instruction.operation) && operand.access == Access::ReadModifyWrite) {
            // The other half of the pair is R(n XOR 1) (MEASURED: PROBE and PROBE6, for odd registers).
            const int half = instruction.size;
            return (core.r[n] & mask_of(half)) | (core.r[n ^ 1] & mask_of(half)) << 8 * half;
        }
        return core.r[n] & mask_of(operand.size);
    }

    // Finds an operand, and reads it if it is read.
    void fetch_operand(size_t k) {
        find(k);
        const Operand& operand = record.operands[k];
        if (operand.mode == Mode::Immediate) return;
        const bool modifies = operand.access == Access::ReadModifyWrite;
        if (operand.mode == Mode::Register) {
            values[k] = from_registers(operand, instruction.operands[k].is_float);
        } else if (modifies && is_pair(instruction.operation)) {
            // Each half moves by itself. Only the low half is an operand of MEIi.
            const int half = instruction.size;
            values[k] = read(operand.address, half, BusStatus::ReadForModify);
            if (instruction.operation == Operation::DEIi) {
                values[k] |= read(operand.address + static_cast<uint32_t>(half), half,
                                  BusStatus::ReadForModify) << 8 * half;
            }
        } else if (modifies || operand.access == Access::Read) {
            values[k] = read(operand.address, operand.size, modifies ? BusStatus::ReadForModify : BusStatus::Data);
        }
    }

    void operands() {
        for (size_t k = 0; k < record.operand_count; ++k) fetch_operand(k);
    }

    // Stores a result in the last operand.
    void store(uint64_t value) {
        const size_t k = record.operand_count - 1u;
        const Operand& operand = record.operands[k];
        const size_t n = operand.register_number;
        const bool pairs = is_pair(instruction.operation);
        const int half = instruction.size;
        switch (operand.mode) {
            case Mode::Register:
                if (instruction.operands[k].is_float) {
                    if (operand.size <= 4) {
                        core.f[n] = static_cast<uint32_t>(value);
                    } else if (!(n & 1)) {
                        // MEASURED: a double is not written to an odd register (PROBE6).
                        core.f[n] = static_cast<uint32_t>(value);
                        core.f[n + 1] = static_cast<uint32_t>(value >> 32);
                    }
                } else if (pairs) {
                    core.r[n] = merge(core.r[n], value, half);
                    core.r[n ^ 1] = merge(core.r[n ^ 1], value >> 8 * half, half);
                } else {
                    core.r[n] = merge(core.r[n], value, operand.size);
                }
                return;
            case Mode::Immediate:
                // Undefined, and not pursued: the result is thrown away, and the program goes on after the constant.
                // The chip writes it to an address that it used before, by rules known only in part, and it can
                // hang the board (ns32k-probe, results/2026-12-20-cruxinc, findings B22).
                return;
            default:
                if (pairs) {
                    write(operand.address, half, value & mask_of(half));
                    write(operand.address + static_cast<uint32_t>(half), half, value >> 8 * half & mask_of(half));
                } else {
                    write(operand.address, operand.size, value);
                }
        }
    }

    void implied() {
        for (size_t k = 0; k < record.implied_count; ++k) core.bus.take(record.implied[k]);
    }

    // --- flags ----------------------------------------------------------------------------------

    void set_flag(uint32_t flag, bool on) { core.psr = on ? core.psr | flag : core.psr & ~flag; }
    bool flag(uint32_t which) const { return (core.psr & which) != 0; }

    // The flags of a comparison: N and L when the second is less.
    void compare(uint64_t first, uint64_t second, int size) {
        set_flag(psr::Z, first == second);
        set_flag(psr::N, sign_extend(first, size) > sign_extend(second, size));
        set_flag(psr::L, first > second);
    }

    uint64_t add(uint64_t a, uint64_t b, bool carry, int size) {
        const uint64_t sum = a + b + carry, sign = uint64_t{1} << (8 * size - 1);
        set_flag(psr::C, (sum >> 8 * size) != 0);
        set_flag(psr::F, (~(a ^ b) & (a ^ sum) & sign) != 0);
        return sum & mask_of(size);
    }

    // a - b - borrow
    uint64_t subtract(uint64_t a, uint64_t b, bool borrow, int size) {
        const uint64_t difference = a - b - borrow, sign = uint64_t{1} << (8 * size - 1);
        set_flag(psr::C, a < b + borrow);
        set_flag(psr::F, ((a ^ b) & (a ^ difference) & sign) != 0);
        return difference & mask_of(size);
    }

    bool condition(uint8_t code) const {
        const bool z = flag(psr::Z), n = flag(psr::N), l = flag(psr::L);
        bool result = false;
        switch (code >> 1) {
            case 0: result = z; break;                          // EQ
            case 1: result = flag(psr::C); break;               // CS
            case 2: result = l; break;                          // HI
            case 3: result = n; break;                          // GT
            case 4: result = flag(psr::F); break;               // FS
            case 5: result = !l && !z; break;                   // LO
            case 6: result = !n && !z; break;                   // LT
            default: result = true;                             // MEASURED: 1110 always, 1111 never
        }
        return result != ((code & 1) != 0);
    }

    // --- traps and interrupts -------------------------------------------------------------------

    void raise(Trap which) {
        if (!trap) trap = which;
    }

    bool is_user_mode() const { return flag(psr::U); }

    // Pushes the PSR, MOD and a return address on the interrupt stack, and goes to the handler.
    void enter(uint32_t vector, uint32_t saved_psr, uint32_t return_address) {
        push(2, saved_psr);
        push(2, core.mod);
        push(4, return_address);
        const uint32_t descriptor = table(core.intbase + 4 * vector, 4);
        core.mod = descriptor & 0xFFFF;
        core.sb = table(core.mod, 4) & kAddressMask;
        core.jump(table(core.mod + 8, 4) + (descriptor >> 16));
        core.bus.flush(core.pc);
        record.taken = true;
        record.next_address = core.pc;
    }

    // Everything but the stack and the clock goes back to the start of the instruction first.
    void take_trap() {
        const Bus bus = core.bus;
        const bool was_long = is_long(instruction.operation);
        const uint32_t fsr = core.fsr;
        core = start;
        core.bus = bus;
        core.fsr = fsr;
        core.was_long = was_long;
        record.facts.trap = trap;
        record.access_count = 0;
        // P says whether a trace trap is to follow. ILL and UND clear it (DOC: the NS32GX320's datasheet,
        // table 3-3; the NS32016's agrees but for that).
        uint32_t saved = core.psr;
        if (*trap != Trap::ILL && *trap != Trap::UND && flag(psr::T)) saved |= psr::P;
        core.psr &= ~(psr::S | psr::U | psr::P | psr::T);
        enter(static_cast<uint32_t>(*trap), saved, start.pc);
    }

    void trace() {
        record.interrupt = Trap::TRC;
        // UNKNOWN: never timed. Taken as Trap (UND), like the interrupts.
        wait(Cost{clocks_->decode + clocks_->UND_trap, UnmeasuredPath("trace")});
        const uint32_t saved = core.psr & ~psr::P;
        core.psr = saved & ~(psr::S | psr::U | psr::T);
        enter(static_cast<uint32_t>(Trap::TRC), saved, core.pc);
    }

    // UNKNOWN: an entry was never timed by itself. Taken as Trap (UND), after the acknowledge cycle.
    void interrupt(bool is_nmi) {
        record.interrupt = is_nmi ? Trap::NMI : Trap::NVI;
        uint32_t vector = is_nmi ? 1 : 0;
        if (is_nmi || !(core.cfg & kVectored)) {
            table_status(kAcknowledge, BusStatus::InterruptAcknowledge);
        } else {
            vector = table_status(kController, BusStatus::InterruptAcknowledge);
            if (const auto controller = cascaded(vector)) {
                vector = table_status(*controller, BusStatus::InterruptAcknowledgeCascaded);
            }
        }
        wait(Cost{clocks_->decode + clocks_->UND_trap, is_nmi ? UnmeasuredPath("NMI") : UnmeasuredPath("INT")});
        // A string stops between elements, at its own address. Its trace trap waits until it is done.
        if (core.in_string) core.psr &= ~psr::P;
        core.in_string = false;
        const uint32_t saved = core.psr;
        core.psr &= ~(psr::S | psr::U | psr::P | psr::T | psr::I);
        core.in_nmi_handler |= is_nmi;
        enter(vector, saved, core.pc);
    }

    uint32_t table_status(uint32_t address, BusStatus status) {
        note(false, address, 1);
        return static_cast<uint32_t>(read(address, 1, status));
    }

    // A vector from -16 to -1 names a second interrupt controller, by an entry below the dispatch table.
    std::optional<uint32_t> cascaded(uint32_t vector) {
        if (vector < 0xF0) return std::nullopt;
        return table(core.intbase - 4 * (256 - vector), 4);
    }

    // --- instructions ---------------------------------------------------------------------------

    void run_instruction() {
        const Operation op = instruction.operation;
        record.operation = op;
        record.basic = instruction.basic;
        record.size = instruction.size;
        record.float_size = instruction.float_size;
        record.operand_count = instruction.operand_count;
        record.implied_count = instruction.implied_count;
        record.implied = instruction.implied_sizes;

        if (core.in_string) {
            string_element();
            return;
        }
        set_flag(psr::P, flag(psr::T));
        core.bus.take(instruction.basic);
        if (op == Operation::Undefined) {
            refuse(instruction.refused_by_fpu && has_fpu() ? Trap::FPU : Trap::UND);
            if (*trap == Trap::FPU) {
                core.fsr = (core.fsr & ~7u) | static_cast<uint32_t>(FloatException::IllegalInstruction);
            }
            return;
        }
        if (is_user_mode() && is_privileged()) {
            record.operand_count = 0;
            refuse(Trap::ILL);
            return;
        }
        // No board of ours has an MMU, so M is taken to be clear, whatever CFG says. The MMU's instructions are
        // then Trap (UND), in user mode as in supervisor mode (MEASURED: PROBE8 user.lmr and the like, PROBE6).
        if (is_mmu(op) || (is_float(op) && !has_fpu())) {
            record.operand_count = 0;
            refuse(Trap::UND);
            return;
        }
        core.jump(start.pc + instruction.length);
        if (instruction.is_inert) {
            inert();
        } else if (is_string(op)) {
            start_string();
        } else if (is_float(op)) {
            floating();
        } else {
            execute();
        }
        core.was_long = is_long(op);
    }

    bool has_fpu() const { return options.has_fpu && (core.cfg & kHasFpu); }

    bool is_privileged() const {
        switch (instruction.operation) {
            case Operation::SETCFG: case Operation::RETT: case Operation::RETI: return true;
            // MEASURED: with no MMU the byte forms are moves in user mode too, and the others take Trap (ILL)
            // (PROBE8 user.mov*). ISR 5-107 says that all six do.
            case Operation::MOVSUi:
            case Operation::MOVUSi: return instruction.size > 1;
            case Operation::LPRi:
            case Operation::SPRi: return instruction.field == kPsr || instruction.field == kIntbase;
            case Operation::BICPSRi:
            case Operation::BISPSRi: return instruction.size > 1;
            default: return false;
        }
    }

    // A trap that needs no operands.
    void refuse(Trap which) {
        raise(which);
        wait(clocks_->decode);
        wait(trap_cost(*clocks_, instruction.operation));
    }

    // MEASURED: MULi with the undefined length 10 changes nothing (PROBE6 und.7.length). The rest of
    // format 7 is taken to do the same.
    void inert() {
        wait(clocks_->decode);
        for (size_t k = 0; k < record.operand_count; ++k) find(k);
        implied();
        wait(Cost{0, UnmeasuredPath("inert")});
    }

    void branch_to(uint32_t address) {
        core.jump(address);
        record.taken = true;
        record.next_address = core.pc;
        core.bus.flush(core.pc);
    }

    // The instructions that chip.py times in _control: decode, operands, displacement, then `before`.
    void begin_control(int before) {
        wait(record.operand_count ? clocks_->decode : clocks_->branch_decode);
        operands();
        implied();
        wait(before);
    }

    void external_call(uint32_t entry) {
        // The descriptor is read as two words.
        const uint32_t module = table(entry, 2), offset = table(entry + 2, 2);
        move_sp(0u - 2);                    // MOD is pushed as four bytes, but only two are written
        push(2, core.mod);
        push(4, core.pc);
        core.mod = module;
        core.sb = table(module, 4) & kAddressMask;
        branch_to(table(module + 8, 4) + offset);
    }

    void return_from_trap(uint32_t discarded) {
        const uint32_t address = pop(4), module = pop(2), psr = pop(2);
        core.psr = psr;
        move_sp(discarded);                 // of the stack that is now in use
        core.mod = module;
        core.sb = table(module, 4) & kAddressMask;
        core.in_nmi_handler = false;
        branch_to(address);
    }

    void execute() {
        const clocks::Table& c = *clocks_;
        const auto& in = instruction;
        const int n = in.size;
        const auto disp = static_cast<uint32_t>(in.displacement);
        Facts& facts = record.facts;
        switch (in.operation) {
            case Operation::BR:
            case Operation::Bcond: {
                const bool taken = in.operation == Operation::BR || condition(in.field);
                wait(c.branch_decode);
                implied();
                wait(taken ? c.branch_taken : c.branch_not_taken);
                if (taken) branch_to(start.pc + disp);
                return;
            }
            case Operation::ACBi: {
                wait(c.ACBi_decode);
                operands();
                implied();
                const uint64_t value = (values[0] + static_cast<uint64_t>(in.quick())) & mask_of(n);
                wait(value ? c.ACBi_taken : c.ACBi_not_taken);
                store(value);
                if (value) branch_to(start.pc + disp);
                return;
            }
            case Operation::BSR:
                begin_control(c.BSR_before);
                push(4, core.pc);
                branch_to(start.pc + disp);
                return;
            case Operation::JSR:
                begin_control(c.JSR_before);
                push(4, core.pc);
                branch_to(record.operands[0].address);
                return;
            case Operation::JUMP:
                begin_control(c.JUMP_before);
                branch_to(record.operands[0].address);
                return;
            case Operation::CASEi:
                begin_control(in.operands[0].mode == Mode::Register ? c.CASEi_register : c.CASEi_before);
                branch_to(start.pc + low32(sign_extend(values[0], n)));
                return;
            case Operation::RET: {
                begin_control(c.RET_before);
                const uint32_t return_address = pop(4);
                wait(c.RET_after);
                move_sp(disp);
                branch_to(return_address);
                return;
            }
            case Operation::CXP:
                begin_control(c.CXP_before);
                external_call(table(core.mod + 4, 4) + 4 * disp);
                return;
            case Operation::CXPD:
                begin_control(c.CXPD_before);
                external_call(record.operands[0].address);
                return;
            case Operation::RXP: {
                begin_control(c.RXP_before);
                const uint32_t return_address = pop(4), module = pop(2);
                move_sp(2 + disp);
                core.mod = module;
                core.sb = table(module, 4) & kAddressMask;
                branch_to(return_address);
                return;
            }
            case Operation::RETT:
                begin_control(c.RETT_before);
                return_from_trap(disp);
                return;
            case Operation::RETI: {
                begin_control(reti_clocks(c));
                const uint32_t vector = table_status(kController, BusStatus::EndOfInterrupt);
                if (const auto controller = cascaded(vector)) {
                    table_status(*controller, BusStatus::EndOfInterruptCascaded);
                }
                return_from_trap(0);
                return;
            }
            case Operation::ENTER:
            case Operation::EXIT:
            case Operation::SAVE:
            case Operation::RESTORE: register_list(); return;
            case Operation::MOVMi:
            case Operation::CMPMi: block(); return;
            case Operation::SVC: refuse(Trap::SVC); return;
            case Operation::BPT: refuse(Trap::BPT); return;
            case Operation::FLAG:
                if (flag(psr::F)) {
                    refuse(Trap::FLG);
                    return;
                }
                break;
            // UNKNOWN: these two were never timed (DOC: ISR Appendix B's figures).
            case Operation::DIA:
                wait(Cost{3, UnmeasuredPath("DIA")});
                branch_to(start.pc);
                return;
            case Operation::WAIT:
                wait(Cost{6, UnmeasuredPath("WAIT")});
                waiting = true;
                return;
            case Operation::SETCFG:
                wait(clocks_->decode + clocks_->SETCFG);
                core.cfg = in.field;
                return;
            default: break;
        }

        const bool divides = is_divide(in.operation) || in.operation == Operation::DEIi;
        wait(clocks_->decode);
        if (!is_trapping && is_long(in.operation) && !core.was_long) wait(c.long_after_short);
        if (in.operation == Operation::TBITi || in.operation == Operation::SBITi ||
            in.operation == Operation::SBITIi || in.operation == Operation::CBITi ||
            in.operation == Operation::CBITIi || in.operation == Operation::IBITi) {
            bit();
            return;
        }
        if (in.operation == Operation::EXTi || in.operation == Operation::EXTSi ||
            in.operation == Operation::INSi || in.operation == Operation::INSSi) {
            field();
            return;
        }
        if (in.operand_count == 2 && is_writable_memory(in.operands[1]) &&
            in.operands[0].mode == Mode::Register && !is_trapping &&
            !clocks::kHasStoreClocks[static_cast<size_t>(in.operation)]) {
            wait(c.register_to_memory);
        }
        operands();
        if (divides && !(values[0] & mask_of(n))) {
            if (deferred) return;
            raise(Trap::DVZ);
            if (is_trapping) wait(trap_cost(*clocks_, in.operation));
            return;
        }
        const uint64_t source = values[0], dest = values[1];

        switch (in.operation) {
            case Operation::CHECKi: check(); return;
            case Operation::MOVSUi:
            case Operation::MOVUSi: {
                // MEASURED: with no MMU, plain moves (PROBE6).
                const uint64_t value = read(record.operands[0].address, n);
                wait(c.MOVSUi);
                write(record.operands[1].address, n, value);
                return;
            }
            default: break;
        }

        uint64_t result = 0;
        bool stores = true;
        switch (in.operation) {
            case Operation::NOP:
            case Operation::FLAG: stores = false; break;

            case Operation::MOVi:
            case Operation::MOVZBW:
            case Operation::MOVZiD: result = source; break;
            case Operation::MOVQi: result = static_cast<uint64_t>(in.quick()); break;
            case Operation::MOVXBW:
            case Operation::MOVXiD: result = static_cast<uint64_t>(sign_extend(source, record.operands[0].size)); break;
            case Operation::ADDR: result = record.operands[0].address; break;
            case Operation::CVTP: result = 8 * record.operands[0].address + core.r[in.field]; break;

            case Operation::ADDi: result = add(dest, source, false, n); break;
            case Operation::ADDCi: result = add(dest, source, flag(psr::C), n); break;
            case Operation::ADDQi:
                result = add(values[0], static_cast<uint64_t>(in.quick()) & mask_of(n), false, n);
                break;
            case Operation::SUBi: result = subtract(dest, source, false, n); break;
            case Operation::SUBCi: result = subtract(dest, source, flag(psr::C), n); break;
            case Operation::NEGi: result = subtract(0, source, false, n); break;
            case Operation::ABSi: {
                const int64_t value = sign_extend(source, n);
                facts.source = value;
                result = static_cast<uint64_t>(value < 0 ? -value : value);
                set_flag(psr::F, source == uint64_t{1} << (8 * n - 1));
                break;
            }
            case Operation::ADDPi:
            case Operation::SUBPi: result = decimal(source, dest); break;

            case Operation::ANDi: result = dest & source; break;
            case Operation::ORi: result = dest | source; break;
            case Operation::XORi: result = dest ^ source; break;
            case Operation::BICi: result = dest & ~source; break;
            case Operation::COMi: result = ~source; break;
            case Operation::NOTi: result = source ^ 1; break;
            case Operation::ASHi:
            case Operation::LSHi:
            case Operation::ROTi: result = shift(static_cast<int>(sign_extend(source, 1)), dest); break;

            case Operation::CMPi: compare(source, dest, n); stores = false; break;
            case Operation::CMPQi:
                compare(static_cast<uint64_t>(in.quick()) & mask_of(n), values[0], n);
                stores = false;
                break;
            case Operation::Scondi:
                facts.condition = condition(in.field);
                result = facts.condition;
                break;

            case Operation::MULi: result = source * dest; break;
            case Operation::MEIi: result = source * (dest & mask_of(n)); break;
            case Operation::DEIi: result = divide_extended(source, dest); break;
            case Operation::QUOi:
            case Operation::REMi:
            case Operation::DIVi:
            case Operation::MODi: result = divide(sign_extend(source, n), sign_extend(dest, n)); break;
            case Operation::INDEXi: {
                uint32_t& accumulator = core.r[in.field];
                accumulator = low32(static_cast<int64_t>(accumulator * (source + 1) + dest));
                stores = false;
                break;
            }
            case Operation::FFSi: result = find_first_set(source, static_cast<int>(values[1])); break;

            case Operation::LPRi: load_processor_register(values[0]); stores = false; break;
            case Operation::SPRi:
                facts.processor_register = in.field;
                result = processor_register(in.field);
                break;
            // MEASURED: a double word works as a word does (PROBE6 psr.*).
            case Operation::BICPSRi: core.psr &= ~static_cast<uint32_t>(values[0]); stores = false; break;
            case Operation::BISPSRi: core.psr |= static_cast<uint32_t>(values[0] & 0xFFFF); stores = false; break;
            case Operation::ADJSPi: move_sp(0u - low32(sign_extend(values[0], n))); stores = false; break;
            default: stores = false; break;
        }
        wait(integer_cost(*clocks_, record));
        if (stores) store(result);
        if (in.operation == Operation::BICPSRi || in.operation == Operation::BISPSRi) core.bus.flush(core.pc);
    }

    static bool is_writable_memory(const GeneralOperand& operand) {
        return operand.mode != Mode::Register && operand.mode != Mode::Immediate && operand.access != Access::Read;
    }

    uint64_t decimal(uint64_t source, uint64_t dest) {
        record.facts.source_bits = source;
        record.facts.dest_bits = dest;
        const bool adds = instruction.operation == Operation::ADDPi;
        int carry = flag(psr::C);
        uint64_t result = 0;
        for (int digit = 0; digit < 2 * instruction.size; ++digit) {
            const int x = static_cast<int>(source >> 4 * digit & 15), y = static_cast<int>(dest >> 4 * digit & 15);
            int sum = adds ? y + x + carry : y - x - carry;
            carry = adds ? sum > 9 : sum < 0;
            if (carry) sum += adds ? -10 : 10;
            result |= static_cast<uint64_t>(sum & 15) << 4 * digit;
        }
        set_flag(psr::C, carry);
        set_flag(psr::F, false);
        return result;
    }

    // MEASURED: the count is taken modulo 32, with its sign, at every length (PROBE, PROBE6).
    uint64_t shift(int count, uint64_t value) {
        count %= 32;
        record.facts.count = count;
        const int bits = 8 * instruction.size;
        switch (instruction.operation) {
            case Operation::ROTi: {
                const int left = (count % bits + bits) % bits;
                return left ? value << left | value >> (bits - left) : value;
            }
            case Operation::ASHi:
                if (count < 0) return static_cast<uint64_t>(sign_extend(value, instruction.size) >> -count);
                return value << count;
            default: return count < 0 ? value >> -count : value << count;
        }
    }

    uint64_t divide(int64_t divisor, int64_t dividend) {
        record.facts.source = divisor;
        record.facts.dest = dividend;
        // Both came from 32 bits, so nothing overflows. The most negative number by -1 is cut back to
        // itself, as it is on the chip (MEASURED: PROBE6 quo*.lowest).
        const int64_t quotient = dividend / divisor, remainder = dividend % divisor;
        const bool adjusts = remainder != 0 && (remainder < 0) != (divisor < 0);
        switch (instruction.operation) {
            case Operation::QUOi: return static_cast<uint64_t>(quotient);
            case Operation::REMi: return static_cast<uint64_t>(remainder);
            case Operation::DIVi: return static_cast<uint64_t>(quotient - adjusts);
            default: return static_cast<uint64_t>(adjusts ? remainder + divisor : remainder);
        }
    }

    uint64_t divide_extended(uint64_t divisor, uint64_t dividend) {
        // INFERRED: a restoring divider that takes the bits one at a time. If the quotient needs another bit,
        // that bit is lost, and the remainder may be too long for its register. This gives all nine points
        // that were measured, with a high half equal to, above and far above the divisor at each length
        // (PROBE6 dei*.*). A register of another width would do so as well.
        const int bits = 8 * instruction.size;
        const uint64_t mask = mask_of(instruction.size);
        uint64_t remainder = dividend >> bits, quotient = 0;
        if (remainder >= divisor) remainder -= divisor;
        for (int bit = bits; bit--;) {
            remainder = (2 * remainder + (dividend >> bit & 1)) & (2 * mask + 1);
            quotient *= 2;
            if (remainder >= divisor) {
                remainder -= divisor;
                ++quotient;
            }
        }
        return (remainder & mask) | quotient << bits;
    }

    // The base is shifted down, with its sign, so a start beyond it finds the sign (INFERRED from PROBE6's
    // edge.ffsd.32.1 and edge.ffsd.40.ffffffff).
    uint64_t find_first_set(uint64_t base, int first) {
        const int64_t rest = sign_extend(base, instruction.size) >> std::min(first, 63);
        record.facts.start = first;
        record.facts.position = rest ? first + std::countr_zero(static_cast<uint64_t>(rest)) : -1;
        set_flag(psr::F, !rest);
        return rest ? static_cast<uint64_t>(record.facts.position) : 0;
    }

    void check() {
        const clocks::Table& c = *clocks_;
        const int n = instruction.size;
        const uint32_t bounds = record.operands[0].address;
        const int64_t value = sign_extend(values[1], n);
        // Both bounds are always read, even if the number is above the upper one (MEASURED: PROBE9 check-*, by
        // what odd addresses cost).
        const int64_t upper = sign_extend(read(bounds, n), n);
        const uint64_t lower_bits = read(bounds + static_cast<uint32_t>(n), n);
        const int64_t lower = sign_extend(lower_bits, n);
        record.facts.bound = value > upper ? 1 : value < lower ? -1 : 0;
        const int bound = record.facts.bound;
        wait(bound > 0 ? c.CHECKi_high : bound < 0 ? c.CHECKi_low : c.CHECKi_inside);
        // The bounds are compared as signed numbers, but the index is a 32-bit subtraction of the number and
        // the lower bound extended with zeros: 27 - (-100) leaves FFFFFF7F as bytes and FFFF007F as words, not
        // the 0000007F of ISR 5-38. A number that is out of bounds is no different (MEASURED: CONFORM, CONF2
        // 182 and 183, and PROBE8's 57 cases, 50 of them bytes and words).
        core.r[instruction.field] = low32(static_cast<int64_t>((values[1] & mask_of(n)) - lower_bits));
        set_flag(psr::F, bound != 0);
    }

    uint32_t processor_register(uint8_t number) const {
        switch (number) {
            case kUpsr: return core.psr & 0xFF;
            case kFp: return core.fp;
            case kSp: return core.stack[(core.psr & psr::S) != 0];
            case kSb: return core.sb;
            case kPsr: return core.psr;
            case kIntbase: return core.intbase;
            case kMod: return core.mod;
            // The rest are reserved. MEASURED: PROBE6 operand.spr-*.
            case kPc: return start.pc;
            case kCfg: return 8;
            default: return core.r[number];
        }
    }

    // A source shorter than the register is filled with zeros, and one that is longer is cut.
    void load_processor_register(uint64_t value) {
        record.facts.processor_register = instruction.field;
        const uint32_t address = static_cast<uint32_t>(value) & kAddressMask;
        switch (instruction.field) {
            case kUpsr: core.psr = merge(core.psr, value, 1); break;
            case kFp: core.fp = address; break;
            case kSp: core.sp() = address; break;
            case kSb: core.sb = address; break;
            case kPsr: core.psr = merge(core.psr, value, std::min<int>(instruction.size, 2)); break;
            case kIntbase: core.intbase = address; break;
            case kMod: core.mod = address & 0xFFFF; break;
            default: break;                     // UNKNOWN: a reserved register was never loaded
        }
    }

    // In a register, the bit's number is taken modulo 32 (MEASURED: PROBE6 edge.tbitd.33).
    void bit() {
        const clocks::Table& c = *clocks_;
        const Operation op = instruction.operation;
        operands();
        implied();
        const int64_t number = sign_extend(values[0], instruction.size);
        const Operand& base = record.operands[1];
        const bool tests = op == Operation::TBITi;
        const auto changed = [&](uint32_t value, uint32_t bit) {
            set_flag(psr::F, (value & bit) != 0);
            switch (op) {
                case Operation::SBITi:
                case Operation::SBITIi: return value | bit;
                case Operation::CBITi:
                case Operation::CBITIi: return value & ~bit;
                case Operation::IBITi: return value ^ bit;
                default: return value;
            }
        };
        if (!base.in_memory()) {
            wait(tests ? c.bit_test : op == Operation::IBITi ? c.bit_invert : c.bit_set);
            const uint32_t bit = 1u << (number & 31);
            if (base.mode == Mode::Register) {
                uint32_t& target = core.r[base.register_number];
                target = changed(target, bit);
            }
            return;
        }
        record.facts.address = (base.address + low32(number >> 3)) & kAddressMask;
        wait(c.bit_memory);
        const auto value = static_cast<uint32_t>(
            read(record.facts.address, 1, tests ? BusStatus::Data : BusStatus::ReadForModify));
        // A constant bit number takes 1 to 2.4 clocks less than this on the board (MEASURED: PROBE9). Why is not
        // known, and it is not modelled.
        wait(tests ? c.bit_memory_test : op == Operation::IBITi ? c.bit_memory_invert : c.bit_memory_set);
        const uint32_t result = changed(value, 1u << (number & 7));
        if (!tests) write(record.facts.address, 1, result);
    }

    // A field is in one double word: what runs off its end is not read, and not written (MEASURED: PROBE6
    // edge.extsd.* and edge.inssd.long-memory). In its place come copies of the top bit.
    void field() {
        const clocks::Table& c = *clocks_;
        const Operation op = instruction.operation;
        const bool extracts = op == Operation::EXTi || op == Operation::EXTSi;
        const bool is_short = op == Operation::EXTSi || op == Operation::INSSi;
        operands();
        implied();
        const int32_t position = is_short ? instruction.constant >> 5 : static_cast<int32_t>(core.r[instruction.field]);
        const int length = is_short ? (instruction.constant & 31) + 1 : instruction.displacement;
        const Operand& base = record.operands[extracts ? 0 : 1];
        const bool in_memory = base.in_memory();
        const int offset = position & (in_memory ? 7 : 31);
        // UNKNOWN: a length that is not from 1 to 32.
        const uint32_t mask = length >= 32 ? ~0u : length <= 0 ? 0 : (1u << length) - 1;
        record.facts.offset = position;
        wait(op == Operation::EXTi    ? c.EXTi_base
             : op == Operation::EXTSi ? c.EXTSi_base
             : op == Operation::INSi  ? c.INSi_base
                                      : c.INSSi_base);
        uint32_t whole = base.mode == Mode::Register ? core.r[base.register_number] : 0;
        if (in_memory) {
            record.facts.address = (base.address + static_cast<uint32_t>(position >> 3)) & kAddressMask;
            wait(c.field_memory);
            whole = static_cast<uint32_t>(
                read(record.facts.address, 4, extracts ? BusStatus::Data : BusStatus::ReadForModify));
            if (extracts) wait(op == Operation::EXTi ? c.EXTi_memory : c.EXTSi_memory);
        }
        if (offset) wait(extracts ? c.extract_some + c.extract_bit * offset : c.insert_some + c.insert_bit * offset);
        if (extracts) {
            store(static_cast<uint32_t>(static_cast<int32_t>(whole) >> offset) & mask);
            return;
        }
        whole = (whole & ~(mask << offset)) | (static_cast<uint32_t>(values[0]) & mask) << offset;
        if (in_memory) {
            wait(op == Operation::INSi ? c.INSi_memory : c.INSSi_memory);
            write(record.facts.address, 4, whole);
        } else if (base.mode == Mode::Register) {
            core.r[base.register_number] = whole;
        }
    }

    void register_list() {
        const clocks::Table& c = *clocks_;
        implied();
        const uint8_t list = instruction.constant;
        record.facts.registers = static_cast<uint8_t>(std::popcount(list));
        const auto push_one = [&](uint32_t value) {
            push(4, value);
            wait(c.registers_write);
        };
        const auto pop_one = [&] {
            const uint32_t value = pop(4);
            wait(c.registers_read);
            return value;
        };
        switch (instruction.operation) {
            case Operation::ENTER:
                wait(c.ENTER_base + (list ? c.ENTER_some : 0));
                push_one(core.fp);
                core.fp = core.sp();
                move_sp(0u - static_cast<uint32_t>(instruction.displacement));
                break;
            case Operation::EXIT: wait(c.EXIT_base + (list ? c.EXIT_some : 0)); break;
            case Operation::SAVE: wait(c.SAVE_base + (list ? c.SAVE_some : 0)); break;
            default: wait(c.RESTORE_base + (list ? c.RESTORE_some : 0)); break;
        }
        if (instruction.operation == Operation::ENTER || instruction.operation == Operation::SAVE) {
            for (size_t n = 0; n < 8; ++n) {
                if (list >> n & 1) push_one(core.r[n]);
            }
            return;
        }
        // Bit 0 is R7, so this too goes from bit 0 up.
        for (size_t n = 0; n < 8; ++n) {
            if (list >> n & 1) core.r[7 - n] = pop_one();
        }
        if (instruction.operation == Operation::EXIT) {
            core.sp() = core.fp;
            core.fp = pop_one() & kAddressMask;
        }
    }

    void block() {
        const clocks::Table& c = *clocks_;
        const bool moves = instruction.operation == Operation::MOVMi;
        const int n = instruction.size;
        wait(clocks_->decode);
        operands();
        implied();
        wait(moves ? c.MOVMi_base : c.CMPMi_base);
        if (n == 1) wait(c.block_bytes);
        // MEASURED: only the low four bits of the length count (PROBE6 edge.movmd-6).
        const uint32_t elements = (static_cast<uint32_t>(instruction.displacement) & 15) / static_cast<uint32_t>(n) + 1;
        uint32_t k = 0;
        for (bool is_over = false; k < elements && !is_over && !deferred; ++k) {
            const uint32_t offset = k * static_cast<uint32_t>(n);
            const uint64_t first = read(record.operands[0].address + offset, n);
            wait(moves ? c.MOVMi_middle : c.CMPMi_middle);
            if (moves) {
                write(record.operands[1].address + offset, n, first);
            } else {
                const uint64_t second = read(record.operands[1].address + offset, n);
                compare(first, second, n);
                is_over = first != second;
            }
            wait(moves ? c.MOVMi_element : c.CMPMi_element);
        }
        record.facts.elements = k;
    }

    // --- strings --------------------------------------------------------------------------------

    // Options: bit 0 translates, bit 1 goes backwards, and bits 2 and 3 are 01 for W and 11 for U. 10 is
    // undefined, and is taken as neither (MEASURED for a count of 0 alone: PROBE6 operand.movsb-10).
    bool translates() const { return instruction.field & 1; }
    bool goes_backwards() const { return instruction.field & 2; }
    bool until_match() const { return instruction.field >> 2 == 3; }
    bool while_match() const { return instruction.field >> 2 == 1; }
    StringCosts costs() const {
        return string_costs(*clocks_, instruction.operation, goes_backwards() || until_match() || while_match());
    }
    bool compares() const {
        return instruction.operation == Operation::CMPSi || instruction.operation == Operation::CMPST;
    }
    bool moves() const {
        return instruction.operation == Operation::MOVSi || instruction.operation == Operation::MOVST;
    }

    void start_string() {
        Facts& facts = record.facts;
        facts.limit = core.r[0];
        facts.source_address = core.r[1];
        facts.dest_address = core.r[2];
        facts.backward = goes_backwards();
        facts.match = until_match() || while_match();
        set_flag(psr::F, false);
        if (compares()) compare(0, 0, 1);
        if (!core.r[0]) {
            wait(costs().zero);
            return;
        }
        wait(costs().base);
        core.in_string = true;
        string_element();
    }

    void string_element() {
        const StringCosts cost = costs();
        const int n = translates() ? 1 : instruction.size;
        const uint32_t delta = static_cast<uint32_t>(goes_backwards() ? -n : n);
        ++record.facts.elements;
        uint64_t value = read(core.r[1], n);
        const uint64_t other = compares() ? read(core.r[2], n) : 0;
        wait(cost.element);
        if (translates()) value = read(core.r[3] + static_cast<uint32_t>(value), 1);
        const uint64_t match = core.r[4] & mask_of(n);
        const bool is_matched = (until_match() && value == match) || (while_match() && value != match);
        const bool differs = compares() && !is_matched && value != other;
        // The model has a store for the element that stops MOVSi too. It was never timed, and the element
        // is not copied.
        if (moves() && !is_matched) write(core.r[2], n, value);
        if (is_matched || differs) {
            record.facts.stopped = true;
            wait(cost.stopped);
            set_flag(psr::F, is_matched);
            if (differs) compare(value, other, n);
            end_string();
            return;
        }
        wait(cost.next);
        core.r[1] += delta;
        if (moves() || compares()) core.r[2] += delta;
        if (--core.r[0] == 0) {
            end_string();
        } else {
            core.pc = start.pc;                 // an interrupt returns to the string itself
            core.in_string = true;
        }
    }

    void end_string() {
        core.in_string = false;
        core.jump(start.pc + instruction.length);
    }

    // --- floating point -------------------------------------------------------------------------

    // The CPU passes the operands to the NS32081 and waits for it. Those slave-processor cycles have
    // statuses of their own, which BusStatus leaves out, as they reach no device on the board.
    void floating() {
        const clocks::Table& c = *clocks_;
        const Operation op = instruction.operation;
        const bool loads_integer = op == Operation::MOVif || op == Operation::LFSR;
        for (size_t k = 0; k < record.operand_count; ++k) {
            fetch_operand(k);
            const Operand& operand = record.operands[k];
            if (!operand.in_memory() || operand.access == Access::Write) continue;
            wait(loads_integer ? c.slave_load_integer : c.slave_load + c.slave_load_more * (operand.size / 8));
        }
        if (op == Operation::LFSR || op == Operation::SFSR) {
            wait(float_cost(*clocks_, record));
            if (op == Operation::LFSR) {
                core.fsr = static_cast<uint32_t>(values[0]) & 0xFFFF;       // the NS32081 has no more
            } else {
                if (record.operands[0].in_memory()) wait(c.SFSR_store);
                store(core.fsr);
            }
            return;
        }

        const Operand& source = record.operands[0];
        const Operand& dest = record.operands[1];
        FloatInstruction in{op, source.size, dest.size, values[0], values[1]};
        if (op == Operation::MOVif) in.source = static_cast<uint64_t>(sign_extend(values[0], source.size));
        const FloatResult result = run_float(in, core.fsr, options);
        // UNKNOWN: how long it takes to refuse a reserved operand. It is timed as a zero.
        const auto timed = [&](uint64_t bits, int size) { return is_reserved_operand(bits, size) ? 0 : bits; };
        if (op == Operation::MOVif) {
            record.facts.source = static_cast<int64_t>(in.source);
        } else {
            record.facts.source_bits = timed(in.source, source.size);
            if (dest.access != Access::Write) record.facts.dest_bits = timed(in.dest, dest.size);
        }
        wait(float_cost(*clocks_, record));
        if (deferred) return;                       // the operands were not all read
        core.fsr = result.fsr;
        if (result.traps) {
            // INFERRED: the usual time of the operation, then that of Trap (UND) (DOC: the Guide's cost model).
            raise(Trap::FPU);
            wait(Cost{c.UND_trap, UnmeasuredPath("FPU.trap")});
            return;
        }
        if (op == Operation::CMPf) {
            set_flag(psr::Z, result.order == 0);
            set_flag(psr::N, result.order > 0);
            set_flag(psr::L, false);
            return;
        }
        if (dest.in_memory()) {
            const bool stores_integer =
                op == Operation::ROUNDfi || op == Operation::TRUNCfi || op == Operation::FLOORfi;
            wait(stores_integer ? c.slave_store_integer
                                : (op == Operation::MOVif ? c.MOVif_store : c.slave_store) +
                                      c.slave_store_more * (dest.size / 8));
        }
        store(result.value);
    }

    // --- a step ---------------------------------------------------------------------------------

    StepStatus step(Clock new_deadline) {
        deadline = new_deadline;
        if (!is_resuming) {
            const bool takes_nmi = nmi_latch && (options.nmi_nests || !core.in_nmi_handler);
            const bool takes_int = int_line && flag(psr::I);
            if (waiting && !takes_nmi && !takes_int) {
                core.bus.wait_until(deadline);
                return StepStatus::Waiting;
            }
            waiting = false;
            // In this order if there are several (DOC: ISR 6-11). P is never set within a string.
            unit = takes_nmi                                      ? Unit::Nmi
                   : takes_int                                    ? Unit::Int
                   : !core.in_string && flag(psr::P)              ? Unit::Trace
                                                                  : Unit::Instruction;
            if (takes_nmi) nmi_latch = false;
            start = core;
            log.clear();
            is_trapping = false;
            if (unit == Unit::Instruction && !core.in_string) decode_next();
            if (unit != Unit::Instruction || !core.in_string) begin_record();
        }
        const Step record_at_start = record;
        is_resuming = false;
        run_unit();
        if (trap && *trap == Trap::DVZ && !is_trapping && !deferred) {
            // Do it again as a trap, which chip.py times differently from the start.
            is_trapping = true;
            core = start;
            record = record_at_start;
            run_unit();
        }
        if (trap && !deferred) take_trap();
        if (deferred) {
            core = start;
            record = record_at_start;
            waiting = false;
            is_resuming = true;
            return StepStatus::Deferred;
        }
        record.finished = core.bus.time();
        if (!record.taken) record.next_address = core.pc;
        if (recorded_to) *recorded_to = record;
        return core.in_string ? StepStatus::BetweenElements : StepStatus::Completed;
    }

    void run_unit() {
        replayed = 0;
        deferred = false;
        trap.reset();
        switch (unit) {
            case Unit::Nmi: interrupt(true); break;
            case Unit::Int: interrupt(false); break;
            case Unit::Trace: trace(); break;
            case Unit::Instruction: run_instruction(); break;
        }
    }

    void decode_next() {
        std::array<uint8_t, kMaxInstructionBytes> bytes;
        memory.fetch(core.pc, bytes);
        instruction = decode(bytes);
    }

    void begin_record() {
        record = Step{};
        record.address = core.pc;
        record.started = core.bus.time();
    }

    void abandon() {
        is_resuming = false;
        core.in_string = false;
        waiting = false;
    }
};

Cpu::Cpu(Memory& memory, const BoardTiming& board, const CpuOptions& options)
    : state_(std::make_unique<State>(memory, board, options)) {}
Cpu::~Cpu() = default;

void Cpu::reset() {
    State& s = *state_;
    s.abandon();
    s.nmi_latch = false;
    s.core.in_nmi_handler = false;
    s.core.was_long = false;
    s.core.psr = s.core.cfg = s.core.fsr = 0;
    s.core.bus.boot();
    set(Register::PC, 0);
}

StepStatus Cpu::step(Clock deadline) { return state_->step(deadline); }

Clock Cpu::clock() const { return state_->core.bus.time(); }
Clock Cpu::deferred_until() const { return state_->deferred_until; }
bool Cpu::mid_instruction() const { return state_->is_resuming; }
bool Cpu::is_waiting() const { return state_->waiting; }

void Cpu::set_int(bool asserted) { state_->int_line = asserted; }
void Cpu::signal_nmi() { state_->nmi_latch = true; }
bool Cpu::int_asserted() const { return state_->int_line; }
bool Cpu::nmi_pending() const { return state_->nmi_latch; }
bool Cpu::in_nmi_handler() const { return state_->core.in_nmi_handler; }

uint32_t Cpu::get(Register id) const {
    const State::Core& core = state_->core;
    switch (id) {
        case Register::PC: return core.pc;
        case Register::SP: return core.stack[(core.psr & psr::S) != 0];
        case Register::SP0: return core.stack[0];
        case Register::SP1: return core.stack[1];
        case Register::FP: return core.fp;
        case Register::SB: return core.sb;
        case Register::MOD: return core.mod;
        case Register::INTBASE: return core.intbase;
        case Register::PSR: return core.psr;
        case Register::CFG: return core.cfg;
        case Register::FSR: return core.fsr;
        default: break;
    }
    const auto n = static_cast<size_t>(id);
    return id <= Register::R7 ? core.r[n] : core.f[n - static_cast<size_t>(Register::F0)];
}

void Cpu::set(Register id, uint32_t value) {
    State::Core& core = state_->core;
    const auto n = static_cast<size_t>(id);
    value &= 0xFFFFFFFFu >> (32 - kRegisters[n].width_bits);
    core.in_string = false;             // a string that is under way starts again from its registers
    switch (id) {
        case Register::PC:
            core.pc = value;
            core.bus.flush(value);
            state_->waiting = false;
            return;
        case Register::SP: core.sp() = value; return;
        case Register::SP0: core.stack[0] = value; return;
        case Register::SP1: core.stack[1] = value; return;
        case Register::FP: core.fp = value; return;
        case Register::SB: core.sb = value; return;
        case Register::MOD: core.mod = value; return;
        case Register::INTBASE: core.intbase = value; return;
        case Register::PSR: core.psr = value; return;
        case Register::CFG: core.cfg = value; return;
        case Register::FSR: core.fsr = value; return;
        default: break;
    }
    if (id <= Register::R7) {
        core.r[n] = value;
    } else {
        core.f[n - static_cast<size_t>(Register::F0)] = value;
    }
}

void Cpu::record_to(Step* step) { state_->recorded_to = step; }
std::span<const std::string_view> Cpu::unmeasured_paths() const { return state_->unmeasured; }
std::span<const std::string_view> Cpu::all_unmeasured_paths() { return kUnmeasuredPaths; }
void Cpu::clear_unmeasured_paths() { state_->unmeasured.clear(); }

}  // namespace ns32k
