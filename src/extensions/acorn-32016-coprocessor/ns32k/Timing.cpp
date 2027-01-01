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


// A port of the rules of ns32k_probe/timing/chip.py, which is copyright 2026 Robert Smallshire and
// MIT-licensed (the notice is in Timings.hpp). All are MEASURED unless marked.

#include "Timing.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>

#include "Timings.hpp"

namespace ns32k {

namespace {

// SPRi and LPRi take longer for these, by the register's number (DOC: ISR, short.procreg).
constexpr uint8_t kUpsr = 0, kPsr = 13, kIntbase = 14;

// Bits after the point in the NS32081's divider: 54 fits the measurements as well, and 56 doesn't.
constexpr int kDividerFraction = 55;

Cost by_form(const clocks::Table& c, const Step& step) {
    const int clocks = c.form[static_cast<size_t>(step.operation)][static_cast<size_t>(form(step))];
    return clocks == clocks::kUnmeasured ? Cost{0, UnmeasuredPath("operation.form")} : Cost{clocks};
}

bool stores_to_memory(const Step& step) {
    if (step.operand_count == 0) return false;
    const Operand& last = step.operands[step.operand_count - 1u];
    return last.in_memory() && last.access != Access::Read;
}

// Whether any digit of a decimal addition or subtraction carries or borrows.
bool has_decimal_carry(const Step& step) {
    int carry = 0;
    for (int digit = 0; digit < 2 * step.size; ++digit) {
        const int x = static_cast<int>(step.facts.source_bits >> 4 * digit & 15);
        const int y = static_cast<int>(step.facts.dest_bits >> 4 * digit & 15);
        carry = step.operation == Operation::ADDPi ? y + x + carry > 9 : y - x - carry < 0;
        if (carry) return true;
    }
    return false;
}

int divide_clocks(const clocks::Table& c, const Step& step) {
    const int64_t dividend = step.facts.dest, divisor = step.facts.source;
    const int signs = (dividend < 0 ? 2 : 0) + (divisor < 0 ? 1 : 0);
    // INT64_MIN cannot arise: both are sign-extended from 32 bits at most.
    const bool exact = dividend % divisor == 0;
    const int kQuo[] = {c.QUOi_pp, c.QUOi_pm, c.QUOi_mp, c.QUOi_mm};
    const int kRem[] = {c.REMi_pp, c.REMi_pm, c.REMi_mp, c.REMi_mm};
    const int kDiv[][2] = {{c.DIVi_pp_inexact, c.DIVi_pp_exact}, {c.DIVi_pm_inexact, c.DIVi_pm_exact},
                                      {c.DIVi_mp_inexact, c.DIVi_mp_exact}, {c.DIVi_mm_inexact, c.DIVi_mm_exact}};
    const int kMod[][2] = {{c.MODi_pp_inexact, c.MODi_pp_exact}, {c.MODi_pm_inexact, c.MODi_pm_exact},
                                      {c.MODi_mp_inexact, c.MODi_mp_exact}, {c.MODi_mm_inexact, c.MODi_mm_exact}};
    switch (step.operation) {
        case Operation::QUOi: return kQuo[signs];
        case Operation::REMi: return kRem[signs];
        case Operation::DIVi: return kDiv[signs][exact];
        default: return kMod[signs][exact];
    }
}

double to_double(uint64_t bits, int size) {
    return size == 4 ? static_cast<double>(std::bit_cast<float>(static_cast<uint32_t>(bits)))
                     : std::bit_cast<double>(bits);
}

// The exponent that Python's frexp gives: the fraction is at least a half and less than one.
int exponent(double value) {
    int result = 0;                     // what frexp gives for an infinity is not specified
    (void)std::frexp(value, &result);
    return result;
}

double fraction(double value) {
    int ignored;
    return std::frexp(value, &ignored);
}

// How long the NS32081 takes to shift: whole bytes, then single bits.
int shift_clocks(int bits) { return bits % 8 + bits / 8; }

int add_clocks(const clocks::Table& c, double a, double b) {
    if (a == 0 || b == 0) return c.ADDf_zero;
    const int ea = exponent(a), eb = exponent(b), align = std::abs(ea - eb), high = std::max(ea, eb);
    const double result = a + b;
    if ((a < 0) == (b < 0)) {
        return c.ADDf_add + shift_clocks(align) + (exponent(result) > high ? c.ADDf_carry : 0) +
               (align ? 0 : c.ADDf_aligned);
    }
    if (result == 0) return c.ADDf_cancel;
    const int normalise = high - exponent(result);
    if (normalise == 0) return c.ADDf_subtract + shift_clocks(align);
    if (align == 0) {
        return c.ADDf_normalise + shift_clocks(normalise) + (std::fabs(b) > std::fabs(a) ? c.ADDf_reversed : 0);
    }
    return c.ADDf_both + shift_clocks(normalise == 1 ? align : normalise);
}

// Whether the NS32081's divider ends with a negative remainder, so that its quotient is one too high
// and must be corrected. This is textbook radix-2 SRT division. The remainder is kept as a sum and a
// carry, each modulo 2 to the 64th; their true total is small, so nine bits of estimate have its sign.
bool overshoots(double dividend, double divisor, int size) {
    const auto significand = [](double value) {
        return static_cast<uint64_t>(std::ldexp(fraction(std::fabs(value)), kDividerFraction + 1));
    };
    uint64_t total = significand(dividend) >> 1, carry = 0;
    const uint64_t subtrahend = significand(divisor);
    for (int step = size == 4 ? 26 : 55; step; --step) {
        total <<= 1;
        carry <<= 1;
        const uint64_t digits = (total >> kDividerFraction) + (carry >> kDividerFraction);
        const int estimate = static_cast<int>((digits & 0x1FF) ^ 0x100) - 0x100;
        const uint64_t addend = estimate >= 0 ? ~subtrahend : estimate < -1 ? subtrahend : 0;
        const uint64_t carry_in = estimate >= 0;
        const uint64_t sum = total ^ carry ^ addend;
        carry = ((total & carry) | (total & addend) | (carry & addend)) << 1 | carry_in;
        total = sum;
    }
    return static_cast<int64_t>(total + carry) < 0;
}

int float_divide_clocks(const clocks::Table& c, double dividend, double divisor, int size) {
    if (dividend == 0) return c.DIVf_zero;
    const bool below = fraction(std::fabs(dividend)) < fraction(std::fabs(divisor));
    return (size == 8 ? c.DIVf_long : 0) + (below ? c.DIVf_below : 0) +
           (overshoots(dividend, divisor, size) ? c.DIVf_correct : 0);
}

int compare_clocks(const clocks::Table& c, double a, double b) {
    if (a == 0 || b == 0) return c.CMPf_zero;
    if ((a < 0) != (b < 0)) return c.CMPf_signs;
    if (a == b) return c.CMPf_equal;
    return exponent(a) == exponent(b) ? c.CMPf_mantissa : 0;
}

int from_integer_clocks(const clocks::Table& c, int64_t value, int size) {
    const int length = size < 4 ? c.MOVif_short : 0;
    if (value == 0) return length + c.MOVif_zero;
    const int bits = std::bit_width(static_cast<uint64_t>(value < 0 ? -value : value));
    return length + shift_clocks(32 - bits) + (value < 0 ? c.MOVif_negative : 0);
}

int to_integer_clocks(const clocks::Table& c, Operation operation, double value) {
    if (value == 0) return c.integer_zero;
    int result = shift_clocks(std::max(36 - (exponent(value) - 1), 0));
    // The host rounds to nearest, ties to even, as the chip does here.
    if (operation == Operation::ROUNDfi && std::fabs(std::nearbyint(value)) > std::fabs(value)) {
        result += c.ROUNDfi_up;
    }
    if (operation == Operation::FLOORfi && value < 0) {
        result += c.FLOORfi_negative + (value != std::floor(value) ? c.FLOORfi_adjust : 0);
    }
    return result;
}

}  // namespace

Form form(const Step& step) {
    if (step.operand_count == 0) return Form::Register;
    const Operand& first = step.operands[0];
    const Operand& last = step.operands[step.operand_count - 1u];
    const bool has_source = step.operand_count > 1;
    if (last.in_memory()) {
        if (!has_source) return last.access == Access::Read ? Form::Load : Form::Memory;
        return first.in_memory() ? Form::Memory : Form::Store;
    }
    if (first.in_memory()) return Form::Load;
    return first.mode == Mode::Immediate ? Form::Immediate : Form::Register;
}

bool is_shift(Operation operation) {
    return operation == Operation::ASHi || operation == Operation::LSHi || operation == Operation::ROTi;
}

bool is_divide(Operation operation) {
    return operation == Operation::QUOi || operation == Operation::REMi || operation == Operation::DIVi ||
           operation == Operation::MODi;
}

bool is_long(Operation operation) {
    return is_shift(operation) || is_divide(operation) || operation == Operation::MULi ||
           operation == Operation::MEIi || operation == Operation::DEIi || operation == Operation::FFSi;
}

Cost integer_cost(const clocks::Table& c, const Step& step) {
    const Facts& facts = step.facts;
    const bool stores = stores_to_memory(step);
    int total = 0;
    if ((is_shift(step.operation) || is_divide(step.operation) || step.operation == Operation::MULi) &&
        step.operands[0].in_memory()) {
        total += c.long_memory_source;
    }
    if (is_shift(step.operation)) {
        total += stores ? c.shift_memory : c.shift_base;
        if (facts.count) {
            total += c.shift_some + c.shift_bit * std::abs(facts.count) + (facts.count < 0 ? c.shift_right : 0);
        }
        return {total};
    }
    if (is_divide(step.operation)) {
        return {total + divide_clocks(c, step) + c.multiply_byte * step.size + (stores ? c.divide_memory : 0)};
    }
    switch (step.operation) {
        case Operation::FFSi:
            total += facts.position < 0 ? c.FFSi_none : c.FFSi_found + c.FFSi_bit * (facts.position - facts.start);
            return {total + (facts.start ? c.FFSi_start + c.shift_bit * facts.start : 0)};
        case Operation::ADDPi:
        case Operation::SUBPi:
            return {(has_decimal_carry(step) ? c.decimal_carry : c.decimal) + (stores ? c.decimal_memory : 0)};
        default: break;
    }
    Cost cost = by_form(c, step);
    cost.clocks += total;
    switch (step.operation) {
        case Operation::MULi:
        case Operation::MEIi:
        case Operation::DEIi: cost.clocks += c.multiply_byte * step.size; break;
        case Operation::ABSi: cost.clocks += facts.source < 0 ? c.ABSi_negative : 0; break;
        case Operation::Scondi: cost.clocks += facts.condition && !stores ? c.Scondi_true : 0; break;
        case Operation::SPRi:
            cost.clocks += facts.processor_register == kPsr       ? c.SPRi_PSR
                           : facts.processor_register == kUpsr    ? c.SPRi_UPSR
                           : facts.processor_register == kIntbase ? c.SPRi_INTBASE
                                                                  : 0;
            break;
        case Operation::LPRi:
            cost.clocks += facts.processor_register == kPsr       ? c.LPRi_PSR
                           : facts.processor_register == kUpsr    ? c.LPRi_UPSR
                           : facts.processor_register == kIntbase ? c.LPRi_INTBASE
                                                                  : 0;
            break;
        case Operation::BICPSRi:
        case Operation::BISPSRi:
            cost.clocks += step.size == 1 ? c.BICPSRi_1 : c.BICPSRi_2;
            // UNKNOWN: a double word was never timed. Taken as a word.
            if (step.size == 4) cost.unmeasured = UnmeasuredPath("BICPSRi.4");
            break;
        default: break;
    }
    return cost;
}

Cost float_cost(const clocks::Table& c, const Step& step) {
    const int size = step.float_size;
    const double source = size ? to_double(step.facts.source_bits, size) : 0;
    const double dest = size ? to_double(step.facts.dest_bits, size) : 0;
    switch (step.operation) {
        case Operation::ADDf: return {c.ADDf_base + add_clocks(c, dest, source)};
        case Operation::SUBf: return {c.SUBf_base + add_clocks(c, dest, -source)};
        case Operation::MULf:
            return {c.MULf_base + (source == 0 || dest == 0 ? c.MULf_zero : size == 8 ? c.MULf_long : 0)};
        case Operation::DIVf: return {c.DIVf_base + float_divide_clocks(c, dest, source, size)};
        case Operation::CMPf: return {c.CMPf_base + compare_clocks(c, source, dest)};
        case Operation::MOVif: return {c.MOVif_base + from_integer_clocks(c, step.facts.source, step.size)};
        case Operation::ROUNDfi:
        case Operation::TRUNCfi:
        case Operation::FLOORfi: {
            // Each has a base of its own: the same on the Rev. D, but not on the Rev. E.
            const int base = step.operation == Operation::ROUNDfi   ? c.ROUNDfi_base
                             : step.operation == Operation::TRUNCfi ? c.TRUNCfi_base
                                                                    : c.FLOORfi_base;
            return {base + (step.size < 4 ? c.integer_short : 0) + to_integer_clocks(c, step.operation, source)};
        }
        case Operation::MOVf: return {c.MOVf};
        case Operation::NEGf: return {c.NEGf};
        case Operation::ABSf: return {c.ABSf};
        case Operation::MOVLF: return {c.MOVLF};
        case Operation::MOVFL: return {c.MOVFL};
        case Operation::LFSR: return {c.LFSR};
        case Operation::SFSR: return {c.SFSR};
        default: return {0, UnmeasuredPath("float.operation")};
    }
}

Cost trap_cost(const clocks::Table& c, Operation operation) {
    switch (operation) {
        case Operation::SVC: return {c.SVC_trap};
        case Operation::BPT: return {c.BPT_trap};
        case Operation::FLAG: return {c.FLAG_trap};
        case Operation::Undefined: return {c.UND_trap};
        case Operation::QUOi: return {c.QUOi_trap};
        case Operation::DEIi: return {c.DEIi_trap};
        // UNKNOWN: these divides by zero were never timed. Taken as QUOi's.
        case Operation::REMi:
        case Operation::DIVi:
        case Operation::MODi: return {c.QUOi_trap, UnmeasuredPath("divide.trap")};
        default: return {c.UND_trap, UnmeasuredPath("trap")};
    }
}

StringCosts string_costs(const clocks::Table& c, Operation operation, bool has_options) {
    // UNKNOWN: where a string that ends early was never timed, the cost of going on stands in.
    switch (operation) {
        case Operation::MOVSi:
            if (has_options) {
                return {c.MOVSi_options_base, c.MOVSi_options_element, c.MOVSi_options_next,
                        {c.MOVSi_options_next, UnmeasuredPath("MOVSi.options.stopped")}, c.MOVSi_zero};
            }
            return {c.MOVSi_base, c.MOVSi_element, c.MOVSi_next, {c.MOVSi_next, UnmeasuredPath("MOVSi.stopped")},
                    c.MOVSi_zero};
        case Operation::MOVST:
            return {c.MOVST_base, c.MOVST_element, c.MOVST_next, {c.MOVST_next, UnmeasuredPath("MOVST.stopped")},
                    c.MOVSi_zero};
        case Operation::CMPSi:
            return {c.CMPSi_base, c.CMPSi_element, c.CMPSi_next, {c.CMPSi_stopped}, c.CMPSi_zero};
        case Operation::CMPST:
            return {c.CMPST_base, c.CMPST_element, c.CMPST_next, {c.CMPST_next, UnmeasuredPath("CMPST.stopped")},
                    c.CMPSi_zero};
        case Operation::SKPSi:
            return {c.SKPSi_base, c.SKPSi_element, c.SKPSi_next, {c.SKPSi_stopped}, c.SKPSi_zero};
        default:
            return {c.SKPST_base, c.SKPST_element, c.SKPST_next, {c.SKPST_next, UnmeasuredPath("SKPST.stopped")},
                    c.SKPSi_zero};
    }
}

}  // namespace ns32k
