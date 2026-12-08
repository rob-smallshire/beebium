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

// The opposite of the Step 1b "unserved family" test: a coprocessor of a
// completely made-up CPU family, with register and signal names no server code
// knows, is served in full -- descriptor, state, and set -- through the one
// family-agnostic debugger. Nothing here is a 6502.

#include <catch2/catch_test_macros.hpp>

#include <beebium/extension/CpuDebugTarget.hpp>
#include <beebium/service/DebuggerService.hpp>
#include "debugger.pb.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

using namespace beebium;

namespace {

// A fictional CPU: two data registers, a 24-bit instruction pointer, a stack
// pointer, and a flags register, plus two interrupt lines. None of these names
// appears anywhere in the server or the protos.
class StubCpuDebugTarget : public CpuDebugTarget {
public:
    explicit StubCpuDebugTarget(uint32_t address_bits = 16) {
        descriptor_.family = "quux-9000";
        descriptor_.address_bits = address_bits;
        descriptor_.little_endian = false;
        descriptor_.registers = {
            {"D0", 16, cpu::RegisterRole::None, {}},
            {"D1", 16, cpu::RegisterRole::None, {}},
            {"IP", 24, cpu::RegisterRole::ProgramCounter, {}},
            {"USP", 16, cpu::RegisterRole::StackPointer, {}},
            {"FLG", 8, cpu::RegisterRole::Flags, {"CARRY", "OVER", "", "HALT"}},
        };
        descriptor_.signals = {"INT", "TRAP"};
        registers_.resize(descriptor_.registers.size(), 0);
    }

    const cpu::CpuDescriptor& cpu_descriptor() const override { return descriptor_; }
    uint64_t register_value(size_t index) const override { return registers_.at(index); }
    void set_register_value(size_t index, uint64_t value) override {
        registers_.at(index) = value;
        ++sequence_;
    }
    cpu::SignalStateValue signal_state(size_t index) const override { return signals_.at(index); }

    uint64_t cycle_count() const override { return cycle_count_; }
    uint64_t sequence() const override { return sequence_; }
    bool is_paused() const override { return paused_; }
    void pause() override { paused_ = true; }
    void resume() override { paused_ = false; }
    void step_over_breakpoints_once() override {}
    void reset() override { registers_.assign(registers_.size(), 0); ++sequence_; }
    void step() override { ++cycle_count_; ++sequence_; }
    uint64_t step_instruction() override { cycle_count_ += 2; ++sequence_; return 2; }
    void prepare_for_step() override {}
    void wait_until_idle() override {}
    void with_execution_stopped(const std::function<void()>& fn) override { fn(); }

    uint8_t read(uint32_t addr) override { return peek(addr); }
    uint8_t peek(uint32_t addr) const override {
        auto it = memory_.find(addr);
        return it == memory_.end() ? 0 : it->second;
    }
    // Addresses from read_only_from_ up hold ROM: a write there is refused.
    bool write(uint32_t addr, uint8_t value) override {
        if (addr >= read_only_from_) return false;
        memory_[addr] = value;
        ++sequence_;
        return true;
    }

    std::vector<MemoryRegionDescriptor> get_memory_regions() const override {
        MemoryRegionDescriptor ram;
        ram.name = "ram";
        ram.base_address = 0;
        ram.size = descriptor_.address_bits >= 32 ? 0u : (1u << descriptor_.address_bits);
        ram.flags = RegionFlags::Readable | RegionFlags::Writable;
        return {ram};
    }
    uint8_t peek_region(std::string_view, uint32_t address) const override { return peek(address); }
    uint8_t read_region(std::string_view, uint32_t address) override { return read(address); }
    void write_region(std::string_view, uint32_t address, uint8_t value) override {
        write(address, value);
    }
    std::string_view machine_type() const override { return "quux-machine"; }

