// Copyright 2026 James Sargent <acheton1984@letterboxes.org>
//
// This file is part of AESulator, a plugin for Beebium.
//
// AESulator is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. AESulator is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with AESulator.
// If not, see <https://www.gnu.org/licenses/>.

// AESulator: the Acorn ARM Evaluation System, a Beebium plugin.
// AesOptions.hpp, every switch for the board, with its default
// version 2.3.1, 9 December 2026.

// Every switch for the AES board: behaviours the emulator may need to change, each with its
// default. docs/arm1-and-aes.md, Part 2, explains them. Each field is the switch's name
// with _ for the dot: time_rom_wait is time.rom_wait. Beebium offers three as settings, rom, ram
// and abort, filled in through set_option when the machine is built. To change any other, edit
// its default here or in ArmOptions and rebuild; the test options_defaults_are_in_range checks
// the edit, because Beebium does not see these.

#pragma once

#include "ArmCore.hpp"

#include <functional>
#include <string>
#include <vector>

// The board's switches, one field each, for behaviours the real AES has not settled; the core's
// are in `cpu`. AesExtension fills one in from the plugin's settings, and every part of the board
// keeps a copy.
struct AesOptions {
    enum class MachineAbort { Off, Strict };
    enum class MachineCheck { Off, Log, Abort };
    enum class RamPowerOn { Zero, Random };
    enum class BootLatch { AnyWrite, RamWritesOnly };
    enum class TubePrstLevel { Holds, Pulse };

    // What each field decides:
    //   cpu               the core's switches (ArmCore.hpp).
    //   ram               RAM fitted, in MB.
    //   abort             off: ABORT is never raised. strict: from the first user-mode access,
    //                     any access outside the plain map (fitted RAM, the Tube's 32 bytes, the
    //                     16 KB ROM) aborts. Lax again after each reset.
    //   rom               the path of the 16 KB Executive image, read at start.
    //   access_check      what a suspect access (a ROM write, a Tube word access) does: nothing,
    //                     counted, or counted and aborted (if abort is not off).
    //   ram_power_on      RAM at power-on: zeros, or random from a fixed seed.
    //   boot_latch        what clears the boot latch (the ROM read at low addresses after reset):
    //                     any write, or a RAM write only.
    //   tube_prst_level   whether the host's PRST holds the ARM while it lasts, or only restarts
    //                     it when it ends.
    //   time_refresh_period, time_refresh_cost   ticks between refresh requests; ticks a
    //                     refresh costs.
    //   time_rom_wait, time_tube_wait   the waits, in PAL clocks.
    ArmOptions cpu;

    int ram = 4;  // RAM fitted, in MB: 2 or 4.
    MachineAbort abort = MachineAbort::Off;
    // The path of the Executive ROM image (16 KB), read when the machine starts. Required: no ROM
    // is bundled, and there is no default name, because Beebium always passes one and every test
    // names its own.
    std::string rom;
    MachineCheck access_check = MachineCheck::Off;

    RamPowerOn ram_power_on = RamPowerOn::Zero;
    BootLatch boot_latch = BootLatch::AnyWrite;
    TubePrstLevel tube_prst_level = TubePrstLevel::Holds;

    // Ticks between refresh requests: 64 PAL clocks of 3.
    int time_refresh_period = 192;
    // Ticks the ARM is stopped for each refresh.
    int time_refresh_cost = 9;
    // The ROM and Tube waits, in PAL clocks.
    int time_rom_wait = 8;
    int time_tube_wait = 2;
};

// One row per switch, named by its dotted name (time.rom_wait): how to set it from text and read it
// back. See AesOptions.cpp for why the switches are a table. Three are also in manifest.json.
struct OptionRow {
    std::string key;
    std::vector<std::string> choices;  // For a number, its least and greatest. Empty for a path.
    std::function<bool(AesOptions&, const std::string&)> set;
    std::function<std::string(const AesOptions&)> get;
};
// The table of every switch, built on first use.
const std::vector<OptionRow>& option_table();

// Sets one switch from its name and its value as text. False for an unknown name or value, so
// that nothing is quietly left at its default.
bool set_option(AesOptions& options, const std::string& key, const std::string& value);
