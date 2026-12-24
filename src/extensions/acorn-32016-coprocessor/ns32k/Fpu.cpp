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

#include "Fpu.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

// SoftFloat's float32_t and its like are structs. arm64_neon.h, which MSVC's standard headers include
// on ARM64, has typedefs of the same names for float and double, and Clang's arm_neon.h has the 16-bit
// ones too. SoftFloat's get other names here. They are renamed around this include alone, as a
// definition for the whole file would rename both. The library itself is C, whose linkage has no type
// names in it, so it keeps its own.
#define float16_t softfloat_float16_t
#define bfloat16_t softfloat_bfloat16_t
#define float32_t softfloat_float32_t
#define float64_t softfloat_float64_t
extern "C" {
#include "softfloat.h"
}
#undef float16_t
#undef bfloat16_t
#undef float32_t
#undef float64_t

namespace ns32k {

namespace {

namespace fsr {
constexpr uint32_t TT = 7, UEN = 1u << 3, UF = 1u << 4, IEN = 1u << 5, IF = 1u << 6;
constexpr int kRounding = 7;        // RM's lowest bit
}  // namespace fsr

// By RM (DOC: ISR 2-13).
constexpr uint_fast8_t kRoundingModes[] = {softfloat_round_near_even, softfloat_round_minMag, softfloat_round_max,
                                           softfloat_round_min};

constexpr uint64_t sign_bit(int size) { return uint64_t{1} << (8 * size - 1); }
constexpr uint64_t fraction_mask(int size) { return size == 4 ? 0x7FFFFF : 0xFFFFFFFFFFFFF; }
constexpr uint64_t exponent_mask(int size) { return size == 4 ? 0x7F800000 : 0x7FF0000000000000; }
constexpr bool is_zero(uint64_t bits, int size) { return (bits & (sign_bit(size) - 1)) == 0; }

softfloat_float32_t single(uint64_t bits) { return {static_cast<uint32_t>(bits)}; }
softfloat_float64_t to_long(uint64_t bits, int size) {
    return size == 4 ? f32_to_f64(single(bits)) : softfloat_float64_t{bits};
}

uint64_t arithmetic(Operation operation, uint64_t dest, uint64_t source, int size) {
    if (size == 4) {
        const softfloat_float32_t a = single(dest), b = single(source);
        switch (operation) {
            case Operation::ADDf: return f32_add(a, b).v;
            case Operation::SUBf: return f32_sub(a, b).v;
            case Operation::MULf: return f32_mul(a, b).v;
            default: return f32_div(a, b).v;
        }
    }
    const softfloat_float64_t a{dest}, b{source};
    switch (operation) {
        case Operation::ADDf: return f64_add(a, b).v;
        case Operation::SUBf: return f64_sub(a, b).v;
        case Operation::MULf: return f64_mul(a, b).v;
        default: return f64_div(a, b).v;
    }
}

// The instructions that give an integer have a rule of their own for rounding, whatever RM says.
FloatException to_integer(const FloatInstruction& in, const CpuOptions& options, uint64_t& value) {
    const auto mode = static_cast<uint_fast8_t>(in.operation == Operation::ROUNDfi   ? softfloat_round_near_even
                                                : in.operation == Operation::TRUNCfi ? softfloat_round_minMag
                                                                                     : softfloat_round_min);
    const int64_t result = f64_to_i64(to_long(in.source, in.source_size), mode, true);
    const int64_t limit = int64_t{1} << (8 * in.dest_size - 1);
    if ((softfloat_exceptionFlags & softfloat_flag_invalid) || result < -limit || result >= limit) {
        return FloatException::Overflow;
    }
    value = static_cast<uint64_t>(result) & (2 * static_cast<uint64_t>(limit) - 1);
    if (softfloat_exceptionFlags & softfloat_flag_inexact) {
        // A fault of the Rev. D. MEASURED: TRUNC of -0.75 and -2.75, and ROUND and FLOOR of -1.75, are not
        // reported as inexact, in any rounding mode, and TRUNC of -1.75 and all the positive numbers tried are
        // (PROBE8 trunc and round). INFERRED: what is missed is each negative number that ends in exactly .75
        // and has an even result.
        const double number = std::bit_cast<double>(to_long(in.source, in.source_size).v);
        const bool is_missed = options.fpu_missed_inexact && std::fmod(number, 1.0) == -0.75 && !(result & 1);
        if (!is_missed) return FloatException::Inexact;
        softfloat_exceptionFlags = 0;       // run_float looks at it again
        return FloatException::None;
    }
    // MEASURED: a fault of the Rev. D. 1, 3, 5, 7, 101, -1, -2, -3 and -100 are reported as inexact, and 0,
    // 2, 4 and 100 are not (PROBE4). INFERRED: that all odd numbers and all negative ones are.
    if (options.fpu_false_inexact && (result < 0 || result & 1)) return FloatException::Inexact;
    return FloatException::None;
}

}  // namespace

bool is_reserved_operand(uint64_t bits, int size) {
    const uint64_t exponent = bits & exponent_mask(size);
    return exponent == exponent_mask(size) || (exponent == 0 && (bits & fraction_mask(size)) != 0);
}

FloatResult run_float(const FloatInstruction& in, uint32_t fsr, const CpuOptions& options) {
    FloatResult result;
    auto exception = FloatException::None;
    const bool reads_float = in.operation != Operation::MOVif && in.operation != Operation::MOVf;
    const bool reads_dest = in.operation == Operation::ADDf || in.operation == Operation::SUBf ||
                            in.operation == Operation::MULf || in.operation == Operation::DIVf ||
                            in.operation == Operation::CMPf;

    softfloat_roundingMode = kRoundingModes[fsr >> fsr::kRounding & 3];
    // UNKNOWN: whether the chip judges a result too small before it rounds or after.
    softfloat_detectTininess = softfloat_tininess_afterRounding;
    softfloat_exceptionFlags = 0;
    bool may_underflow = false;

    const uint64_t exponent = in.source & exponent_mask(in.source_size);
    if (options.fpu_movlf_checks_exponent_only && in.operation == Operation::MOVLF &&
        (exponent == 0 || exponent == exponent_mask(in.source_size))) {
        // MEASURED: a fault of the Rev. D. A zero or a denormal becomes a zero of the same sign and is an
        // underflow, and a NaN or an infinity is an overflow (PROBE4 and PROBE8 movlf).
        exception = exponent ? FloatException::Overflow : FloatException::Underflow;
        result.value = in.source >> 32 & sign_bit(in.dest_size);
    } else if ((reads_float && is_reserved_operand(in.source, in.source_size)) ||
               (reads_dest && is_reserved_operand(in.dest, in.dest_size))) {
        exception = FloatException::InvalidOperation;
    } else {
        switch (in.operation) {
            case Operation::MOVf: result.value = in.source; break;
            case Operation::NEGf: result.value = in.source ^ sign_bit(in.source_size); break;
            case Operation::ABSf: result.value = in.source & ~sign_bit(in.source_size); break;
            case Operation::DIVf:
                if (is_zero(in.source, in.source_size)) {
                    exception = is_zero(in.dest, in.dest_size) ? FloatException::InvalidOperation
                                                               : FloatException::DivideByZero;
                    break;
                }
                [[fallthrough]];
            case Operation::ADDf:
            case Operation::SUBf:
            case Operation::MULf:
                result.value = arithmetic(in.operation, in.dest, in.source, in.dest_size);
                may_underflow = true;
                break;
            case Operation::MOVLF:
                result.value = f64_to_f32({in.source}).v;
                may_underflow = true;
                break;
            case Operation::MOVFL: result.value = f32_to_f64(single(in.source)).v; break;
            case Operation::MOVif: {
                const auto value = static_cast<int32_t>(static_cast<uint32_t>(in.source));
                result.value = in.dest_size == 4 ? i32_to_f32(value).v : i32_to_f64(value).v;
                break;
            }
            case Operation::CMPf: {
                const softfloat_float64_t a = to_long(in.source, in.source_size), b = to_long(in.dest, in.dest_size);
                result.order = f64_eq(a, b) ? 0 : f64_lt(a, b) ? -1 : 1;
                break;
            }
            default: exception = to_integer(in, options, result.value); break;
        }
        const uint_fast8_t flags = softfloat_exceptionFlags;
        if (exception == FloatException::None) {
            if (flags & softfloat_flag_overflow) {
                exception = FloatException::Overflow;
            } else if (may_underflow && ((flags & softfloat_flag_underflow) ||
                                         is_reserved_operand(result.value, in.dest_size))) {
                // The second is an exact denormal, which IEEE 754 does not call an underflow. The chip has no
                // way to store one. The result is +0 (DOC: ISR 3-14).
                exception = FloatException::Underflow;
                result.value = 0;
            } else if (flags & softfloat_flag_inexact) {
                exception = FloatException::Inexact;
            }
        }
    }

    // Underflow does not count as inexact too (MEASURED: PROBE4, 2 to the -140 by MOVLF), nor does overflow.
    const bool underflows = exception == FloatException::Underflow, inexact = exception == FloatException::Inexact;
    fsr = (fsr & ~fsr::TT) | static_cast<uint32_t>(exception);
    if (underflows) fsr |= fsr::UF;
    if (inexact) fsr |= fsr::IF;
    result.fsr = fsr;
    result.traps = underflows ? (fsr & fsr::UEN) != 0 : inexact ? (fsr & fsr::IEN) != 0 : exception != FloatException::None;
    return result;
}

}  // namespace ns32k
