// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

// beebium-server: the one server executable, running every machine model
// (beebium/server/MultiCall.hpp).

#include "beebium/server/BuildIdentity.hpp"
#include "beebium/server/ServerModels.hpp"

#include <iostream>

int main(int argc, char* argv[]) {
    return beebium::server::multi_call_main(beebium::server::kServerModels, argc, argv, BEEBIUM_VERSION,
                                            beebium::server::build_id(), std::cout, std::cerr);
}
