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

// The subcommands for blank hard disc templates, building no machine:
// list-blank-hard-discs lists the templates the server ships and
// create-hard-disc makes a new hard disc from one. DiscService's
// ListBlankHardDiscs and CreateHardDisc give clients the same.

#pragma once

#include "beebium/server/SubcommandCommon.hpp"
#include "beebium/server/SystemDirectories.hpp"
#include "beebium/disc/BlankHardDiscs.hpp"
#include <nlohmann/json.hpp>

#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace beebium::server {

// ListBlankHardDiscs subcommand - the templates create-hard-disc makes discs from
template<typename MachineType>
class ListBlankHardDiscsSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "list-blank-hard-discs"; }
    std::string_view description() const override {
        return "List the blank hard disc templates create-hard-disc makes discs from";
    }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " list-blank-hard-discs\n"
                  << "\n"
                  << "Lists the blank hard disc templates shipped with the server, in label\n"
                  << "order. Each has a label, which create-hard-disc takes, and the size in\n"
                  << "bytes of the .dat it makes.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            }
            std::cerr << "Unknown argument: " << arg << "\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        const auto discs = beebium::list_blank_hard_discs(find_blank_hard_discs_dirpath());

        switch (resolve_output_format(global.output_format)) {
            case OutputFormat::Pretty:
                std::cout << "Blank hard disc templates:\n";
                for (const auto& disc : discs) {
                    std::cout << "  " << disc.label << "\n"
                              << "      Size: " << disc.size_bytes << " bytes\n";
                }
                break;

            case OutputFormat::Tsv:
                std::cout << "label\tsize_bytes\n";
                for (const auto& disc : discs) {
                    std::cout << disc.label << "\t" << disc.size_bytes << "\n";
                }
                break;

            case OutputFormat::Jsonl:
                for (const auto& disc : discs) {
                    std::cout << nlohmann::ordered_json{{"label", disc.label},
                                                        {"size_bytes", disc.size_bytes}}
                                     .dump()
                              << "\n";
                }
                break;

            case OutputFormat::Auto:
                break;
        }
        return ExitCode::OK;
    }
};

// CreateHardDisc subcommand - make a new hard disc from a blank template
template<typename MachineType>
class CreateHardDiscSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "create-hard-disc"; }
    std::string_view description() const override {
        return "Create a blank hard disc (.dat and .dsc) from a template";
    }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name
                  << " create-hard-disc <label> <destination_filepath> [--overwrite]\n"
                  << "\n"
                  << "Makes a new, empty hard disc from the template with this label (see\n"
                  << "list-blank-hard-discs): its image at the destination, which ends in\n"
                  << ".dat, and its geometry in the .dsc beside it. Prints the path of the\n"
                  << "new .dat. A destination without an extension gets .dat, and one with\n"
                  << "another extension is refused. An existing .dat or .dsc there is\n"
                  << "refused unless --overwrite is given.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        std::optional<std::string> label;
        std::optional<std::string> destination;
        bool overwrite = false;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            }
            if (arg == "--overwrite") {
                overwrite = true;
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            } else if (!label) {
                label = std::string(arg);
            } else if (!destination) {
                destination = std::string(arg);
            } else {
                std::cerr << "Too many arguments\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }
        if (!label || !destination) {
            std::cerr << "Error: a label and a destination are required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        auto result = beebium::create_blank_hard_disc(find_blank_hard_discs_dirpath(), *label,
                                                      std::filesystem::path(*destination),
                                                      overwrite);
        if (!result) {
            std::cerr << "Error: " << result.error << "\n";
            switch (result.kind) {
                case beebium::CreateBlankDiscErrorKind::UnknownLabel:
                    return ExitCode::NOINPUT;
                case beebium::CreateBlankDiscErrorKind::DestinationExists:
                    return ExitCode::CANTCREAT;
                case beebium::CreateBlankDiscErrorKind::WrongExtension:
                    return ExitCode::USAGE;
                default:
                    return ExitCode::IOERR;
            }
        }
        std::cout << result.created_filepath.string() << "\n";
        return ExitCode::OK;
    }
};

} // namespace beebium::server
