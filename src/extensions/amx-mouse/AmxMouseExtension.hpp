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

#ifndef BEEBIUM_EXT_AMX_MOUSE_EXTENSION_HPP
#define BEEBIUM_EXT_AMX_MOUSE_EXTENSION_HPP

#include <beebium/pointing/QuadraturePointerExtension.hpp>

namespace beebium {

inline constexpr QuadraturePointerModel AMX_MOUSE{
    "AMX Mouse",
    AMX_POINTER_WIRING,
    {{{"execute", "Execute"}, {"move", "Move"}, {"cancel", "Cancel"}}},
};

// CLI: --amx-mouse (no parameters).
class AmxMouseExtension : public QuadraturePointerExtension {
public:
    explicit AmxMouseExtension(const QuadratureConfig& config = {})
        : QuadraturePointerExtension(AMX_MOUSE, config) {}
};

}  // namespace beebium

#endif  // BEEBIUM_EXT_AMX_MOUSE_EXTENSION_HPP
