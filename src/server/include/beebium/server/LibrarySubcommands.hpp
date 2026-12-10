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

#include "beebium/disc/BlankDiscs.hpp"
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
                  << "kind is rom, floppy-disc or tape; without it every kind is listed.\n"
                  << "\n"
                  << "A machine made from a preset that carries a library of its own lists\n"
                  << "that library's items first (origin preset), then the built-in ones\n"
                  << "(origin builtin), less the kinds the preset's library.hide_builtin\n"
                  << "hides; with --preset, that preset's items are listed so.\n";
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
            auto add = [&](const library::Library& library) {
                for (const auto& item : library.items()) {
                    if ((kind && item.kind != *kind) || !library.listed(item)) continue;
                    rows.push_back({&item, library::evaluate(item, facts)});
                }
            };
            add(am.floppy_library);
            // No deck, no tapes, as LibraryService lists them.
            if constexpr (HasCassette<typename MachineType::Memory>) add(am.tape_library);
            add(am.rom_library);
            // The machine's own items first, then the built-in ones.
            std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
                if (a.item->origin != b.item->origin) return a.item->origin < b.item->origin;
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
                              << "      Origin: " << library::origin_name(row.item->origin)
                              << "\n"
                              << "      Usable: "
                              << (row.verdict.usable ? std::string("yes")
                                                     : "no. " + row.verdict.reason)
                              << "\n";
                    if (row.verdict.could_fit) {
                        std::cout << "      Could fit: yes, with other hardware fitted\n";
                    }
                }
                break;
            case OutputFormat::Tsv:
                std::cout << "id\ttitle\tusable\treason\tcould_fit\twritable\n";
                for (const auto& row : rows) {
                    std::cout << row.item->id << "\t" << row.item->title << "\t"
                              << (row.verdict.usable ? "true" : "false") << "\t"
                              << row.verdict.reason << "\t"
                              << (row.verdict.could_fit ? "true" : "false") << "\t"
                              << (row.item->writable() ? "true" : "false") << "\n";
                }
                break;
            case OutputFormat::Jsonl:
                for (const auto& row : rows) {
                    std::cout << nlohmann::ordered_json{
                                     {"id", row.item->id},
                                     {"title", row.item->title},
                                     {"kind", library::kind_name(row.item->kind)},
                                     {"description", row.item->description},
                                     {"publisher", row.item->publisher},
                                     {"version", row.item->version},
                                     {"usable", row.verdict.usable},
                                     {"reason", row.verdict.reason},
                                     {"could_fit", row.verdict.could_fit},
                                     {"writable", row.item->writable()},
                                     {"socket", row.item->requires_.socket},
                                     {"parts", row.item->parts.size()},
                                     {"origin", library::origin_name(row.item->origin)}}
                                     .dump()
                              << "\n";
                }
                break;
            case OutputFormat::Auto:
                break;
        }
    }
};

