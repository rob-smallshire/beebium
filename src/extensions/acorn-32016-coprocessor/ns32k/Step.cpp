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

#include "Step.hpp"

#include <array>

namespace ns32k {

namespace {

// In the order of Operation. An undefined instruction is named for its trap.
constexpr std::string_view kNames[] = {
    "UND", "ABSf", "ABSi", "ACBi", "ADDCi", "ADDf", "ADDi", "ADDPi", "ADDQi", "ADDR", "ADJSPi",
    "ANDi", "ASHi", "Bcond", "BICi", "BICPSRi", "BISPSRi", "BPT", "BR", "BSR", "CASEi", "CBITi",
    "CBITIi", "CHECKi", "CMPf", "CMPi", "CMPMi", "CMPQi", "CMPSi", "CMPST", "COMi", "CVTP", "CXP",
    "CXPD", "DEIi", "DIA", "DIVf", "DIVi", "ENTER", "EXIT", "EXTi", "EXTSi", "FFSi", "FLAG",
    "FLOORfi", "IBITi", "INDEXi", "INSi", "INSSi", "JSR", "JUMP", "LFSR", "LMR", "LPRi", "LSHi",
    "MEIi", "MODi", "MOVf", "MOVFL", "MOVi", "MOVif", "MOVLF", "MOVMi", "MOVQi", "MOVSi", "MOVST",
    "MOVSUi", "MOVUSi", "MOVXBW", "MOVXiD", "MOVZBW", "MOVZiD", "MULf", "MULi", "NEGf", "NEGi",
    "NOP", "NOTi", "ORi", "QUOi", "RDVAL", "REMi", "RESTORE", "RET", "RETI", "RETT", "ROTi",
    "ROUNDfi", "RXP", "SAVE", "SBITi", "SBITIi", "Scondi", "SETCFG", "SFSR", "SKPSi", "SKPST",
    "SMR", "SPRi", "SUBCi", "SUBf", "SUBi", "SUBPi", "SVC", "TBITi", "TRUNCfi", "WAIT", "WRVAL",
    "XORi",
};
static_assert(std::size(kNames) == static_cast<size_t>(Operation::XORi) + 1);

}  // namespace

std::string_view name(Operation operation) { return kNames[static_cast<size_t>(operation)]; }

}  // namespace ns32k
