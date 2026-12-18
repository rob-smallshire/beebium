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


// Decoding, by the formats of the NS32000 Guide's encoding pages (DOC: ISR 4, Appendix A). What the
// manuals leave undefined does what the NS32016 Rev. K did (MEASURED: ns32k-probe's PROBE and PROBE6;
// the Guide's emulation/open-behaviour.md lists it), or else traps.

#include "Decoder.hpp"

namespace ns32k {

namespace {

using enum Operation;

// The length of a general operand.
enum class Length : uint8_t { I, TwiceI, F, One, Two, Four, Eight, Single, Double, None };

struct OperandShape {
    Access access;
    Length length;
};

struct Shape {
    uint8_t count = 0;
    std::array<OperandShape, 2> operands{};
    uint8_t constants = 0;          // implied bytes, then
    uint8_t displacements = 0;      // implied displacements
};

constexpr Shape shape(Operation operation) {
    constexpr auto Read = Access::Read;
    constexpr auto Write = Access::Write;
    constexpr auto Modify = Access::ReadModifyWrite;
    constexpr auto Address = Access::Address;
    constexpr auto Place = Access::RegisterOrAddress;
    constexpr auto I = Length::I;
    switch (operation) {
        case Bcond: case BR: case BSR: case RET: case CXP: case RXP: case RETT: return {0, {}, 0, 1};
        case SAVE: case RESTORE: case EXIT: return {0, {}, 1, 0};
        case ENTER: return {0, {}, 1, 1};
        case ADDQi: return {1, {{{Modify, I}}}};
        case ACBi: return {1, {{{Modify, I}}}, 0, 1};
        case CMPQi: case LPRi: case BICPSRi: case BISPSRi: case ADJSPi: case CASEi:
            return {1, {{{Read, I}}}};
        case SPRi: case Scondi: case MOVQi: return {1, {{{Write, I}}}};
        case CXPD: case JUMP: case JSR: case RDVAL: case WRVAL: return {1, {{{Address, Length::Four}}}};
        case LFSR: case LMR: return {1, {{{Read, Length::Four}}}};
        case SFSR: case SMR: return {1, {{{Write, Length::Four}}}};
        case ADDi: case ADDCi: case SUBi: case SUBCi: case ANDi: case ORi: case XORi: case BICi:
        case ADDPi: case SUBPi: case MULi: case QUOi: case REMi: case DIVi: case MODi:
            return {2, {{{Read, I}, {Modify, I}}}};
        case MOVi: case NEGi: case NOTi: case ABSi: case COMi: return {2, {{{Read, I}, {Write, I}}}};
        case CMPi: case INDEXi: return {2, {{{Read, I}, {Read, I}}}};
        // MEASURED: the length of ADDR may be B or W, and cuts the address.
        case ADDR: return {2, {{{Address, I}, {Write, I}}}};
        case TBITi: case SBITi: case SBITIi: case CBITi: case CBITIi: case IBITi:
            return {2, {{{Read, I}, {Place, I}}}};
        case ASHi: case LSHi: case ROTi: return {2, {{{Read, Length::One}, {Modify, I}}}};
        case MOVMi: case CMPMi: return {2, {{{Address, I}, {Address, I}}}, 0, 1};
        case MOVSUi: case MOVUSi: return {2, {{{Address, I}, {Address, I}}}};
        case INSSi: return {2, {{{Read, I}, {Place, I}}}, 1, 0};
        case EXTSi: return {2, {{{Place, I}, {Write, I}}}, 1, 0};
        case INSi: return {2, {{{Read, I}, {Place, I}}}, 0, 1};
        case EXTi: return {2, {{{Place, I}, {Write, I}}}, 0, 1};
        case MOVXBW: case MOVZBW: return {2, {{{Read, Length::One}, {Write, Length::Two}}}};
        case MOVXiD: case MOVZiD: return {2, {{{Read, I}, {Write, Length::Four}}}};
        case MEIi: case DEIi: return {2, {{{Read, I}, {Modify, Length::TwiceI}}}};
        case CVTP: return {2, {{{Address, Length::Four}, {Write, Length::Four}}}};
        case CHECKi: return {2, {{{Address, I}, {Read, I}}}};
        case FFSi: return {2, {{{Read, I}, {Modify, Length::One}}}};
        case MOVif: return {2, {{{Read, I}, {Write, Length::F}}}};
        case MOVLF: return {2, {{{Read, Length::Double}, {Write, Length::Single}}}};
        case MOVFL: return {2, {{{Read, Length::Single}, {Write, Length::Double}}}};
        case ROUNDfi: case TRUNCfi: case FLOORfi: return {2, {{{Read, Length::F}, {Write, I}}}};
        case ADDf: case SUBf: case MULf: case DIVf:
            return {2, {{{Read, Length::F}, {Modify, Length::F}}}};
        case MOVf: case NEGf: case ABSf: return {2, {{{Read, Length::F}, {Write, Length::F}}}};
        case CMPf: return {2, {{{Read, Length::F}, {Read, Length::F}}}};
        default: return {};
    }
}

constexpr Operation kFormat1[16] = {BSR, RET, CXP, RXP, RETT, RETI, SAVE, RESTORE,
                                    ENTER, EXIT, NOP, WAIT, DIA, FLAG, SVC, BPT};
constexpr Operation kFormat2[7] = {ADDQi, CMPQi, SPRi, Scondi, ACBi, MOVQi, LPRi};
constexpr Operation kFormat3[8] = {CXPD, BICPSRi, JUMP, BISPSRi, Undefined, ADJSPi, JSR, CASEi};
// The gaps are other formats.
constexpr Operation kFormat4[16] = {ADDi, CMPi, BICi, Undefined, ADDCi, MOVi, ORi, Undefined,
                                    SUBi, ADDR, ANDi, Undefined, SUBCi, TBITi, XORi, Undefined};
constexpr Operation kFormat6[16] = {ROTi, ASHi, CBITi, CBITIi, Undefined, LSHi, SBITi, SBITIi,
                                    NEGi, NOTi, Undefined, SUBPi, ABSi, COMi, IBITi, ADDPi};
constexpr Operation kFormat7[16] = {MOVMi, CMPMi, INSSi, EXTSi, MOVXBW, MOVZBW, MOVZiD, MOVXiD,
                                    MULi, MEIi, Undefined, DEIi, QUOi, REMi, MODi, DIVi};
constexpr Operation kFormat9[8] = {MOVif, LFSR, MOVLF, MOVFL, ROUNDfi, TRUNCfi, SFSR, FLOORfi};
constexpr Operation kFormat11[16] = {ADDf, MOVf, CMPf, Undefined, SUBf, NEGf, Undefined, Undefined,
                                     DIVf, Undefined, Undefined, Undefined, MULf, ABSf, Undefined, Undefined};
constexpr Operation kFormat14[4] = {RDVAL, WRVAL, LMR, SMR};

constexpr uint32_t bits(uint32_t word, int lsb, int width) { return word >> lsb & ((1u << width) - 1); }

// A code of i to bytes. The code 10 is undefined, but works as a double word in format 6
// (MEASURED: PROBE6, for ASHi).
constexpr uint8_t kSizes[4] = {1, 2, 4, 4};

class Reader {
public:
    explicit Reader(std::span<const uint8_t, kMaxInstructionBytes> bytes) : bytes_(bytes) {}

