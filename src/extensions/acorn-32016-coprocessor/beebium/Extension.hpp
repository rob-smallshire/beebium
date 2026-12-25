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

// Extension32016: the plugin as Beebium sees it, a coprocessor extension that owns the Tube chip,
// the board and the debugger's link while the machine runs. Beebium's loader makes it
// (plugin_entry.cpp) and calls init when the machine starts. It is the same for both Acorn boards;
// each board's plugin derives from it and says which board its settings describe
// (Acorn32016Extension.hpp here, AcwExtension.hpp in the Workstation's plugin).

#pragma once

#include "../OptionTable.hpp"
#include "Debug32016.hpp"
#include "Tube32016.hpp"

#include <beebium/extension/CoprocessorExtension.hpp>
#include <beebium/tube/TubeSocket.hpp>

#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

class Extension32016 : public beebium::CoprocessorExtension {
public:
    ~Extension32016() override { shutdown(); }

    // The plugin plugs into the BBC's Tube socket and offers nothing for others to attach to.
    std::span<const std::string_view> attaches_to() const override {
        static constexpr std::string_view points[] = {"tube"};
        return points;
    }
    std::span<const std::string_view> provides() const override { return {}; }

    void init(beebium::ExtensionContext& context) override;
    void shutdown() override;

    beebium::Coprocessor* coprocessor() override { return tube_.get(); }
    beebium::TubeHostBackend* tube_backend() override { return ula_.get(); }
    beebium::CpuDebugTarget* debug_target() override { return debug_.get(); }
    // The name the coprocessor-cpu placeholder shows; "32016", as the interface's own examples give
    // it, matching the manifests' short_name and cli.
    std::string cpu_name() const override { return "32016"; }
    uint64_t clock_hz() const override;

protected:
    // What a board's plugin says its settings describe: how to make the board, the ROM file it will
    // read (for the message if it refuses it), its clock, and its name and the plugin's version for
    // the start-up line.
    struct BoardChoice {
        BoardFactory make;
        std::string rom_path;
        int clock_mhz;
        std::string title;
        std::string version;
    };
    // `default_clock_mhz` is the clock Beebium is told before init has read the settings.
    explicit Extension32016(int default_clock_mhz) : clock_mhz_(default_clock_mhz) {}
    // The board from the plugin's settings; throws, naming the setting, for a value it refuses.
    virtual BoardChoice board_from_settings() const = 0;

private:
    std::unique_ptr<beebium::TubeUla> ula_;
    std::unique_ptr<Tube32016> tube_;
    std::unique_ptr<Debug32016> debug_;      // over tube_, so made after it and freed before it.
    beebium::TubeSocket* socket_ = nullptr;  // Beebium's; not ours to free.
    int clock_mhz_;                          // the clock setting, read at init.
};

// Reads a board's options from the plugin's settings through its table of switches: each setting
// Beebium was given is set by name, and a value the table refuses throws, naming it, rather than
// leaving the default. `lookup` gives a setting's value, if Beebium was given one.
template <class O, class Lookup>
O options_from_table(const std::vector<BasicOptionRow<O>>& table, const Lookup& lookup) {
    O options;
    for (const auto& row : table) {
        const std::optional<std::string> value = lookup(row.key);
        if (value && !row.set(options, *value)) {
            throw std::runtime_error("32016: " + row.key + " cannot be " + *value);
        }
    }
    return options;
}
