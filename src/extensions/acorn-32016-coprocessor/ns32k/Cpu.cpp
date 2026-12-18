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


#include "Cpu.hpp"

#include <stdexcept>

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

}  // namespace

std::span<const RegisterInfo> registers() { return kRegisters; }

struct Cpu::State {
    State(const BoardTiming& board) : bus(board) {}

    std::array<uint32_t, std::size(kRegisters)> values{};
    Bus bus;
    std::span<const std::string_view> unmeasured;
};

Cpu::Cpu(Memory&, const BoardTiming& board, const CpuOptions&) : state_(std::make_unique<State>(board)) {}
Cpu::~Cpu() = default;

void Cpu::reset() {
    for (const Register id : {Register::PC, Register::PSR, Register::CFG, Register::FSR}) set(id, 0);
}
StepStatus Cpu::step(Clock) { throw std::logic_error("the core executes nothing yet"); }

Clock Cpu::clock() const { return state_->bus.time(); }
Clock Cpu::deferred_until() const { return 0; }
bool Cpu::mid_instruction() const { return false; }
bool Cpu::is_waiting() const { return false; }
void Cpu::set_int(bool) {}
void Cpu::signal_nmi() {}
bool Cpu::int_asserted() const { return false; }
bool Cpu::nmi_pending() const { return false; }
bool Cpu::in_nmi_handler() const { return false; }
void Cpu::record_to(Step*) {}
std::span<const std::string_view> Cpu::unmeasured_paths() const { return state_->unmeasured; }
void Cpu::clear_unmeasured_paths() {}

uint32_t Cpu::get(Register id) const { return state_->values[static_cast<size_t>(id)]; }
void Cpu::set(Register id, uint32_t value) {
    const auto index = static_cast<size_t>(id);
    state_->values[index] = value & (0xFFFFFFFFu >> (32 - kRegisters[index].width_bits));
}

}  // namespace ns32k
