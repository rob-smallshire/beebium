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

// The NS32081's arithmetic by itself, against the host's, which is IEEE 754 and rounds to nearest.

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

#include "Fpu.hpp"

using namespace ns32k;

namespace {

template <typename Float, typename Bits>
void compare_with_host() {
    constexpr uint8_t size = sizeof(Float);
    constexpr int kFraction = size == 4 ? 23 : 52, kExponents = size == 4 ? 255 : 2047;
    std::mt19937_64 random(32081);
    int underflows = 0, overflows = 0;
    for (int k = 0; k < 200000; ++k) {
        // The exponents are sometimes close, so that sums cancel, and sometimes anything.
        const bool is_wild = k % 4 == 0;
        const auto number = [&] {
            const uint64_t exponent = is_wild ? 1 + random() % (kExponents - 1) : kExponents / 2 + random() % 8;
            const uint64_t fraction = random() & ((uint64_t{1} << kFraction) - 1) & (k % 3 ? ~uint64_t{0} : ~uint64_t{0} << 18);
            return static_cast<Bits>(random() << (8 * size - 1) | exponent << kFraction | fraction);
        };
        const Bits source = number(), dest = number();
        const Float a = std::bit_cast<Float>(dest), b = std::bit_cast<Float>(source);
        const auto check = [&](Operation operation, Float wanted) {
            const FloatResult result = run_float({operation, size, size, source, dest}, 0, {});
            INFO(name(operation) << " " << a << " and " << b);
            if (std::isinf(wanted)) {
                ++overflows;
                REQUIRE(result.traps);
                REQUIRE(result.fsr == 2);
            } else if (std::fabs(wanted) < std::numeric_limits<Float>::min() && wanted != 0) {
                ++underflows;
                REQUIRE(result.value == 0);
                REQUIRE(result.fsr == 0x11);
            } else if (wanted != 0) {
                REQUIRE(result.value == std::bit_cast<Bits>(wanted));
                REQUIRE((result.fsr == 0 || result.fsr == 0x46));
            }
        };
        check(Operation::ADDf, a + b);
        check(Operation::SUBf, a - b);
        check(Operation::MULf, a * b);
        check(Operation::DIVf, a / b);
        const int order = b == a ? 0 : b < a ? -1 : 1;
        REQUIRE(run_float({Operation::CMPf, size, size, source, dest}, 0, {}).order == order);
    }
    CHECK(underflows > 100);
    CHECK(overflows > 100);
}

}  // namespace

TEST_CASE("ns32016_fpu: single precision is the host's", "[fpu]") { compare_with_host<float, uint32_t>(); }
TEST_CASE("ns32016_fpu: double precision is the host's", "[fpu]") { compare_with_host<double, uint64_t>(); }

TEST_CASE("ns32016_fpu: the faults of the Rev. D are options", "[fpu]") {
    CpuOptions repaired;
    repaired.fpu_movlf_checks_exponent_only = repaired.fpu_false_inexact = false;
    CHECK(run_float({Operation::MOVLF, 8, 4, 0, 0}, 0, {}).fsr == 0x11);
    CHECK(run_float({Operation::MOVLF, 8, 4, 0, 0}, 0, repaired).fsr == 0);
    for (const uint64_t reserved : {uint64_t{0x7FF8000000000000}, uint64_t{0xFFF0000000000000}, uint64_t{1}}) {
        CHECK(run_float({Operation::MOVLF, 8, 4, reserved, 0}, 0, repaired).fsr == 5);
    }
    CHECK(run_float({Operation::TRUNCfi, 4, 4, 0x40400000, 0}, 0, {}).fsr == 0x46);
    CHECK(run_float({Operation::TRUNCfi, 4, 4, 0x40400000, 0}, 0, repaired).fsr == 0);
}

// PROBE8's trunc and round groups: which conversions of fractions the Rev. D does not report as inexact. It is
// the same in every rounding mode. The probe did not try every value with every operation; those are left out.
TEST_CASE("ns32016_fpu: some negative fractions are converted without a report", "[fpu]") {
    struct Row {
        Operation operation;
        std::vector<double> reported, missed;
    };
    const std::vector<Row> rows = {
        {Operation::TRUNCfi,
         {0.25, 0.5, 0.75, 0.875, 1.25, 1.5, 1.75, 1.875, 2.25, 2.5, 2.75, 2.875, -0.25, -0.5, -0.875, -1.25, -1.5,
          -1.75, -1.875, -2.25, -2.5, -2.875},
         {-0.75, -2.75}},
        {Operation::ROUNDfi, {0.25, 0.5, 0.75, 1.25, 1.5, 1.75, 2.5, -0.25, -0.5, -0.75, -1.25, -1.5, -2.5}, {-1.75}},
        {Operation::FLOORfi, {0.25, 0.5, 0.75, 1.25, 1.5, 1.75, 2.5, -0.25, -0.5, -0.75, -1.25, -1.5, -2.5}, {-1.75}},
    };
    constexpr uint32_t kIen = 0x20;
    CpuOptions repaired;
    repaired.fpu_missed_inexact = false;
    for (const Row& row : rows) {
        for (const uint32_t mode : {0x000u, 0x080u, 0x100u, 0x180u}) {
            const auto check = [&](double value, bool is_reported) {
                INFO(name(row.operation) << " of " << value << ", RM " << (mode >> 7));
                const auto as_single = std::bit_cast<uint32_t>(static_cast<float>(value));
                for (const FloatInstruction& in : {FloatInstruction{row.operation, 4, 4, as_single, 0},
                                                   FloatInstruction{row.operation, 8, 4, std::bit_cast<uint64_t>(value), 0}}) {
                    CHECK(run_float(in, mode, {}).fsr == (is_reported ? mode | 0x46 : mode));
                    CHECK(run_float(in, mode | kIen, {}).traps == is_reported);
                    CHECK(run_float(in, mode, repaired).fsr == (mode | 0x46));
                }
            };
            for (const double value : row.reported) check(value, true);
            for (const double value : row.missed) check(value, false);
        }
    }
}
