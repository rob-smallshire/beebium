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


// A port of ns32k_probe/timing/chip.py, which is copyright 2026 Robert Smallshire and MIT-licensed
// (the notice is in Timings.hpp).

#include "Replay.hpp"

#include <stdexcept>
#include <string>

#include "Timings.hpp"

namespace ns32k::testing {

namespace {

bool is_pair(Operation operation) { return operation == Operation::MEIi || operation == Operation::DEIi; }

}  // namespace

void Replay::wait(const Cost& cost) {
    bus_.wait(cost.clocks);
    if (!cost.unmeasured.empty()) ++unmeasured_;
}

Clock Replay::data(uint32_t address, int size) {
    bus_.prefetch();
    for (uint32_t at = address, end = address + static_cast<uint32_t>(size); at < end;) {
        bus_.data_cycle();
        at += (at & 1 || end - at == 1) ? 1 : 2;
    }
    return bus_.free();
}

void Replay::read(uint32_t address, int size) {
    const Clock end = data(address, size);
    bus_.wait(end - clocks::read_overlap - bus_.time());
}

void Replay::write(uint32_t address, int size) {
    const Clock end = data(address, size);
    bus_.wait(end + clocks::write_tail - bus_.time());
}

void Replay::displacement(int length) {
    bus_.take(length);
    if (length == 4) wait(clocks::displacement_4);
}

void Replay::address(const Operand& operand) {
    using namespace clocks;
    switch (operand.mode) {
        case Mode::Register: return;
        case Mode::Immediate:
            bus_.take(operand.size);
            wait(immediate);
            if (operand.size >= 4) wait(immediate_4);
            return;
        case Mode::TopOfStack: wait(operand.access == Access::Write ? tos_write : tos_read); break;
        case Mode::Relative:
        case Mode::Absolute:
            displacement(operand.displacement_sizes[0]);
            wait(clocks::address);
            break;
        case Mode::MemoryRelative:
        case Mode::External:
            displacement(operand.displacement_sizes[0]);
            wait(clocks::address);
            for (size_t k = 0; k < operand.pointer_count; ++k) {
                read(operand.pointers[k], 4);
                wait(pointer);
            }
            displacement(operand.displacement_sizes[1]);
            wait(pointer_displacement);
            break;
        case Mode::IndexedRegister: break;
    }
    if (operand.scale) {
        wait(index);
        wait(operand.scale == 1 ? index_1 : operand.scale == 2 ? index_2 : operand.scale == 4 ? index_4 : index_8);
        if (operand.access == Access::Address) wait(index_address);
    }
}

void Replay::operands(const Step& step) {
    for (size_t k = 0; k < step.operand_count; ++k) {
        const Operand& operand = step.operands[k];
        address(operand);
        const bool modifies = operand.access == Access::ReadModifyWrite;
        if (!operand.in_memory() || !(operand.access == Access::Read || modifies)) continue;
        if (is_pair(step.operation) && modifies) {
            // Each half of a double-length destination moves by itself. Only the low half is an
            // operand of MEIi.
            read(operand.address, step.size);
            if (step.operation == Operation::DEIi) read(operand.address + step.size, step.size);
        } else {
            read(operand.address, operand.size);
        }
    }
}

void Replay::store(const Step& step) {
    if (step.operand_count == 0) return;
    const Operand& operand = step.operands[step.operand_count - 1u];
    const bool modifies = operand.access == Access::ReadModifyWrite;
    if (!operand.in_memory() || !(operand.access == Access::Write || modifies)) return;
    if (is_pair(step.operation) && modifies) {
        write(operand.address, step.size);
        write(operand.address + step.size, step.size);
    } else {
        write(operand.address, operand.size);
    }
}

void Replay::implied(const Step& step) {
    for (size_t k = 0; k < step.implied_count; ++k) bus_.take(step.implied[k]);
}

void Replay::accesses(const Step& step) {
    for (size_t k = 0; k < step.access_count; ++k) {
        const ImpliedAccess& access = step.accesses[k];
        access.is_write ? write(access.address, access.size) : read(access.address, access.size);
    }
}

void Replay::run(const Step& step) {
    const Operation op = step.operation;
    bus_.take(step.basic);
    if (step.facts.trap) {
        trap(step);
        bus_.flush(step.next_address);
    } else if (step.taken || op == Operation::Bcond || op == Operation::ACBi) {
        control(step);
        if (step.taken) bus_.flush(step.next_address);
    } else {
        switch (op) {
            case Operation::ENTER:
            case Operation::EXIT:
            case Operation::SAVE:
            case Operation::RESTORE: registers(step); break;
            case Operation::MOVMi:
            case Operation::CMPMi: block(step); break;
            case Operation::MOVSi:
            case Operation::MOVST:
            case Operation::CMPSi:
            case Operation::CMPST:
            case Operation::SKPSi:
            case Operation::SKPST: string(step); break;
            case Operation::ADDf:
            case Operation::SUBf:
            case Operation::MULf:
            case Operation::DIVf:
            case Operation::CMPf:
            case Operation::MOVf:
            case Operation::NEGf:
            case Operation::ABSf:
            case Operation::MOVLF:
            case Operation::MOVFL:
            case Operation::MOVif:
            case Operation::ROUNDfi:
            case Operation::TRUNCfi:
            case Operation::FLOORfi:
            case Operation::LFSR:
            case Operation::SFSR: floating(step); break;
            default:
                integer(step);
                if (op == Operation::BICPSRi || op == Operation::BISPSRi) bus_.flush(step.next_address);
        }
    }
    was_long_ = is_long(op);
}

void Replay::control(const Step& step) {
    using namespace clocks;
    const Operation op = step.operation;
    if (op == Operation::ACBi) {
        wait(ACBi_decode);
        operands(step);
        implied(step);
        wait(step.taken ? ACBi_taken : ACBi_not_taken);
        store(step);
        return;
    }
    if (op == Operation::BR || op == Operation::Bcond) {
        wait(branch_decode);
        implied(step);
        wait(step.taken ? branch_taken : branch_not_taken);
        return;
    }
    wait(step.operand_count ? decode : branch_decode);
    operands(step);
    implied(step);
    switch (op) {
        case Operation::BSR: wait(BSR_before); break;
        case Operation::JSR: wait(JSR_before); break;
        case Operation::JUMP: wait(JUMP_before); break;
        case Operation::CASEi:
            wait(step.operands[0].mode == Mode::Register ? CASEi_register : CASEi_before);
            break;
        case Operation::CXP: wait(CXP_before); break;
        case Operation::CXPD: wait(CXPD_before); break;
        case Operation::RXP: wait(RXP_before); break;
        case Operation::RET: wait(RET_before); break;
        case Operation::RETT: wait(RETT_before); break;
        // The core has accesses that the Python leaves out: those of the interrupt controllers.
        case Operation::RETI: wait(step.access_count > kRetiAccesses ? kRetiClocks : RETI_before); break;
        default: throw std::logic_error("no timing for a taken " + std::string(name(op)));
    }
    static_assert(module_access == 0, "each access of CXP, CXPD and RXP would need this wait");
    accesses(step);
    if (op == Operation::RET) wait(RET_after);
}

void Replay::trap(const Step& step) {
    wait(clocks::decode);
    operands(step);
    wait(trap_cost(step.operation));
    accesses(step);
}

void Replay::registers(const Step& step) {
    using namespace clocks;
    implied(step);
    const bool some = step.facts.registers != 0;
    switch (step.operation) {
        case Operation::ENTER: wait(ENTER_base + (some ? ENTER_some : 0)); break;
        case Operation::EXIT: wait(EXIT_base + (some ? EXIT_some : 0)); break;
        case Operation::SAVE: wait(SAVE_base + (some ? SAVE_some : 0)); break;
        default: wait(RESTORE_base + (some ? RESTORE_some : 0)); break;
    }
    for (size_t k = 0; k < step.access_count; ++k) {
        const ImpliedAccess& access = step.accesses[k];
        if (access.is_write) {
            write(access.address, access.size);
            wait(registers_write);
        } else {
            read(access.address, access.size);
            wait(registers_read);
        }
    }
}

void Replay::integer(const Step& step) {
    using namespace clocks;
    const Operation op = step.operation;
    wait(decode);
    if (is_long(op) && !was_long_) wait(long_after_short);
    switch (op) {
        case Operation::TBITi:
        case Operation::SBITi:
        case Operation::SBITIi:
        case Operation::CBITi:
        case Operation::CBITIi:
        case Operation::IBITi:
        case Operation::EXTi:
        case Operation::EXTSi:
        case Operation::INSi:
        case Operation::INSSi: bits(step); return;
        case Operation::CHECKi: {
            operands(step);
            const uint32_t bounds = step.operands[0].address;
            read(bounds, step.size);
            read(bounds + step.size, step.size);
            wait(step.facts.bound > 0 ? CHECKi_high : step.facts.bound < 0 ? CHECKi_low : CHECKi_inside);
            return;
        }
        case Operation::MOVSUi:
        case Operation::MOVUSi:
            operands(step);
            read(step.operands[0].address, step.size);
            wait(MOVSUi);
            write(step.operands[1].address, step.size);
            return;
        default: break;
    }
    const size_t count = step.operand_count;
    if (count == 2 && step.operands[1].in_memory() && step.operands[1].access != Access::Read &&
        step.operands[0].mode == Mode::Register && !kHasStoreClocks[static_cast<size_t>(op)]) {
        wait(register_to_memory);
    }
    operands(step);
    wait(integer_cost(step));
    store(step);
}

void Replay::bits(const Step& step) {
    using namespace clocks;
    const Operation op = step.operation;
    const Facts& facts = step.facts;
    operands(step);
    implied(step);
    const Operand& base =
        step.operands[0].access == Access::RegisterOrAddress ? step.operands[0] : step.operands[1];
    const bool extracts = op == Operation::EXTi || op == Operation::EXTSi;
    const bool inserts = op == Operation::INSi || op == Operation::INSSi;
    if (!extracts && !inserts) {
        const bool tests = op == Operation::TBITi;
        if (!base.in_memory()) {
            wait(tests ? bit_test : op == Operation::IBITi ? bit_invert : bit_set);
            return;
        }
        wait(bit_memory);
        read(facts.address, 1);
        wait(tests ? bit_memory_test : op == Operation::IBITi ? bit_memory_invert : bit_memory_set);
        if (!tests) write(facts.address, 1);
        return;
    }
    const int offset = facts.offset & (base.in_memory() ? 7 : 31);
    wait(op == Operation::EXTi    ? EXTi_base
         : op == Operation::EXTSi ? EXTSi_base
         : op == Operation::INSi  ? INSi_base
                                  : INSSi_base);
    if (base.in_memory()) {
        wait(field_memory);
        read(facts.address, 4);
        if (extracts) wait(op == Operation::EXTi ? EXTi_memory : EXTSi_memory);
    }
    if (offset) wait(extracts ? extract_some + extract_bit * offset : insert_some + insert_bit * offset);
    if (base.in_memory() && inserts) {
        wait(op == Operation::INSi ? INSi_memory : INSSi_memory);
        write(facts.address, 4);
    } else if (extracts) {
        store(step);
    }
}

void Replay::block(const Step& step) {
    using namespace clocks;
    const bool moves = step.operation == Operation::MOVMi;
    const uint32_t n = step.size;
    wait(decode);
    operands(step);
    implied(step);
    wait(moves ? MOVMi_base : CMPMi_base);
    if (n == 1) wait(block_bytes);
    for (uint32_t k = 0; k < step.facts.elements; ++k) {
        read(step.operands[0].address + k * n, step.size);
        wait(moves ? MOVMi_middle : CMPMi_middle);
        const uint32_t second = step.operands[1].address + k * n;
        moves ? write(second, step.size) : read(second, step.size);
        wait(moves ? MOVMi_element : CMPMi_element);
    }
}

void Replay::string(const Step& step) {
    const Operation op = step.operation;
    const Facts& facts = step.facts;
    const bool translates = op == Operation::MOVST || op == Operation::CMPST || op == Operation::SKPST;
    const bool moves = op == Operation::MOVSi || op == Operation::MOVST;
    const bool compares = op == Operation::CMPSi || op == Operation::CMPST;
    const uint32_t n = translates ? 1 : step.size;
    const StringCosts costs = string_costs(op, facts.backward || facts.match);
    if (!facts.limit) {
        wait(costs.zero);
        return;
    }
    wait(costs.base);
    const uint32_t delta = facts.backward ? 0u - n : n;
    for (uint32_t k = 0; k < facts.elements; ++k) {
        read(facts.source_address + k * delta, static_cast<int>(n));
        if (compares) read(facts.dest_address + k * delta, static_cast<int>(n));
        wait(costs.element);
        if (translates) read(facts.source_address, 1);      // the table: its address does not matter
        if (moves) write(facts.dest_address + k * delta, static_cast<int>(n));
        if (facts.stopped && k == facts.elements - 1) {
            wait(costs.stopped);
        } else {
            wait(costs.next);
        }
    }
}

void Replay::floating(const Step& step) {
    using namespace clocks;
    const Operation op = step.operation;
    for (size_t k = 0; k < step.operand_count; ++k) {
        const Operand& operand = step.operands[k];
        address(operand);
        if (!operand.in_memory() || operand.access == Access::Write) continue;
        read(operand.address, operand.size);
        if (op == Operation::MOVif || op == Operation::LFSR) {
            wait(slave_load_integer);
        } else {
            wait(slave_load + slave_load_more * (operand.size / 8));
        }
    }
    wait(float_cost(step));
    const Operand& last = step.operands[step.operand_count - 1u];
    if (!last.in_memory() || last.access == Access::Read) return;
    if (op == Operation::ROUNDfi || op == Operation::TRUNCfi || op == Operation::FLOORfi) {
        wait(slave_store_integer);
    } else if (op == Operation::SFSR) {
        wait(SFSR_store);
    } else {
        wait((op == Operation::MOVif ? MOVif_store : slave_store) + slave_store_more * (last.size / 8));
    }
    write(last.address, last.size);
}

}  // namespace ns32k::testing
