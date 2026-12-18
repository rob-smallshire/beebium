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

// The check that a CpuDebugTarget keeps the contract stated above sequence() in CpuDebugTarget.hpp.
// One copy for every processor family: the host and the 6502 in test_coprocessor_debug_target.cpp,
// and each coprocessor plugin in its own suite.

#pragma once

#include <catch2/catch_test_macros.hpp>

#include <beebium/extension/CpuDebugTarget.hpp>

#include <cstdint>
#include <string_view>

// Does to the target each thing that sequence() must count, with no instruction run between them.
// `ram_region` names the region that holds address 0x0400. Leaves the target paused.
inline void check_sequence_contract(beebium::CpuDebugTarget& target, std::string_view ram_region) {
    const auto rises = [&](const char* what, auto&& action) {
        const uint64_t before = target.sequence();
        action();
        INFO(what);
        CHECK(target.sequence() > before);
    };
    rises("pause", [&] { target.pause(); });
    rises("pause again", [&] { target.pause(); });
    rises("resume", [&] { target.resume(); });
    target.pause();
    rises("reset", [&] { target.reset(); });
    rises("step_instruction", [&] { target.step_instruction(); });
    rises("set_register_value", [&] { target.set_register_value(0, 0x42); });

    // A board with a boot latch reads its ROM at the low addresses after a reset, and may refuse a
    // write there, until its first instructions clear the latch. Step it until RAM reads back there.
    constexpr int kMostBootSteps = 1000;
    const auto ram_answers = [&] { return target.write(0x0400, 0xA5) && target.peek(0x0400) == 0xA5; };
    for (int i = 0; i < kMostBootSteps && !ram_answers(); ++i) target.step_instruction();
    REQUIRE(ram_answers());

    rises("write", [&] { target.write(0x0400, 0x12); });
    rises("write_with_pc", [&] { target.write_with_pc(0x0400, 0x34, 0x1000); });
    rises("write_region", [&] { target.write_region(ram_region, 0x0400, 0x56); });
    CHECK(target.peek(0x0400) == 0x56);
    rises("step", [&] { target.step(); });
}