    const std::vector<BreakpointEntry>& breakpoint_entries() const override { return breakpoints_; }
    void set_breakpoint_entries(std::vector<BreakpointEntry> entries) override {
        breakpoints_ = std::move(entries);
    }
    void set_breakpoint_hit_callback(BreakpointHitCallback cb) override {
        breakpoint_hit_ = std::move(cb);
    }

    const std::vector<WatchpointEntry>& watchpoint_entries() const override { return watchpoints_; }
    void set_watchpoint_entries(std::vector<WatchpointEntry> entries) override {
        watchpoints_ = std::move(entries);
    }
    void set_watchpoint_hit_callback(WatchpointHitCallback cb) override {
        watchpoint_hit_ = std::move(cb);
    }

    // Test hooks to drive signal state directly.
    void set_signal(size_t index, cpu::SignalStateValue s) { signals_.at(index) = s; }

    // Test hook: run as the CPU would reach `ip`, reporting each breakpoint
    // there to the debugger, which judges its condition and may pause.
    void arrive_at(uint32_t ip) {
        paused_ = false;
        registers_.at(2) = ip;
        for (const auto& bp : breakpoints_) {
            if (ip >= bp.start && ip < bp.end && breakpoint_hit_) breakpoint_hit_(bp, ip);
        }
    }
    void set_register(size_t index, uint64_t value) { registers_.at(index) = value; }
    void set_read_only_from(uint32_t addr) { read_only_from_ = addr; }

private:
    cpu::CpuDescriptor descriptor_;
    std::vector<uint64_t> registers_;
    std::array<cpu::SignalStateValue, 2> signals_{};
    std::unordered_map<uint32_t, uint8_t> memory_;
    std::vector<BreakpointEntry> breakpoints_;
    std::vector<WatchpointEntry> watchpoints_;
    BreakpointHitCallback breakpoint_hit_;
    WatchpointHitCallback watchpoint_hit_;
    uint32_t read_only_from_ = 0xFFFFFFFFu;
    uint64_t cycle_count_ = 0;
    uint64_t sequence_ = 0;
    bool paused_ = true;
};

uint64_t reg_of(const CpuState& s, const std::string& name) {
    for (const auto& rv : s.registers()) {
        if (rv.name() == name) return rv.value();
    }
    FAIL("register not present: " << name);
    return 0;
}

}  // namespace

TEST_CASE("A made-up CPU family is fully described through the interface", "[debugger][coprocessor]") {
    StubCpuDebugTarget stub;
    service::DebuggerControlServiceImpl impl(stub);

    ::beebium::CpuDescriptor desc;
    REQUIRE(impl.GetCpuDescriptor(nullptr, nullptr, &desc).ok());

    CHECK(desc.family() == "quux-9000");
    CHECK(desc.address_bits() == 16);
    CHECK(desc.little_endian() == false);
    REQUIRE(desc.registers_size() == 5);
    CHECK(desc.registers(0).name() == "D0");
    CHECK(desc.registers(2).name() == "IP");
    CHECK(desc.registers(2).role() == ::beebium::PROGRAM_COUNTER);
    CHECK(desc.registers(3).role() == ::beebium::STACK_POINTER);
    CHECK(desc.registers(4).role() == ::beebium::FLAGS);
    REQUIRE(desc.registers(4).flag_names_size() == 4);
    CHECK(desc.registers(4).flag_names(0) == "CARRY");
    CHECK(desc.registers(4).flag_names(3) == "HALT");
    REQUIRE(desc.signals_size() == 2);
    CHECK(desc.signals(0) == "INT");
    CHECK(desc.signals(1) == "TRAP");
}

