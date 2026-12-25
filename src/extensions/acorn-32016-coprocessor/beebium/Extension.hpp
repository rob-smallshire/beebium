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
// (plugin_entry.cpp) and calls init when the machine starts.

#pragma once

#include "Debug32016.hpp"
#include "Tube32016.hpp"

#include <beebium/extension/CoprocessorExtension.hpp>
#include <beebium/tube/TubeSocket.hpp>

#include <memory>
#include <span>
#include <string>
#include <string_view>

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
    // it, matching the manifest's short_name and cli.
    std::string cpu_name() const override { return "32016"; }
    uint64_t clock_hz() const override;

private:
    Options options_from_settings() const;

    std::unique_ptr<beebium::TubeUla> ula_;
    std::unique_ptr<Tube32016> tube_;
    std::unique_ptr<Debug32016> debug_;  // over tube_, so made after it and freed before it.
    beebium::TubeSocket* socket_ = nullptr;  // Beebium's; not ours to free.
    int clock_mhz_ = Options{}.clock_mhz;    // the clock setting, read at init.
};
