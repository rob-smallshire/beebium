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

// Extension32016 (Extension.hpp): says why a ROM was refused, and starts and stops the 32016 board
// with the machine.

#include "Extension.hpp"

#include <beebium/extension/ExtensionContext.hpp>

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {

// Says what is wrong with the ROM path, once the board has refused it, so the user sees why the
// machine did not start. Beebium takes any text as a file path, so a missing file is the plugin's
// to report. A folder and an unreadable file get one message.
std::string rom_refusal(const std::string& path) {
    std::error_code error;
    if (std::filesystem::status(path, error).type() == std::filesystem::file_type::not_found) {
        return "32016: no file at " + path;
    }
    const uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size == Ns32016Board::kRomBytes) return "32016: could not read " + path + " as a file";
    return "32016: " + path + " is " + std::to_string(size) + " bytes; a Pandora ROM must be exactly 32,768";
}

}  // namespace

void Extension32016::init(beebium::ExtensionContext& context) {
    socket_ = &context.get<beebium::TubeSocket>();
    const BoardChoice board = board_from_settings();
    clock_mhz_ = board.clock_mhz;
    ula_ = std::make_unique<beebium::TubeUla>();
    tube_ = std::make_unique<Tube32016>(board.make, *ula_);
    // The ROM is read from the file the rom setting names; the manifest default is Pandora V2.00.
    if (!tube_->load_rom()) throw std::runtime_error(rom_refusal(board.rom_path));
    debug_ = std::make_unique<Debug32016>(*tube_);
    socket_->install_backend(ula_.get());
    socket_->install_coprocessor(tube_.get());
    // The start-up line, so a user can see what is running.
    char clock[32];
    std::snprintf(clock, sizeof clock, "%.0f MHz", clock_hz() / 1e6);
    std::cout << "  " << cpu_name() << " (" << clock << ") coprocessor, " << board.title << ", " << board.version << "\n";
}

void Extension32016::shutdown() {
    if (!tube_) return;
    socket_->remove_coprocessor();
    socket_->install_backend(nullptr);
    debug_.reset();
    tube_.reset();
    ula_.reset();
}

uint64_t Extension32016::clock_hz() const {
    return beebium::nominal_clock_hz(Tube32016::board_label(clock_mhz_));
}
