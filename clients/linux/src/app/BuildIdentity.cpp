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

// Alone in its own library, as the one file the build identity header
// reaches: a new commit or a new day recompiles only this.

#include "app/ApplicationInfo.hpp"

#include "beebium_build_identity.h"  // generated

namespace beebium::linux_client {

std::string_view client_build_id() {
    return BEEBIUM_BUILD_ID;
}

}  // namespace beebium::linux_client