    uint8_t byte() { return at_ < bytes_.size() ? bytes_[at_++] : uint8_t{0}; }
    uint8_t position() const { return static_cast<uint8_t>(at_); }

    // High byte first, unlike everything else (DOC: ISR 4-12).
    uint64_t constant(int size) {
        uint64_t value = 0;
        while (size--) value = value << 8 | byte();
        return value;
    }

    // 7, 14 or 30 bits, by the first byte. One that starts E0 is nothing special (MEASURED).
    int32_t displacement(uint8_t& size) {
        const uint8_t first = bytes_[at_ < bytes_.size() ? at_ : 0];
        size = first < 0x80 ? 1 : first < 0xC0 ? 2 : 4;
        const int width = size == 1 ? 7 : size == 2 ? 14 : 30;
        const auto value = static_cast<uint32_t>(constant(size));
        return static_cast<int32_t>(value << (32 - width)) >> (32 - width);
    }

private:
    std::span<const uint8_t, kMaxInstructionBytes> bytes_;
    size_t at_ = 0;
};

struct Basic {
    Operation operation = Undefined;
    bool refused_by_fpu = false;
    uint8_t length = 1;
    uint8_t i = 3;                          // the code; a double word if there is no such field
    uint8_t float_size = 0;
    uint8_t field = 0;
    std::array<uint8_t, 2> modes{};
};

Basic decode_basic(uint32_t word) {
    Basic basic;
    const uint32_t first = word & 0xFF;
    const auto two_operands = [&] {
        basic.length = 3;
        basic.modes = {static_cast<uint8_t>(bits(word, 19, 5)), static_cast<uint8_t>(bits(word, 14, 5))};
    };
    const uint32_t op = bits(word, 10, 4);          // where formats 5 to 14 have it
    const uint32_t i = bits(word, 8, 2);

    if ((first & 0b1111) == 0b1010) {               // format 0
        basic.field = static_cast<uint8_t>(first >> 4);
        basic.operation = basic.field == 0b1110 ? BR : Bcond;
        return basic;
    }
    if ((first & 0b1111) == 0b0010) {               // format 1
        basic.operation = kFormat1[first >> 4];
        return basic;
    }
    if ((first & 0b11) != 0b10) {
        basic.i = static_cast<uint8_t>(first & 0b11);
        basic.length = 2;
        if ((first & 0b1100) != 0b1100) {           // format 4
            basic.operation = kFormat4[bits(word, 2, 4)];
            basic.modes = {static_cast<uint8_t>(bits(word, 11, 5)), static_cast<uint8_t>(bits(word, 6, 5))};
            return basic;
        }
        basic.modes[0] = static_cast<uint8_t>(bits(word, 11, 5));
        if (bits(word, 4, 3) != 0b111) {            // format 2
            basic.operation = kFormat2[bits(word, 4, 3)];
            basic.field = static_cast<uint8_t>(bits(word, 7, 4));
            return basic;
        }
        if (bits(word, 7, 1) == 0) {                // format 3
            basic.operation = kFormat3[bits(word, 8, 3)];
            const bool has_no_length =
                basic.operation == CXPD || basic.operation == JUMP || basic.operation == JSR;
            // UNKNOWN: these with another length were never tried.
            if (has_no_length && basic.i != 3) basic.operation = Undefined;
        }
        return basic;
    }
    if ((first & 0b111111) == 0b101110) {           // format 8
        two_operands();
        basic.i = static_cast<uint8_t>(i);
        basic.field = static_cast<uint8_t>(bits(word, 11, 3));
        switch (bits(word, 10, 1) << 2 | bits(word, 6, 2)) {
            case 0b000: basic.operation = EXTi; break;
            case 0b001: basic.operation = i == 3 ? CVTP : Undefined; break;
            case 0b010: basic.operation = INSi; break;
            case 0b011: basic.operation = CHECKi; break;
            case 0b100: basic.operation = INDEXi; break;
            case 0b101: basic.operation = basic.field == 0 ? FFSi : Undefined; break;
            case 0b110:
                basic.operation = basic.field == 1 ? MOVSUi : basic.field == 3 ? MOVUSi : Undefined;
                break;
            default: break;
        }
        if (i == 2) basic.operation = Undefined;    // UNKNOWN: never tried in this format
        return basic;
    }
    switch (first) {
        case 0x0E: {                                // format 5
            basic.length = 3;
            basic.i = static_cast<uint8_t>(i);
            basic.field = static_cast<uint8_t>(bits(word, 15, 4));
            if (bits(word, 14, 1) || bits(word, 19, 5) || i == 2) return basic;
            const bool translated = basic.field & 1;
            if (op == 2) {
                basic.operation = i == 3 ? SETCFG : Undefined;
                return basic;
            }
            // UNKNOWN: translation of anything but bytes was never tried.
            if (op > 3 || (translated && i != 0)) return basic;
            constexpr Operation kPlain[4] = {MOVSi, CMPSi, Undefined, SKPSi};
            constexpr Operation kTranslated[4] = {MOVST, CMPST, Undefined, SKPST};
            basic.operation = translated ? kTranslated[op] : kPlain[op];
            return basic;
        }
        case 0x4E:                                  // format 6
            two_operands();
            basic.i = static_cast<uint8_t>(i);
            basic.operation = kFormat6[op];
            return basic;
        case 0xCE:                                  // format 7
            two_operands();
            basic.i = static_cast<uint8_t>(i);
            basic.operation = kFormat7[op];
            // UNKNOWN: the other lengths of these were never tried.
            if ((basic.operation == MOVXBW || basic.operation == MOVZBW) && i != 0) basic.operation = Undefined;
            if ((basic.operation == MOVXiD || basic.operation == MOVZiD) && i > 1) basic.operation = Undefined;
            return basic;
        case 0x3E: {                                // format 9
            two_operands();
            basic.i = static_cast<uint8_t>(i);
            const bool single = bits(word, 10, 1);
            basic.float_size = single ? 4 : 8;
            basic.operation = kFormat9[bits(word, 11, 3)];
            // UNKNOWN: the other lengths of these were never tried.
            switch (basic.operation) {
                case LFSR:
                    // Its one operand is the first; the second's bits are zero.
                    if (i != 3 || !single || basic.modes[1]) basic.operation = Undefined;
                    basic.float_size = 0;
                    break;
                case SFSR:
                    if (i != 3 || !single || basic.modes[0]) basic.operation = Undefined;
                    basic.modes[0] = basic.modes[1];
                    basic.float_size = 0;
                    break;
                case MOVLF:
                    if (i != 2 || !single) basic.operation = Undefined;
                    break;
                case MOVFL:
                    if (i != 3 || single) basic.operation = Undefined;
                    break;
                default:
                    if (i == 2) basic.operation = Undefined;
            }
            return basic;
        }
        case 0xBE:                                  // format 11
            two_operands();
            basic.float_size = bits(word, 8, 1) ? 4 : 8;
            basic.operation = bits(word, 9, 1) ? Undefined : kFormat11[op];
            basic.refused_by_fpu = op == 0b0011 || op == 0b1001;
            return basic;
        case 0x1E:                                  // format 14
            basic.length = 3;
            basic.modes[0] = static_cast<uint8_t>(bits(word, 19, 5));
            basic.field = static_cast<uint8_t>(bits(word, 15, 4));
            if (op > 3 || i != 3 || bits(word, 14, 1)) return basic;
            // RDVAL and WRVAL name no register.
            if (op > 1 || basic.field == 0) basic.operation = kFormat14[op];
            return basic;
        default: return basic;                      // formats 10, 12, 13 and 15 to 19
    }
}

uint8_t length_of(Length length, const Basic& basic) {
    switch (length) {
        case Length::I: return kSizes[basic.i];
        case Length::TwiceI: return static_cast<uint8_t>(2 * kSizes[basic.i]);
        case Length::F: return basic.float_size;
        case Length::One: return 1;
        case Length::Two: return 2;
        case Length::Four:
        case Length::Single: return 4;
        default: return 8;
    }
}

constexpr bool is_indexed(uint8_t mode) { return mode >= 28; }

// An operand's mode, and the constants and displacements that it adds.
void decode_operand(GeneralOperand& operand, uint8_t mode, Reader& reader) {
    const auto displacement = [&](size_t which) {
        operand.displacements[which] = reader.displacement(operand.displacement_sizes[which]);
    };
    if (mode < 8) {
        operand.mode = Mode::Register;
        operand.base = static_cast<Base>(mode);
        return;
    }
    if (mode < 16) {
        operand.mode = Mode::Relative;
        operand.base = static_cast<Base>(mode - 8);
        displacement(0);
        return;
    }
    switch (mode) {
        case 16: case 17: case 18:
        case 19:                                    // reserved; memory relative to PC (MEASURED)
            operand.mode = Mode::MemoryRelative;
            operand.base = static_cast<Base>(static_cast<int>(Base::FP) + mode - 16);
            displacement(0);
            displacement(1);
            return;
        case 20:
            operand.mode = Mode::Immediate;
            operand.constant = reader.constant(operand.size);
            return;
        case 21:
            operand.mode = Mode::Absolute;
            displacement(0);
            return;
        case 22:
            operand.mode = Mode::External;
            displacement(0);
            displacement(1);
            return;
        case 23: operand.mode = Mode::TopOfStack; return;
        default:
            operand.mode = Mode::Relative;
            operand.base = static_cast<Base>(static_cast<int>(Base::FP) + mode - 24);
            displacement(0);
    }
}

}  // namespace

Instruction decode(std::span<const uint8_t, kMaxInstructionBytes> bytes) {
    const uint32_t word = bytes[0] | static_cast<uint32_t>(bytes[1]) << 8 | static_cast<uint32_t>(bytes[2]) << 16;
    const Basic basic = decode_basic(word);
    Instruction instruction;
    instruction.operation = basic.operation;
    instruction.refused_by_fpu = basic.refused_by_fpu;
    if (basic.operation == Undefined) return instruction;
    instruction.is_inert = (word & 0xFF) == 0xCE && basic.i == 2;

    const Shape form = shape(basic.operation);
    Reader reader(bytes);
    reader.constant(basic.length);
    instruction.size = kSizes[basic.i];
    instruction.float_size = basic.float_size;
    instruction.field = basic.field;
    instruction.operand_count = form.count;
    // Both index bytes come before anything that either operand adds (DOC: ISR 4-14).
    std::array<uint8_t, 2> index_bytes{};
    for (size_t k = 0; k < form.count; ++k) {
        if (is_indexed(basic.modes[k])) index_bytes[k] = reader.byte();
    }
    instruction.basic = reader.position();
    for (size_t k = 0; k < form.count; ++k) {
        GeneralOperand& operand = instruction.operands[k];
        const OperandShape& wanted = form.operands[k];
        operand.access = wanted.access;
        operand.size = length_of(wanted.length, basic);
        operand.is_float =
            wanted.length == Length::F || wanted.length == Length::Single || wanted.length == Length::Double;
        uint8_t mode = basic.modes[k];
        if (is_indexed(mode)) {
            operand.scale = static_cast<uint8_t>(1 << (mode & 3));
            operand.index = index_bytes[k] & 7;
            mode = index_bytes[k] >> 3;
            // An index on an index is undefined. Its byte is passed over, and only the outer one counts
            // (MEASURED: PROBE6). A third is taken as the register of its low bits.
            if (is_indexed(mode)) mode = reader.byte() >> 3;
            if (is_indexed(mode)) mode &= 7;
        }
        decode_operand(operand, mode, reader);
        if (operand.scale && operand.mode == Mode::Register) operand.mode = Mode::IndexedRegister;
    }
    if (form.constants) {
        instruction.constant = reader.byte();
        instruction.implied_sizes[instruction.implied_count++] = 1;
    }
    if (form.displacements) {
        instruction.displacement = reader.displacement(instruction.implied_sizes[instruction.implied_count++]);
    }
    instruction.length = reader.position();
    return instruction;
}

}  // namespace ns32k
