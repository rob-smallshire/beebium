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

// list-library: the library's items (#321), each judged against the machine
// the start options describe, as LibraryService judges them against a
// running one.

#pragma once

#include "beebium/library/Library.hpp"
#include "beebium/server/LaunchSubcommands.hpp"
#include "beebium/server/LibraryLoader.hpp"
#include "beebium/server/MachineAssembly.hpp"
#include "beebium/server/SubcommandCommon.hpp"
#include "beebium/service/LibraryService.hpp"
#include <nlohmann/json.hpp>

#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace beebium::server {

template<typename MachineType>
class ListLibrarySubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "list-library"; }
    std::string_view description() const override {
        return "List the library's discs, and whether this machine can use each";
    }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " list-library [kind] [machine options]\n"
                  << "\n"
                  << "Lists the library: the curated images shipped with the server, each\n"
                  << "described by a sidecar manifest. Each item has its id (what --disc0,\n"
                  << "a preset and InsertDisc take), its title, whether the machine can\n"
                  << "use it and, when it cannot, why, and whether borrowing it gives you a\n"
                  << "working copy the machine may write. The machine is the one the start\n"
                  << "options describe (--fdc, --sideways, --preset, an extension, ...).\n"
                  << "\n"
                  << "kind is rom, floppy-disc or tape; without it every kind is listed.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }
        std::optional<library::Kind> kind;
        std::vector<char*> machine_argv(argv, argv + global.subcommand_argv_start);
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            }
            if (i == global.subcommand_argv_start && !arg.starts_with("-")) {
                kind = library::parse_kind(arg);
                if (!kind) {
                    std::cerr << "Error: there is no library kind called '" << arg
                              << "'; the kinds are rom, floppy-disc and tape.\n";
                    return ExitCode::USAGE;
                }
                continue;
            }
            machine_argv.push_back(argv[i]);
        }

        ServerConfig<MachineType> config;
        if (auto exit_code = parse_start_arguments<MachineType>(
                static_cast<int>(machine_argv.size()), machine_argv.data(),
                global.subcommand_argv_start, config)) {
            return *exit_code;
        }
        if (auto error = validate_config<MachineType>(config)) {
            std::cerr << "Error: " << *error << "\n";
            return ExitCode::CONFIG;
        }

        struct Row {
            const library::Item* item;
            library::Verdict verdict;
        };
        std::vector<Row> rows;
        try {
            if (!config.launch.rom_dirpath.empty()) {
                RomPaths::set_rom_directory(config.launch.rom_dirpath);
            }
            // The assembly's account of what it loads is not this listing,
            // so it is kept off stdout, where the listing goes.
            std::ostringstream assembly_log;
            auto* stdout_buffer = std::cout.rdbuf(assembly_log.rdbuf());
            auto assembly = assemble_machine<MachineType>(config, /*with_audio=*/false);
            std::cout.rdbuf(stdout_buffer);
            if (!assembly.assembled) return assembly.exit_code;
            auto& am = *assembly.assembled;
            const auto facts = beebium::service::current_library_facts(
                am.machine, launch_library_facts(am, config));
            for (const auto& item : am.floppy_library.items()) {
                if (kind && item.kind != *kind) continue;
                rows.push_back({&item, library::evaluate(item, facts)});
            }
            // No deck, no tapes, as LibraryService lists them.
            if constexpr (HasCassette<typename MachineType::Memory>) {
                for (const auto& item : am.tape_library.items()) {
                    if (kind && item.kind != *kind) continue;
                    rows.push_back({&item, library::evaluate(item, facts)});
                }
            }
            for (const auto& item : am.rom_library.items()) {
                if (kind && item.kind != *kind) continue;
                rows.push_back({&item, library::evaluate(item, facts)});
            }
            std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
                return a.item->title < b.item->title;
            });
            print(rows, global);
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << "\n";
            return ExitCode::SOFTWARE;
        }
        return ExitCode::OK;
    }

private:
    template<typename Rows>
    static void print(const Rows& rows, const GlobalConfig& global) {
        switch (resolve_output_format(global.output_format)) {
            case OutputFormat::Pretty:
                std::cout << "Library:\n";
                if (rows.empty()) std::cout << "  (none)\n";
                for (const auto& row : rows) {
                    std::cout << "  " << row.item->id << "\n"
                              << "      Title: " << row.item->title << "\n"
                              << "      Kind: " << library::kind_name(row.item->kind)
                              << (row.item->writable() ? ", writable" : ", read-only") << "\n"
                              << "      Usable: "
                              << (row.verdict.usable ? std::string("yes")
                                                     : "no. " + row.verdict.reason)
                              << "\n";
                }
                break;
            case OutputFormat::Tsv:
                std::cout << "id\ttitle\tusable\treason\twritable\n";
                for (const auto& row : rows) {
                    std::cout << row.item->id << "\t" << row.item->title << "\t"
                              << (row.verdict.usable ? "true" : "false") << "\t"
                              << row.verdict.reason << "\t"
                              << (row.item->writable() ? "true" : "false") << "\n";
                }
                break;
            case OutputFormat::Jsonl:
                for (const auto& row : rows) {
                    std::cout << nlohmann::ordered_json{
                                     {"id", row.item->id},
                                     {"title", row.item->title},
                                     {"kind", library::kind_name(row.item->kind)},
                                     {"usable", row.verdict.usable},
                                     {"reason", row.verdict.reason},
                                     {"writable", row.item->writable()}}
                                     .dump()
                              << "\n";
                }
                break;
            case OutputFormat::Auto:
                break;
        }
    }
};

}  // namespace beebium::server