// copy-from-library: a library item's master, copied to a file of the
// user's own. The master, never a working copy: this is how a ROM file or a
// read-only tape comes out of the library.
template<typename MachineType>
class CopyFromLibrarySubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "copy-from-library"; }
    std::string_view description() const override {
        return "Copy a library item's original to a file of your own";
    }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name
                  << " copy-from-library <id> <destination> [--overwrite]\n"
                  << "\n"
                  << "Copies the library item <id> (see list-library), as it was shipped, to\n"
                  << "<destination>: the original, not your working copy of a disc or tape\n"
                  << "you have borrowed. A destination without an extension gets the item's;\n"
                  << "one with another extension is refused. An existing file is refused\n"
                  << "unless --overwrite is given. Prints the path of the copy.\n"
                  << "\n"
                  << "A ROM set's parts are copied to <destination>.1.rom, <destination>.2.rom\n"
                  << "and so on (a .rom ending on <destination> is dropped first); none is\n"
                  << "copied if one would be refused. Prints each copy's path.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }
        std::vector<std::string> positional;
        bool overwrite = false;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            }
            if (arg == "--overwrite") {
                overwrite = true;
                continue;
            }
            if (arg.starts_with("-")) {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
            positional.emplace_back(arg);
        }
        if (positional.size() != 2) {
            help(argv[0]);
            return ExitCode::USAGE;
        }
        const std::string& id = positional[0];

        ServerConfig<MachineType> resolver_config;
        if (auto err = populate_extension_resolver(argv[0], {}, resolver_config)) return *err;
        std::vector<std::filesystem::path> plugin_dirpaths;
        for (const auto& entry : resolver_config.launch.extension_resolver.entries()) {
            if (entry.manifest && !entry.manifest->manifest_dirpath.empty()) {
                plugin_dirpaths.push_back(entry.manifest->manifest_dirpath);
            }
        }
        const auto floppies = load_floppy_library();
        const auto tapes = load_tape_library();
        const auto roms = load_rom_library(plugin_dirpaths);
        const library::Item* item = nullptr;
        for (const auto* library : {&floppies, &tapes, &roms}) {
            if ((item = library->find(id))) break;
        }
        if (!item) {
            std::cerr << "Error: there is no library item called '" << id
                      << "'; list-library lists them.\n";
            return ExitCode::NOINPUT;
        }
        if (item->is_set()) return copy_set(*item, positional[1], overwrite);
        std::error_code ec;
        const auto size = std::filesystem::file_size(item->payload_filepath, ec);
        const auto result = beebium::copy_blank_template(
            item->payload_filepath, ec ? 0 : size, std::filesystem::path(positional[1]), overwrite,
            std::string(library::kind_name(item->kind)));
        if (!result) {
            std::cerr << "Error: " << item->title << " cannot be copied: " << result.error << ".\n";
            return result.kind == beebium::CreateBlankDiscErrorKind::WriteFailed
                       ? ExitCode::CANTCREAT
                       : ExitCode::USAGE;
        }
        // The copy is the user's, to write, whatever the master's permissions.
        std::filesystem::permissions(result.created_filepath, std::filesystem::perms::owner_write,
                                     std::filesystem::perm_options::add, ec);
        std::cout << result.created_filepath.string() << "\n";
        return ExitCode::OK;
    }

private:
    // A ROM set's parts, each to `destination` plus its part number and
    // ".rom". Every destination is checked before any is written.
    static int copy_set(const library::Item& set, std::string destination, bool overwrite) {
        if (std::filesystem::path(destination).extension() == ".rom") {
            destination.resize(destination.size() - 4);
        }
        std::vector<std::filesystem::path> destination_filepaths;
        for (std::size_t i = 0; i < set.parts.size(); ++i) {
            destination_filepaths.emplace_back(destination + "." + std::to_string(i + 1) + ".rom");
        }
        std::error_code ec;
        for (const auto& filepath : destination_filepaths) {
            if (!overwrite && std::filesystem::exists(filepath, ec)) {
                std::cerr << "Error: " << set.title << " cannot be copied: " << filepath.string()
                          << " already exists.\n";
                return ExitCode::USAGE;
            }
        }
        for (std::size_t i = 0; i < set.parts.size(); ++i) {
            const auto& part = set.parts[i];
            const auto size = std::filesystem::file_size(part.payload_filepath, ec);
            const auto result = beebium::copy_blank_template(
                part.payload_filepath, ec ? 0 : size, destination_filepaths[i], overwrite, "rom");
            if (!result) {
                std::cerr << "Error: " << set.title << " cannot be copied: " << result.error
                          << ".\n";
                return result.kind == beebium::CreateBlankDiscErrorKind::WriteFailed
                           ? ExitCode::CANTCREAT
                           : ExitCode::USAGE;
            }
            std::filesystem::permissions(result.created_filepath,
                                         std::filesystem::perms::owner_write,
                                         std::filesystem::perm_options::add, ec);
            std::cout << result.created_filepath.string() << "\n";
        }
        return ExitCode::OK;
    }
};

}  // namespace beebium::server
