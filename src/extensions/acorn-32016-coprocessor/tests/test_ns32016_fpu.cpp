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
