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

#pragma once

namespace beebium::server {

// Which build of the code this server is: the abbreviated git commit, "-dirty"
// when the tree had uncommitted changes, and the date, as "d0f1d9bf,
// 2026-12-05"; the commit is "unknown" for a build outside a git checkout.
// Written by cmake/BeebiumBuildIdentity.cmake.
const char* build_id();

}  // namespace beebium::server
