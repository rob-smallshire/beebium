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

Clock Replay::data(uint32_t address, int size, bool is_write) {
    bus_.prefetch();
    for (uint32_t at = address, end = address + static_cast<uint32_t>(size); at < end;) {
        bus_.data_cycle(at, is_write);
        at += (at & 1 || end - at == 1) ? 1 : 2;
    }
    return bus_.free();
}

void Replay::read(uint32_t address, int size) {
    const Clock end = data(address, size, false);
    bus_.wait(end - clocks_->read_overlap - bus_.time());
}

void Replay::write(uint32_t address, int size) {
    const Clock end = data(address, size, true);
    bus_.wait(end + clocks_->write_tail - bus_.time());
}

void Replay::displacement(int length) {
    bus_.take(length);
    if (length == 4) wait(clocks_->displacement_4);
}

void Replay::address(const Operand& operand) {
    const clocks::Table& c = *clocks_;
    switch (operand.mode) {
        case Mode::Register: return;
        case Mode::Immediate:
            bus_.take(operand.size);
            wait(c.immediate);
            if (operand.size >= 4) wait(c.immediate_4);
            return;
        case Mode::TopOfStack: wait(operand.access == Access::Write ? c.tos_write : c.tos_read); break;
        case Mode::Relative:
        case Mode::Absolute:
            displacement(operand.displacement_sizes[0]);
            wait(clocks_->address);
            break;
        case Mode::MemoryRelative:
        case Mode::External:
            displacement(operand.displacement_sizes[0]);
            wait(clocks_->address);
            for (size_t k = 0; k < operand.pointer_count; ++k) {
                read(operand.pointers[k], 4);
                wait(c.pointer);
            }
            displacement(operand.displacement_sizes[1]);
            wait(c.pointer_displacement);
            break;
        case Mode::IndexedRegister: break;
    }
    if (operand.scale) {
        wait(c.index);
        wait(operand.scale == 1   ? c.index_1
             : operand.scale == 2 ? c.index_2
             : operand.scale == 4 ? c.index_4
                                  : c.index_8);
        if (operand.access == Access::Address) wait(c.index_address);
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
    const clocks::Table& c = *clocks_;
    const Operation op = step.operation;
    if (op == Operation::ACBi) {
        wait(c.ACBi_decode);
        operands(step);
        implied(step);
        wait(step.taken ? c.ACBi_taken : c.ACBi_not_taken);
        store(step);
        return;
    }
    if (op == Operation::BR || op == Operation::Bcond) {
        wait(c.branch_decode);
        implied(step);
        wait(step.taken ? c.branch_taken : c.branch_not_taken);
        return;
    }
    wait(step.operand_count ? c.decode : c.branch_decode);
    operands(step);
    implied(step);
    switch (op) {
        case Operation::BSR: wait(c.BSR_before); break;
        case Operation::JSR: wait(c.JSR_before); break;
        case Operation::JUMP: wait(c.JUMP_before); break;
        case Operation::CASEi:
            wait(step.operands[0].mode == Mode::Register ? c.CASEi_register : c.CASEi_before);
            break;
        case Operation::CXP: wait(c.CXP_before); break;
        case Operation::CXPD: wait(c.CXPD_before); break;
        case Operation::RXP: wait(c.RXP_before); break;
        case Operation::RET: wait(c.RET_before); break;
        case Operation::RETT: wait(c.RETT_before); break;
        // The core has accesses that the Python leaves out: those of the interrupt controllers.
        case Operation::RETI: wait(step.access_count > kRetiAccesses ? reti_clocks(c) : c.RETI_before); break;
        default: throw std::logic_error("no timing for a taken " + std::string(name(op)));
    }
    static_assert(clocks::kRevisionKD.module_access == 0 && clocks::kRevisionRE.module_access == 0,
                  "each access of CXP, CXPD and RXP would need this wait");
    accesses(step);
    if (op == Operation::RET) wait(c.RET_after);
}

void Replay::trap(const Step& step) {
    wait(clocks_->decode);
    operands(step);
    wait(trap_cost(*clocks_, step.operation));
    accesses(step);
}

void Replay::registers(const Step& step) {
    const clocks::Table& c = *clocks_;
    implied(step);
    const bool some = step.facts.registers != 0;
    switch (step.operation) {
        case Operation::ENTER: wait(c.ENTER_base + (some ? c.ENTER_some : 0)); break;
        case Operation::EXIT: wait(c.EXIT_base + (some ? c.EXIT_some : 0)); break;
        case Operation::SAVE: wait(c.SAVE_base + (some ? c.SAVE_some : 0)); break;
        default: wait(c.RESTORE_base + (some ? c.RESTORE_some : 0)); break;
    }
    for (size_t k = 0; k < step.access_count; ++k) {
        const ImpliedAccess& access = step.accesses[k];
        if (access.is_write) {
            write(access.address, access.size);
            wait(c.registers_write);
        } else {
            read(access.address, access.size);
            wait(c.registers_read);
        }
    }
}

void Replay::integer(const Step& step) {
    const clocks::Table& c = *clocks_;
    const Operation op = step.operation;
    wait(c.decode);
    if (is_long(op) && !was_long_) wait(c.long_after_short);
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
            wait(step.facts.bound > 0 ? c.CHECKi_high : step.facts.bound < 0 ? c.CHECKi_low : c.CHECKi_inside);
            return;
        }
        case Operation::MOVSUi:
        case Operation::MOVUSi:
            operands(step);
            read(step.operands[0].address, step.size);
            wait(c.MOVSUi);
            write(step.operands[1].address, step.size);
            return;
        default: break;
    }
    const size_t count = step.operand_count;
    if (count == 2 && step.operands[1].in_memory() && step.operands[1].access != Access::Read &&
        step.operands[0].mode == Mode::Register && !clocks::kHasStoreClocks[static_cast<size_t>(op)]) {
        wait(c.register_to_memory);
    }
    operands(step);
    wait(integer_cost(*clocks_, step));
    store(step);
}

