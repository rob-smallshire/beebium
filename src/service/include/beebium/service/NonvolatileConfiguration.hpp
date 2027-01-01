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

#ifndef BEEBIUM_SERVICE_NONVOLATILE_CONFIGURATION_HPP
#define BEEBIUM_SERVICE_NONVOLATILE_CONFIGURATION_HPP

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace beebium::service {

// A served machine's non-volatile configuration store, as NonvolatileService
// asks for it. The server, which knows the options each firmware keeps
// there, implements it; the service does not. Every member may be called
// from any gRPC thread.
class NonvolatileConfiguration {
public:
    virtual ~NonvolatileConfiguration() = default;

    struct Store {
        std::string vocabulary;
        std::vector<std::uint8_t> bytes;
        std::map<std::string, std::string> configuration;  // value text by option key
    };

    virtual Store store() const = 0;

    // Each sets everything asked or, on an error, nothing. Returns why not,
    // as a sentence, or "" when it is done.
    virtual std::string set_bytes(const std::map<std::uint32_t, std::uint32_t>& bytes) = 0;
    virtual std::string set_configuration(
        const std::map<std::string, std::string>& configuration) = 0;
};

}  // namespace beebium::service

#endif  // BEEBIUM_SERVICE_NONVOLATILE_CONFIGURATION_HPP