TEST_CASE("A made-up CPU family round-trips its state through the interface", "[debugger][coprocessor]") {
    StubCpuDebugTarget stub;
    cpu::SignalStateValue trap;
    trap.asserted = true;
    trap.in_handler = true;
    stub.set_signal(1, trap);
    service::DebuggerControlServiceImpl impl(stub);

    // Set a subset of registers by name.
    {
        CpuState req;
        auto* d1 = req.add_registers();
        d1->set_name("D1");
        d1->set_value(0xBEEF);
        auto* ip = req.add_registers();
        ip->set_name("IP");
        ip->set_value(0x123456);
        CpuState resp;
        REQUIRE(impl.SetCpuState(nullptr, &req, &resp).ok());
        CHECK(reg_of(resp, "D1") == 0xBEEF);
        CHECK(reg_of(resp, "IP") == 0x123456);
        CHECK(reg_of(resp, "D0") == 0);  // untouched
    }

    // Read the full state back and see the signals too.
    {
        CpuState resp;
        REQUIRE(impl.GetCpuState(nullptr, nullptr, &resp).ok());
        CHECK(reg_of(resp, "IP") == 0x123456);
        REQUIRE(resp.signals_size() == 2);
        CHECK(resp.signals(0).name() == "INT");
        CHECK(resp.signals(1).name() == "TRAP");
        CHECK(resp.signals(1).asserted());
        CHECK(resp.signals(1).in_handler());
    }

    // An unknown register name is rejected, naming the offender.
    {
        CpuState req;
        auto* bad = req.add_registers();
        bad->set_name("A");  // a 6502 name this CPU does not have
        bad->set_value(1);
        CpuState resp;
        auto status = impl.SetCpuState(nullptr, &req, &resp);
        CHECK_FALSE(status.ok());
        CHECK(status.error_message().find("A") != std::string::npos);
    }
}

TEST_CASE("A 24-bit CPU family is served above the 16-bit boundary", "[debugger][coprocessor]") {
    StubCpuDebugTarget stub(/*address_bits=*/24);
    service::DebuggerControlServiceImpl impl(stub);

    // The address bound follows the descriptor, not 0xFFFF.
    ::beebium::CpuDescriptor desc;
    REQUIRE(impl.GetCpuDescriptor(nullptr, nullptr, &desc).ok());
    CHECK(desc.address_bits() == 24);

    const uint32_t addr = 0x123456;  // well above 0xFFFF

    // Write then read a byte high in the 24-bit space.
    {
        WriteMemoryRequest wreq;
        wreq.set_address(addr);
        wreq.set_data(std::string(1, static_cast<char>(0x5A)));
        WriteMemoryResponse wresp;
        REQUIRE(impl.WriteMemory(nullptr, &wreq, &wresp).ok());

        ReadMemoryRequest rreq;
        rreq.set_address(addr);
        rreq.set_length(1);
        ReadMemoryResponse rresp;
        REQUIRE(impl.ReadMemory(nullptr, &rreq, &rresp).ok());
        REQUIRE(rresp.data().size() == 1);
        CHECK(static_cast<uint8_t>(rresp.data()[0]) == 0x5A);
    }

    // A breakpoint above 0xFFFF is accepted, not rejected by a 16-bit bound.
    {
        AddBreakpointRequest req;
        req.set_start_address(0x120000);
        req.set_end_address(0x120001);
        AddBreakpointResponse resp;
        REQUIRE(impl.AddBreakpoint(nullptr, &req, &resp).ok());

        Empty lreq;
        ListBreakpointsResponse lresp;
        REQUIRE(impl.ListBreakpoints(nullptr, &lreq, &lresp).ok());
        REQUIRE(lresp.breakpoints_size() == 1);
        CHECK(lresp.breakpoints(0).start_address() == 0x120000);
    }
}

namespace {

grpc::Status add_breakpoint(service::DebuggerControlServiceImpl& impl, uint32_t ip,
                            const std::string& condition) {
    AddBreakpointRequest req;
    req.set_start_address(ip);
    req.set_condition(condition);
    AddBreakpointResponse resp;
    return impl.AddBreakpoint(nullptr, &req, &resp);
}

}  // namespace