void Replay::bits(const Step& step) {
    const clocks::Table& c = *clocks_;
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
            wait(tests ? c.bit_test : op == Operation::IBITi ? c.bit_invert : c.bit_set);
            return;
        }
        wait(c.bit_memory);
        read(facts.address, 1);
        wait(tests ? c.bit_memory_test : op == Operation::IBITi ? c.bit_memory_invert : c.bit_memory_set);
        if (!tests) write(facts.address, 1);
        return;
    }
    const int offset = facts.offset & (base.in_memory() ? 7 : 31);
    wait(op == Operation::EXTi    ? c.EXTi_base
         : op == Operation::EXTSi ? c.EXTSi_base
         : op == Operation::INSi  ? c.INSi_base
                                  : c.INSSi_base);
    if (base.in_memory()) {
        wait(c.field_memory);
        read(facts.address, 4);
        if (extracts) wait(op == Operation::EXTi ? c.EXTi_memory : c.EXTSi_memory);
    }
    if (offset) wait(extracts ? c.extract_some + c.extract_bit * offset : c.insert_some + c.insert_bit * offset);
    if (base.in_memory() && inserts) {
        wait(op == Operation::INSi ? c.INSi_memory : c.INSSi_memory);
        write(facts.address, 4);
    } else if (extracts) {
        store(step);
    }
}

void Replay::block(const Step& step) {
    const clocks::Table& c = *clocks_;
    const bool moves = step.operation == Operation::MOVMi;
    const uint32_t n = step.size;
    wait(c.decode);
    operands(step);
    implied(step);
    wait(moves ? c.MOVMi_base : c.CMPMi_base);
    if (n == 1) wait(c.block_bytes);
    for (uint32_t k = 0; k < step.facts.elements; ++k) {
        read(step.operands[0].address + k * n, step.size);
        wait(moves ? c.MOVMi_middle : c.CMPMi_middle);
        const uint32_t second = step.operands[1].address + k * n;
        moves ? write(second, step.size) : read(second, step.size);
        wait(moves ? c.MOVMi_element : c.CMPMi_element);
    }
}

void Replay::string(const Step& step) {
    const Operation op = step.operation;
    const Facts& facts = step.facts;
    const bool translates = op == Operation::MOVST || op == Operation::CMPST || op == Operation::SKPST;
    const bool moves = op == Operation::MOVSi || op == Operation::MOVST;
    const bool compares = op == Operation::CMPSi || op == Operation::CMPST;
    const uint32_t n = translates ? 1 : step.size;
    const StringCosts costs = string_costs(*clocks_, op, facts.backward || facts.match);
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
    const clocks::Table& c = *clocks_;
    const Operation op = step.operation;
    for (size_t k = 0; k < step.operand_count; ++k) {
        const Operand& operand = step.operands[k];
        address(operand);
        if (!operand.in_memory() || operand.access == Access::Write) continue;
        read(operand.address, operand.size);
        if (op == Operation::MOVif || op == Operation::LFSR) {
            wait(c.slave_load_integer);
        } else {
            wait(c.slave_load + c.slave_load_more * (operand.size / 8));
        }
    }
    wait(float_cost(*clocks_, step));
    const Operand& last = step.operands[step.operand_count - 1u];
    if (!last.in_memory() || last.access == Access::Read) return;
    if (op == Operation::ROUNDfi || op == Operation::TRUNCfi || op == Operation::FLOORfi) {
        wait(c.slave_store_integer);
    } else if (op == Operation::SFSR) {
        wait(c.SFSR_store);
    } else {
        wait((op == Operation::MOVif ? c.MOVif_store : c.slave_store) + c.slave_store_more * (last.size / 8));
    }
    write(last.address, last.size);
}

}  // namespace ns32k::testing