TEST_CASE("Conditions name a made-up CPU's own registers and flags", "[debugger][coprocessor][conditions]") {
    StubCpuDebugTarget stub;
    service::DebuggerControlServiceImpl impl(stub);

    REQUIRE(add_breakpoint(impl, 0x0100, "D0 == 0 && CARRY").ok());
    stub.set_register(0, 7);     // D0
    stub.set_register(4, 0x01);  // FLG: CARRY
    stub.arrive_at(0x0100);
    CHECK_FALSE(stub.is_paused());  // D0 is not 0

    stub.set_register(0, 0);
    stub.arrive_at(0x0100);
    CHECK(stub.is_paused());

    stub.set_register(4, 0x08);  // HALT, not CARRY
    stub.arrive_at(0x0100);
    CHECK_FALSE(stub.is_paused());
}

TEST_CASE("A condition on the program counter reads the CPU's own", "[debugger][coprocessor][conditions]") {
    StubCpuDebugTarget stub(/*address_bits=*/24);
    service::DebuggerControlServiceImpl impl(stub);

    REQUIRE(add_breakpoint(impl, 0x123456, "IP == 0x123456").ok());
    stub.arrive_at(0x123456);
    CHECK(stub.is_paused());
}

TEST_CASE("A condition naming a register the CPU lacks is refused, listing its own",
          "[debugger][coprocessor][conditions]") {
    StubCpuDebugTarget stub;
    service::DebuggerControlServiceImpl impl(stub);

    for (const char* name : {"PC", "A", "R0"}) {
        CAPTURE(name);
        const auto status = add_breakpoint(impl, 0x0100, std::string(name) + " == 0");
        CHECK(status.error_code() == grpc::StatusCode::INVALID_ARGUMENT);
        CHECK(status.error_message() ==
              "no variable '" + std::string(name) +
                  "' on quux-machine; available: D0, D1, IP, USP, FLG, CARRY, OVER, HALT, "
                  "cycles, hits");
    }
}

TEST_CASE("GetCpuDescriptor lists a made-up CPU's names as its conditions' built-ins",
          "[debugger][coprocessor][conditions]") {
    StubCpuDebugTarget stub;
    service::DebuggerControlServiceImpl impl(stub);

    ::beebium::CpuDescriptor desc;
    REQUIRE(impl.GetCpuDescriptor(nullptr, nullptr, &desc).ok());
    std::vector<std::string> built_ins;
    for (const auto& variable : desc.condition_variables()) {
        if (variable.scope() == ::beebium::CONDITION_VARIABLE_BUILT_IN) {
            built_ins.push_back(variable.name());
        }
    }
    CHECK(built_ins == std::vector<std::string>{"D0", "D1", "IP", "USP", "FLG", "CARRY", "OVER",
                                                "HALT", "cycles", "hits"});
}

TEST_CASE("A memory write the target does not take is refused, naming the address",
          "[debugger][coprocessor][memory]") {
    StubCpuDebugTarget stub(/*address_bits=*/24);
    stub.set_read_only_from(0x800000);
    service::DebuggerControlServiceImpl impl(stub);

    WriteMemoryRequest wreq;
    wreq.set_address(0x7FFFFE);
    wreq.set_data(std::string("\x11\x22\x33\x44", 4));
    WriteMemoryResponse wresp;
    const auto status = impl.WriteMemory(nullptr, &wreq, &wresp);
    CHECK(status.error_code() == grpc::StatusCode::FAILED_PRECONDITION);
    CHECK(status.error_message() ==
          "Memory at $800000 cannot be written by the debugger on quux-machine; 2 of 4 bytes "
          "were written.");
    CHECK_FALSE(wresp.success());
    CHECK(stub.peek(0x7FFFFE) == 0x11);  // the bytes before it landed
    CHECK(stub.peek(0x7FFFFF) == 0x22);

    wreq.set_address(0x1000);
    REQUIRE(impl.WriteMemory(nullptr, &wreq, &wresp).ok());
    CHECK(wresp.success());
}
