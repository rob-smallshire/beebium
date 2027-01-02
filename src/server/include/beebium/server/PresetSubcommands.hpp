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

// The preset subcommands: describe-preset-schema, list-presets, describe-facets,
// show-preset, create-preset, resolve-preset,
// delete-preset, import-preset and export-preset.

#pragma once

#include "beebium/server/ExtensionSubcommands.hpp"
#include "beebium/KeyboardMatrix.hpp"
#include "beebium/MachineModels.hpp"
#include "beebium/server/MachineDocument.hpp"
#include "beebium/server/PresetFacets.hpp"
#include "beebium/server/PresetWriter.hpp"
#include "beebium/server/RomPaths.hpp"
#include "beebium/server/DfsRomManifest.hpp"
#include "beebium/disc/DiscControllerRegistry.hpp"
#include "beebium/disc/DiscLoader.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace beebium::server {

// DescribePresetSchema subcommand - output preset configuration schema as JSON
template<typename MachineType>
class DescribePresetSchemaSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "describe-preset-schema"; }
    std::string_view description() const override { return "Output preset configuration schema as JSON"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " describe-preset-schema\n"
                  << "\n"
                  << "Outputs JSON describing what a preset for this model may contain, so a\n"
                  << "front-end can build a configuration UI before any machine is launched.\n"
                  << "\n"
                  << "Output includes:\n"
                  << "  - schema_version: Schema format version\n"
                  << "  - model: Machine identification (id, name, description)\n"
                  << "  - sections: one per preset key this model accepts, its 'type' being\n"
                  << "    that key: speed, startup, mos_image_uri, storage, sideways_bank,\n"
                  << "    econet, extensions\n"
                  << "\n"
                  << "The extensions section's catalogue describes each extension this\n"
                  << "model can take as describe-extension --json does; list-fdcs and\n"
                  << "list-disc-formats give the controller and image catalogues.\n"
                  << "resolve-preset shows what a given preset resolves to.\n"
                  << "\n"
                  << "Output is always JSON regardless of --format option.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        using Memory = typename MachineType::Memory;

        // Handle --help for this subcommand
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Check for subcommand-specific --help
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            }
            // Unknown argument
            std::cerr << "Unknown argument: " << arg << "\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        // Build JSON output using ordered_json to preserve key insertion order
        // (standard json sorts keys alphabetically, making output harder to read)
        using ojson = nlohmann::ordered_json;

        ojson output;
        output["schema_version"] = 2;
        output["model"] = ojson{
            {"id", Memory::MACHINE_TYPE},
            {"name", Memory::MACHINE_DISPLAY_NAME},
            {"description", Memory::MACHINE_DESCRIPTION}
        };

        // Build storage section - "type" first for readability
        ojson storage;
        storage["type"] = "storage";

        // Built-in hardware, from the model's MachineModels entry, which the
        // preset facets read for any model's preset; checked here against the
        // hardware policy.
        constexpr const beebium::MachineModel* model_entry =
            beebium::machine_models::find(Memory::MACHINE_TYPE);
        static_assert(model_entry != nullptr, "every model has a MachineModels entry");
        static_assert(model_entry->builtin_fdc_chip.empty() ==
                          (HasDiscControllerSocket<Memory> || !HasDiscDrives<Memory>),
                      "MachineModels' builtin_fdc_chip must match the hardware policy");
        storage["builtin"]["cassette"] = model_entry->has_cassette;

        if constexpr (HasDiscControllerSocket<Memory>) {
            // Model B: socketed FDC, no built-in controller
            storage["builtin"]["fdc"] = nullptr;

            // List available FDC options for the socket - "id" first in each option
            ojson fdc_options = ojson::array();
            fdc_options.push_back(ojson{
                {"id", "none"},
                {"label", "Empty"},
                {"device", nullptr},
                {"description", "No disc controller"}
            });
            for (const auto& info : DiscControllerRegistry::available()) {
                fdc_options.push_back(ojson{
                    {"id", info.id},
                    {"label", info.display_name},
                    {"device", info.fdc_chip},
                    {"description", info.description}
                });
            }
            storage["fdc_socket"]["options"] = fdc_options;
        } else if constexpr (HasDiscDrives<Memory>) {
            // Model B+: built-in FDC, no socket
            storage["builtin"]["fdc"] = ojson{
                {"device", model_entry->builtin_fdc_chip},
                {"label", "Built-in " + std::string(model_entry->builtin_fdc_chip)}
            };
            // No fdc_socket key for machines with built-in FDC
        }

        // Floppy drives (if hardware has them) - "drive" first in each entry
        if constexpr (HasDiscDrives<Memory>) {
            // Build image_types from the format registry so new formats appear automatically
            ojson image_types = ojson::array();
            for (const auto& handler : default_format_registry().handlers()) {
                for (auto ext : handler->file_extensions()) {
                    // Strip the leading dot for the schema
                    std::string_view ext_no_dot = ext.substr(1);
                    image_types.push_back(std::string(ext_no_dot));
                }
            }
            storage["floppy_drives"] = ojson::array();
            for (std::size_t drive : {0, 1}) {
                storage["floppy_drives"].push_back(ojson{{"drive", drive},
                                                         {"label", floppy_drive_label(drive)},
                                                         {"tracks", {40, 80}},
                                                         {"sides", 2},
                                                         {"image_types", image_types}});
            }
        }

        // The cassette deck, on a model with the interface: the tape image
        // formats the server reads by content.
        if constexpr (HasCassette<Memory>) {
            storage["cassette"] = ojson{{"has_cassette", true},
                                        {"label", cassette_label()},
                                        {"image_types", ojson::array({"uef", "csw", "wav"})}};
        }

        ServerConfig<MachineType> resolver_cfg;
        if (auto err = populate_extension_resolver(argv[0], {}, resolver_cfg)) {
            return *err;
        }
        const auto& extension_entries = resolver_cfg.launch.extension_resolver.entries();

        // Each section, by the preset key it describes; written out below in
        // the registry's order.
        std::map<PresetKey, ojson> section_for;

        {
            ojson hideable = ojson::array();
            for (auto kind : kLibraryHideableKinds) hideable.push_back(std::string(kind));
            section_for[PresetKey::Library] = ojson{
                {"type", "library"},
                {"hide_builtin", {{"kinds", hideable}, {"default", ojson::array()}}},
                {"description",
                 "The preset's own library, its library/ directory of items in the built-in "
                 "library's form, is listed first; hide_builtin names the built-in library's "
                 "kinds a machine made from the preset does not offer"}};
        }
        section_for[PresetKey::Speed] = ojson{
            {"type", "speed"},
            {"default", 1.0},
            {"unlimited", "unlimited"},
            {"description", "Emulation speed as a positive multiple of real time, or "
                            "\"unlimited\" to run flat out"}};

        if constexpr (HasStartupLinks<Memory>) section_for[PresetKey::Startup] = ojson{
            {"type", "startup"},
            {"screen_mode", ojson{{"min", 0}, {"max", 7}, {"default", 7}}},
            {"auto_boot", ojson{{"default", false}}},
            {"links", startup_links_schema()},
            {"description", "The startup keyboard links: screen_mode and auto_boot, or the "
                            "whole links byte"}};

        if (const auto* model = nvram_model<Memory>()) {
            section_for[PresetKey::Nvram] = nvram_schema(*model);
        }

        section_for[PresetKey::MosImageUri] = ojson{
            {"type", "mos_image_uri"},
            {"default", Memory::DEFAULT_MOS_ROM},
            {"description", "The MOS ROM: a ROM name (found on the ROM search path) or a path"}};

        section_for[PresetKey::Storage] = storage;

        if constexpr (HasEconetSocket<Memory>) {
            const beebium::econet::StationRange auto_range{};
            ojson transports = ojson::array();
            for (const auto& e : extension_entries) {
                if (e.manifest->extension_kind == "econet-transport") {
                    transports.push_back(e.manifest->name);
                }
            }
            section_for[PresetKey::Econet] = ojson{
                {"type", "econet"},
                {"station", ojson{{"min", 1},
                                  {"max", 254},
                                  {"auto", true},
                                  {"auto_default_range",
                                   ojson::array({auto_range.lo, auto_range.hi})}}},
                {"transports", transports}};
        }

        // Sideways ROM/RAM bank section, derived from the machine's slot
        // topology so frontends can render a slot grid (the Memory tab) and
        // show what each socket can hold. A catalogue of known ROMs and
        // categories is deferred until a ROM library exists; for now we expose
        // the topology and the machine's own default ROM placements.
        if constexpr (requires { Memory::slot_topology(typename Memory::MotherboardLinks{}); }) {
            auto topo = Memory::slot_topology(typename Memory::MotherboardLinks{});

            ojson sideways;
            sideways["type"] = "sideways_bank";
            sideways["has_aliasing"] = topo.has_aliasing;

            ojson sockets = ojson::array();
            for (const auto& sock : topo.sockets) {
                ojson capabilities = ojson::array();
                if (sock.supports_rom) capabilities.push_back("rom");
                if (sock.supports_ram) capabilities.push_back("ram");
                if (sock.supports_empty) capabilities.push_back("empty");
                if (sock.supports_write_protect) capabilities.push_back("write_protect");

                ojson socket{
                    {"label", sock.label},
                    {"slots", sock.slots},
                    {"capabilities", capabilities},
                    {"runtime_configurable", sock.runtime_configurable}
                };
                // A socket an extension brings: the point it is placed at.
                if (!sock.provided_by_point.empty()) {
                    socket["provided_by_point"] = sock.provided_by_point;
                }
                sockets.push_back(std::move(socket));
            }
            sideways["sockets"] = sockets;

            // Default ROM placements the machine applies unless a preset or
            // --sideways overrides them, so the frontend can show what is
            // already in a slot before the user changes anything.
            ojson default_roms = ojson::array();
            if constexpr (requires { Memory::DEFAULT_LANGUAGE_ROM; }) {
                default_roms.push_back(ojson{
                    {"slot", Memory::DEFAULT_LANGUAGE_SLOT},
                    {"image", Memory::DEFAULT_LANGUAGE_ROM},
                    {"role", "language"}
                });
            }
            if constexpr (requires { Memory::DEFAULT_DFS_ROM; }) {
                default_roms.push_back(ojson{
                    {"slot", Memory::DEFAULT_DFS_SLOT},
                    {"image", Memory::DEFAULT_DFS_ROM},
                    {"role", "filing"}
                });
            }
            if constexpr (requires { Memory::DEFAULT_BOARD_ROM; }) {
                default_roms.push_back(ojson{
                    {"slot", Memory::DEFAULT_BOARD_ROM_SLOT},
                    {"image", Memory::DEFAULT_BOARD_ROM},
                    {"role", "board"}
                });
            }
            // The ROMs built into the machine (the Master's MOS ROM banks).
            if constexpr (requires { Memory::DEFAULT_SIDEWAYS_ROMS; }) {
                for (const auto& rom : Memory::DEFAULT_SIDEWAYS_ROMS) {
                    default_roms.push_back(ojson{
                        {"slot", rom.slot},
                        {"image", rom.image_filename},
                        {"role", "board"}
                    });
                }
            }
            sideways["default_roms"] = default_roms;

            // The banks the MOS ROM fills (the Master's 9 to 15), which follow
            // the MOS: resolve-preset marks them "source": "mos", and loading
            // re-derives a marked bank from the MOS in force, so a client can
            // label those rows as the MOS's rather than as sockets.
            if constexpr (HasMosRomSets<Memory>) {
                ojson mos_slots = ojson::array();
                for (int slot = Memory::FIRST_MOS_ROM_SLOT; slot <= Memory::LAST_MOS_ROM_SLOT;
                     ++slot) {
                    mos_slots.push_back(slot);
                }
                ojson sets = ojson::array();
                for (const auto& set : Memory::MOS_ROM_SETS) {
                    std::vector<std::pair<int, std::string_view>> images{
                        {Memory::DEFAULT_LANGUAGE_SLOT, set.language_rom}};
                    for (const auto& rom : set.sideways_roms) {
                        images.emplace_back(rom.slot, rom.image_filename);
                    }
                    std::sort(images.begin(), images.end());
                    ojson banks = ojson::array();
                    for (const auto& [slot, image] : images) {
                        banks.push_back(ojson{{"slot", slot}, {"image", image}});
                    }
                    sets.push_back(ojson{{"mos", set.mos_rom_name}, {"banks", banks}});
                }
                sideways["mos_rom_banks"] = ojson{
                    {"slots", mos_slots},
                    {"source", "mos"},
                    {"default_mos", Memory::DEFAULT_MOS_ROM_SET.mos_rom_name},
                    {"sets", sets},
                    {"description",
                     "Banks 9 to 15 are part of the MOS ROM chip, not sockets: a bank no "
                     "preset or --sideways names holds the ROM of the set its MOS belongs "
                     "to, or of the default set for a MOS that matches none. resolve-preset "
                     "marks such a bank \"source\": \"mos\", and a marked bank is "
                     "re-derived from the MOS when the preset loads."}};
            }

            section_for[PresetKey::SidewaysBank] = sideways;
        }

        // The attachment points a preset's extensions may use on this model:
        // the machine's own connectors, then any point an extension provides
        // (a SCSI bus from a host adapter), each with the extensions that
        // attach to it; and the catalogue describing each of those
        // extensions, and each Econet transport, as describe-extension --json
        // does.
        {
            const auto machine_points = machine_attachment_points<Memory>();

            std::vector<std::pair<std::string, std::vector<std::string>>> points;
            for (const auto& id : machine_points) points.push_back({id, {}});
            for (const auto& e : extension_entries) {
                for (const auto& provided : e.manifest->provides) {
                    auto it = std::find_if(points.begin(), points.end(),
                                           [&](const auto& p) { return p.first == provided; });
                    if (it == points.end()) {
                        points.push_back({provided, {e.manifest->name}});
                    } else if (std::find(machine_points.begin(), machine_points.end(),
                                         provided) == machine_points.end()) {
                        it->second.push_back(e.manifest->name);
                    }
                }
            }
            ojson attachment_points = ojson::array();
            for (const auto& [id, providers] : points) {
                ojson attaching = ojson::array();
                for (const auto& e : extension_entries) {
                    const auto at = e.manifest->all_points();
                    if (std::find(at.begin(), at.end(), id) != at.end()) {
                        attaching.push_back(e.manifest->name);
                    }
                }
                const auto* catalogued = find_attachment_point(id);
                ojson max_occupancy = nullptr;
                if (catalogued && catalogued->max_occupancy) {
                    max_occupancy = *catalogued->max_occupancy;
                }
                attachment_points.push_back(ojson{
                    {"id", id},
                    {"display_name", std::string(attachment_point_display_name(id))},
                    {"description", catalogued ? catalogued->description : std::string()},
                    {"min_occupancy", catalogued ? catalogued->min_occupancy : 0},
                    {"max_occupancy", max_occupancy},
                    {"provided_by", providers.empty() ? ojson(nullptr) : ojson(providers)},
                    {"extensions", attaching}});
            }
            ojson catalogue = ojson::array();
            for (const auto& e : extension_entries) {
                const auto at = e.manifest->all_points();
                const bool attachable =
                    std::any_of(at.begin(), at.end(), [&](const std::string& point) {
                        return std::any_of(points.begin(), points.end(),
                                           [&](const auto& p) { return p.first == point; });
                    });
                bool transport = false;
                if constexpr (HasEconetSocket<Memory>) {
                    transport = e.manifest->extension_kind == "econet-transport";
                }
                if (attachable || transport) {
                    catalogue.push_back(extension_manifest_json(*e.manifest, e.source_label));
                }
            }
            // The images a parameter declared bundled may name by bare name,
            // by kind (bundled_images): each plugin's own ROMs.
            ojson by_kind = ojson::object();
            ojson kinds = ojson::array();
            for (const auto& k : kBundledImageKinds) {
                by_kind[std::string(k.kind)] = ojson::array();
                kinds.push_back({{"kind", std::string(k.kind)},
                                 {"display_name", std::string(k.display_name)}});
            }
            for (const auto& image : bundled_images(resolver_cfg.launch.extension_resolver)) {
                by_kind[image.kind].push_back(ojson{
                    {"image", image.image},
                    {"display_name", image.display_name},
                    {"size_bytes", image.size_bytes},
                    {"extension", image.extension}});
            }
            section_for[PresetKey::Extensions] = ojson{{"type", "extensions"},
                                                       {"attachment_points", attachment_points},
                                                       {"catalogue", catalogue},
                                                       {"bundled_images", by_kind},
                                                       {"bundled_image_kinds", kinds}};
        }

        ojson sections = ojson::array();
        for (const auto& info : kPresetKeys) {
            if (!describes(info.key)) continue;
            if (auto it = section_for.find(info.key); it != section_for.end()) {
                // Each section names its key as a user calls it, after its type.
                ojson section{{"type", it->second.at("type")}, {"label", std::string(info.label)}};
                for (auto& [key, value] : it->second.items()) {
                    if (key != "type") section[key] = std::move(value);
                }
                sections.push_back(std::move(section));
            }
        }
        output["sections"] = sections;

        std::cout << output.dump(2) << "\n";
        return ExitCode::OK;
    }

private:
    // The keyboard links byte as a preset writes it, which is the byte the
    // machine reads: the eight start-up option links on the keyboard circuit
    // board (SW2, "START UP OPTIONS", in the Advanced User Guide's Appendix J),
    // Link 1 being bit 7 and Link 8 bit 0. A set bit is an open link, a clear
    // bit a made one. screen_mode and auto_boot write bits 0-2 and 3 of
    // `default`; the bit meanings are OSBYTE &FF's.
    static nlohmann::ordered_json startup_links_schema() {
        using ojson = nlohmann::ordered_json;
        struct LinkBit {
            int bit;
            const char* label;
            const char* description;
        };
        static constexpr LinkBit kBits[] = {
            {7, "Filing system",
             "The DNFS ROM starts in the network filing system when this link is made "
             "and in the disc filing system when it is open; the MOS does not read it, "
             "and other ROMs may."},
            {6, "Not used",
             "The MOS does not use this link; it is reserved for applications, which "
             "may read it."},
            {5, "Disc timing",
             "With link 4, sets the disc drive step and settle times; the times depend "
             "on the disc controller and the filing system ROM fitted."},
            {4, "Disc timing",
             "With link 3, sets the disc drive step and settle times; the times depend "
             "on the disc controller and the filing system ROM fitted."},
            {3, "SHIFT+BREAK action",
             "When this link is made, a reset or BREAK boots the disc and SHIFT+reset or "
             "SHIFT+BREAK does not; when it is open, SHIFT+reset or SHIFT+BREAK boots as "
             "usual."},
            {2, "Screen mode bit 2",
             "Bit 2 of the screen mode the MOS selects at power-up and after BREAK."},
            {1, "Screen mode bit 1",
             "Bit 1 of the screen mode the MOS selects at power-up and after BREAK."},
            {0, "Screen mode bit 0",
             "Bit 0 of the screen mode the MOS selects at power-up and after BREAK."},
        };
        ojson bits = ojson::array();
        for (const auto& b : kBits) {
            bits.push_back(ojson{{"bit", b.bit},
                                 {"link", "Link " + std::to_string(8 - b.bit)},
                                 {"label", b.label},
                                 {"description", b.description}});
        }
        return ojson{{"min", 0},
                     {"max", 255},
                     {"default", 0xFF},
                     {"excludes", ojson::array({"screen_mode", "auto_boot"})},
                     {"link_made_when", "clear"},
                     {"screen_mode_bits", ojson::array({0, 1, 2})},
                     {"auto_boot_bit", 3},
                     {"auto_boot_true_when", "clear"},
                     {"bits", bits}};
    }

    // Whether a preset key has a section here: the machine settings do, the
    // preset's own descriptive keys do not.
    static bool describes(PresetKey key) {
        switch (key) {
            case PresetKey::Speed:
            case PresetKey::Startup:
            case PresetKey::Nvram:
            case PresetKey::MosImageUri:
            case PresetKey::Storage:
            case PresetKey::SidewaysBank:
            case PresetKey::Econet:
            case PresetKey::Extensions:
            case PresetKey::Library:
                return true;
            case PresetKey::Model:
            case PresetKey::Name:
            case PresetKey::ReleaseDate:
            case PresetKey::Description:
            case PresetKey::Base:
            case PresetKey::MachineDescription:
            case PresetKey::ThumbnailCaptureDelaySeconds:
            case PresetKey::AutoBoot:
                return false;
        }
        return false;
    }
};

// ListPresets subcommand - list available presets for this model
template<typename MachineType>
class ListPresetsSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "list-presets"; }
    std::string_view description() const override { return "List available presets for this model, or every model"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name
                  << " [--format pretty|tsv|jsonl] list-presets [--all-models] [--json]\n"
                  << "\n"
                  << "Lists presets compatible with this machine model, or with --all-models\n"
                  << "every model's. The output format follows the global --format option\n"
                  << "(pretty on a terminal, tsv when piped); rows carry the preset id, name\n"
                  << "and source (system or user), and whether it is a base preset, the\n"
                  << "plainest machine of its model ([base] in the pretty form). A jsonl row\n"
                  << "also carries what the preset gives of model, machine_description,\n"
                  << "description and release_date, its filepath, whether it has a thumbnail\n"
                  << "(show-preset --thumbnail), its facets, the values a catalogue filters\n"
                  << "by (see describe-facets), and keywords, other words a search finds it by.\n"
                  << "A preset with no name is called by its model's display name.\n"
                  << "\n"
                  << "Options:\n"
                  << "  --all-models  List the presets for every model\n"
                  << "  --json        Same as --format jsonl\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        using Memory = typename MachineType::Memory;

        // Handle --help
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Parse subcommand options
        bool json_output = false;
        bool all_models = false;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (arg == "--json") {
                json_output = true;
            } else if (arg == "--all-models") {
                all_models = true;
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }

        // Collect the stored presets, system then user: this model's (and
        // those naming none), or with --all-models every model's.
        struct PresetEntry {
            std::string id;
            std::string name;
            std::string source;  // "system" or "user"
            std::optional<std::string> model;
            std::optional<std::string> machine_description;
            std::optional<std::string> description;
            std::optional<std::string> release_date;
            std::filesystem::path filepath;
            bool thumbnail = false;
            bool base = false;
            nlohmann::ordered_json facets;
            nlohmann::ordered_json keywords;
        };
        // The extensions' manifests, for the facets.
        ServerConfig<MachineType> resolver_cfg;
        if (auto err = populate_extension_resolver(argv[0], {}, resolver_cfg)) {
            return *err;
        }
        const auto& resolver = resolver_cfg.launch.extension_resolver;
        const auto* own_model = beebium::machine_models::find(Memory::MACHINE_TYPE);
        std::vector<PresetEntry> system_presets;
        std::vector<PresetEntry> user_presets;
        for (const auto& entry : PresetPaths::enumerate()) {
            std::string open_error;
            auto source = PresetSource::open(entry.filepath, open_error);
            if (!source) continue;
            auto result = load_preset(*source);
            if (!result) continue;
            const PresetConfig& preset = *result.config;
            if (!all_models && preset.model && *preset.model != Memory::MACHINE_TYPE) {
                continue;  // Skip presets for other models
            }
            const bool system = entry.origin == PresetPaths::Origin::System;
            // A preset naming no model is for this executable's.
            const auto* model = preset.model ? beebium::machine_models::find(*preset.model) : nullptr;
            (system ? system_presets : user_presets)
                .push_back({entry.id, preset_display_name<Memory>(preset),
                            system ? "system" : "user", preset.model, preset.machine_description,
                            preset.description, preset.release_date, entry.filepath,
                            PresetPaths::find_thumbnail(*source).has_value(), preset.base,
                            preset_facets(preset, model ? *model : *own_model, resolver),
                            preset_keywords(preset, model ? *model : *own_model, resolver)});
        }

        OutputFormat format = json_output ? OutputFormat::Jsonl
                                          : resolve_output_format(global.output_format);

        switch (format) {
            case OutputFormat::Pretty: {
                // The id column is as wide as the longest id plus a two-space gap.
                size_t id_width = 0;
                for (const auto* presets : {&system_presets, &user_presets}) {
                    for (const auto& p : *presets) {
                        id_width = std::max(id_width, p.id.size());
                    }
                }
                id_width += 2;
                auto print_section = [&](std::string_view heading,
                                         const std::vector<PresetEntry>& presets) {
                    std::cout << heading << "\n";
                    if (presets.empty()) {
                        std::cout << "  (none)\n";
                        return;
                    }
                    for (const auto& p : presets) {
                        std::cout << "  " << p.id << std::string(id_width - p.id.size(), ' ')
                                  << p.name << (p.base ? "  [base]" : "") << "\n";
                    }
                };
                print_section("Built-in presets:", system_presets);
                std::cout << "\n";
                print_section("User presets:", user_presets);
                break;
            }

            case OutputFormat::Tsv:
                std::cout << "id\tname\tsource\tbase\n";
                for (const auto* presets : {&system_presets, &user_presets}) {
                    for (const auto& p : *presets) {
                        std::cout << p.id << "\t" << p.name << "\t" << p.source << "\t"
                                  << (p.base ? "true" : "false") << "\n";
                    }
                }
                break;

            case OutputFormat::Jsonl:
                for (const auto* presets : {&system_presets, &user_presets}) {
                    for (const auto& p : *presets) {
                        // Fields in a fixed order; one with no value is omitted.
                        nlohmann::ordered_json row{
                            {"id", p.id}, {"name", p.name}, {"source", p.source}};
                        for (const auto& [key, value] :
                             {std::pair{"model", &p.model}, {"machine_description", &p.machine_description},
                              {"description", &p.description},
                              {"release_date", &p.release_date}}) {
                            if (*value) row[key] = **value;
                        }
                        row["filepath"] = p.filepath.string();
                        row["thumbnail"] = p.thumbnail;
                        row["base"] = p.base;
                        row["facets"] = p.facets;
                        row["keywords"] = p.keywords;
                        std::cout << row.dump() << "\n";
                    }
                }
                break;

            case OutputFormat::Auto:
                // Should not reach here after resolve_output_format
                break;
        }

        return ExitCode::OK;
    }
};

// DescribeFacets subcommand - the facets a preset catalogue filters by, in
// display order, each with its key, label and kind. The values are in the
// list-presets rows' facets.
template<typename MachineType>
class DescribeFacetsSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "describe-facets"; }
    std::string_view description() const override {
        return "List the facets a preset catalogue filters by";
    }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name
                  << " [--format pretty|tsv|jsonl] describe-facets [--json]\n"
                  << "\n"
                  << "Lists the facets a preset catalogue filters by, in display order: each\n"
                  << "facet's key, its label and its kind. An exclusive facet gives every preset\n"
                  << "one value, a set facet any number. Each list-presets row carries its\n"
                  << "values under \"facets\", by key. The output format follows the global\n"
                  << "--format option, as list-presets does.\n"
                  << "\n"
                  << "Options:\n"
                  << "  --json        Same as --format jsonl\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }
        bool json_output = false;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (arg == "--json") {
                json_output = true;
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }

        switch (json_output ? OutputFormat::Jsonl : resolve_output_format(global.output_format)) {
            case OutputFormat::Pretty: {
                std::size_t key_width = 0;
                std::size_t label_width = 0;
                for (const auto& facet : kPresetFacets) {
                    key_width = std::max(key_width, facet.key.size());
                    label_width = std::max(label_width, facet.label.size());
                }
                for (const auto& facet : kPresetFacets) {
                    std::cout << facet.key << std::string(key_width + 2 - facet.key.size(), ' ')
                              << facet.label
                              << std::string(label_width + 2 - facet.label.size(), ' ')
                              << facet.kind_name() << "\n";
                }
                break;
            }
            case OutputFormat::Tsv:
                std::cout << "key\tlabel\tkind\n";
                for (const auto& facet : kPresetFacets) {
                    std::cout << facet.key << "\t" << facet.label << "\t" << facet.kind_name()
                              << "\n";
                }
                break;
            case OutputFormat::Jsonl:
                for (const auto& facet : kPresetFacets) {
                    nlohmann::ordered_json row{{"key", facet.key},
                                               {"label", facet.label},
                                               {"kind", facet.kind_name()}};
                    std::cout << row.dump() << "\n";
                }
                break;
            case OutputFormat::Auto:
                break;
        }
        return ExitCode::OK;
    }
};

// ShowPreset subcommand - output preset file contents
template<typename MachineType>
class ShowPresetSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "show-preset"; }
    std::string_view description() const override { return "Output preset file contents"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " show-preset <id-or-path>\n"
                  << "       " << program_name
                  << " show-preset <id-or-path> --thumbnail --output <filepath>\n"
                  << "\n"
                  << "Outputs the JSON contents of a preset: a preset file or directory, or\n"
                  << "the system or user preset with that id. Works on any model's preset.\n"
                  << "\n"
                  << "Options:\n"
                  << "  --thumbnail        Write the preset's thumbnail (PNG) instead; a\n"
                  << "                     preset without one is an error, and nothing is\n"
                  << "                     written\n"
                  << "  --output <path>    Where to write the thumbnail (required with\n"
                  << "                     --thumbnail)\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        // Handle --help
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Parse subcommand options
        std::string preset_arg;
        bool thumbnail = false;
        std::filesystem::path output_filepath;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (arg == "--thumbnail") {
                thumbnail = true;
            } else if (arg == "--output" || arg == "-o") {
                if (i + 1 >= argc) {
                    std::cerr << "Error: --output requires a path\n";
                    help(argv[0]);
                    return ExitCode::USAGE;
                }
                output_filepath = argv[++i];
            } else if (!arg.empty() && arg[0] != '-') {
                if (preset_arg.empty()) {
                    preset_arg = std::string(arg);
                } else {
                    std::cerr << "Too many arguments\n";
                    help(argv[0]);
                    return ExitCode::USAGE;
                }
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }

        if (preset_arg.empty()) {
            std::cerr << "Error: preset ID or path required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }
        if (thumbnail != !output_filepath.empty()) {
            std::cerr << "Error: --thumbnail and --output go together\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        std::string open_error;
        auto source = PresetPaths::open(preset_arg, open_error);
        if (!source) {
            std::cerr << "Error: " << open_error << "\n";
            return ExitCode::NOINPUT;
        }

        if (thumbnail) {
            const auto thumbnail_filepath = PresetPaths::find_thumbnail(*source);
            if (!thumbnail_filepath) {
                std::cerr << "Error: preset " << preset_arg << " has no thumbnail\n";
                return ExitCode::NOINPUT;
            }
            try {
                source->container().copy_file(*thumbnail_filepath, output_filepath);
            } catch (const std::exception& e) {
                std::cerr << "Error: cannot write thumbnail: " << output_filepath.string()
                          << " (" << e.what() << ")\n";
                return ExitCode::IOERR;
            }
            return ExitCode::OK;
        }

        // The document as stored
        std::cout << source->document_text();
        return ExitCode::OK;
    }
};

// CreatePreset subcommand - create a new preset
// The descriptive fields of a preset made from `config`: `name`, and the
// other fields as given or, when not, as the preset the configuration was
// read from (its --preset) gives them.
template<typename MachineType>
PresetDocumentHeader recorded_preset_header(const ServerConfig<MachineType>& config,
                                            std::string name, std::string description,
                                            std::string release_date) {
    std::optional<PresetConfig> source;
    if (config.launch.preset) {
        auto loaded = load_preset(*config.launch.preset);
        if (loaded) source = std::move(*loaded.config);
    }
    if (name.empty() && source) name = source->name;
    if (description.empty() && source && source->description) description = *source->description;
    if (release_date.empty() && source && source->release_date) release_date = *source->release_date;
    return {std::move(name), std::move(description), std::move(release_date),
            source ? source->thumbnail_capture_delay_seconds : std::nullopt,
            source && source->base};
}

// The document of a preset recording `machine`, read through `config`'s
// extensions and from the preset `config` was read from, under `header`:
// what was given, and no more, with references to files that preset holds
// named as within it. nullopt, with `error`, when it cannot be made.
template<typename MachineType>
std::optional<nlohmann::ordered_json> recorded_preset_document(
    const ServerConfig<MachineType>& config, const MachineDescription& machine,
    const PresetDocumentHeader& header, std::string& error) {
    auto document = preset_document<MachineType>(machine, config.launch.extension_resolver,
                                                 header, DocumentKeys::Given, error);
    if (!document) return std::nullopt;
    nlohmann::ordered_json document_out = *document;
    if (config.launch.preset && config.launch.preset->form() != PresetSource::Form::File) {
        make_references_relative(document_out, config.launch.preset->container());
    }
    return document_out;
}

// The members of a preset's own library, library/<file>, read from the
// directory `library_dirpath`: every sidecar there and the payloads they
// name, each item checked as the server reads one. False, with `error` a
// sentence, when the directory cannot be read or an item is not sound.
inline bool read_preset_library_members(const std::filesystem::path& library_dirpath,
                                        std::vector<beebium::zip::ZipMember>& members,
                                        std::string& error) {
    std::error_code ec;
    if (!std::filesystem::is_directory(library_dirpath, ec)) {
        error = "The library " + library_dirpath.string() + " is not a directory.";
        return false;
    }
    std::ostringstream complaints;
    const auto items = read_machine_library_dirpath(library_dirpath, complaints);
    if (!complaints.str().empty()) {
        // The first complaint, as this command's: "Warning: the library item
        // X is not listed, because ..." says what is wrong with X.
        auto line = complaints.str().substr(0, complaints.str().find('\n'));
        const std::string_view prefix = "Warning: the library item ";
        const std::string_view listed = " is not listed, ";
        if (line.starts_with(prefix)) line.replace(0, prefix.size(), "The library item ");
        if (const auto at = line.find(listed); at != std::string::npos) {
            line.replace(at, listed.size(), " cannot be carried, ");
        }
        error = line;
        return false;
    }
    const std::string prefix = std::string(PRESET_LIBRARY_DIRNAME) + "/";
    auto add = [&](const std::filesystem::path& filepath) {
        std::ifstream in(filepath, std::ios::binary);
        members.push_back({prefix + filepath.filename().string(),
                           std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {})});
    };
    for (const auto& item : items) {
        add(library_dirpath / (item.id + ".json"));
        if (item.is_set()) {
            for (const auto& part : item.parts) add(part.payload_filepath);
        } else {
            add(item.payload_filepath);
        }
    }
    return true;
}

// Every file the preset `config` was read from holds beside its document,
// named as it names them (its thumbnail too when `with_thumbnail`); none for
// a lone file or no preset. Throws when one cannot be read.
template<typename MachineType>
std::vector<zip::ZipMember> carried_preset_members(const ServerConfig<MachineType>& config,
                                                   bool with_thumbnail) {
    std::vector<zip::ZipMember> members;
    if (!config.launch.preset || config.launch.preset->form() == PresetSource::Form::File) {
        return members;
    }
    // A machine's working copies of its library's items are its own, never
    // a preset's.
    const std::string working_copies_prefix = std::string(PRESET_LIBRARY_DIRNAME) + "/" +
                                              std::string(LIBRARY_WORKING_COPIES_DIRNAME) + "/";
    // Nor is anything else a saved machine's directory holds of its own: its
    // identity, and what its batteries keep, which its configuration is read
    // from (ServerConfig::saved_nvram).
    const bool saved_machine =
        config.launch.preset->container().has_file(config.launch.preset->container().dirpath() /
                                                   machine_layout::RECORD_FILENAME);
    for (auto& member : preset_members(*config.launch.preset)) {
        if (saved_machine && member.name != PresetSource::THUMBNAIL_FILENAME) {
            const auto top = *std::filesystem::path(member.name).begin();
            if (top != machine_layout::LIBRARY_DIRNAME && machine_layout::is_core_entry(top)) {
                continue;
            }
        }
        if (member.name == PresetSource::DOCUMENT_FILENAME ||
            (!with_thumbnail && member.name == PresetSource::THUMBNAIL_FILENAME) ||
            member.name.starts_with(working_copies_prefix)) {
            continue;
        }
        members.push_back(std::move(member));
    }
    return members;
}

// The files of a preset recording the machine `config` describes, under
// `header`: its document (recorded_preset_document) and the files the preset
// it was read from carries (carried_preset_members). nullopt, with `error`
// and `exit_code`, when the document cannot be made or the source cannot be
// read.
template<typename MachineType>
std::optional<std::vector<zip::ZipMember>> recorded_preset_members(
    const ServerConfig<MachineType>& config, const nlohmann::ordered_json& document,
    bool with_thumbnail, std::string& error, int& exit_code) {
    auto members = preset_members(document.dump(2) + "\n");
    try {
        for (auto& member : carried_preset_members(config, with_thumbnail)) {
            members.push_back(std::move(member));
        }
    } catch (const std::exception& e) {
        error = std::string("cannot read the source preset: ") + e.what();
        exit_code = ExitCode::IOERR;
        return std::nullopt;
    }
    return members;
}

template<typename MachineType>
class CreatePresetSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "create-preset"; }
    std::string_view description() const override { return "Create a new preset"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " create-preset --name <name> [options]\n"
                  << "\n"
                  << "Creates a new preset for this machine model, recording the machine the\n"
                  << "options describe. The options are parsed exactly as 'start' parses them,\n"
                  << "and only what is given is recorded: a default stays a default.\n"
                  << "\n"
                  << "Preset options:\n"
                  << "  --name <name>         Display name for the preset (required)\n"
                  << "  --description <text>  Short one-line description shown in the picker\n"
                  << "  --release-date <date> Release date (YYYY, YYYY-MM, or YYYY-MM-DD)\n"
                  << "  --base                Mark it a base preset, the plainest machine of its\n"
                  << "                        model, for a picker to list first; a copy made with\n"
                  << "                        --from keeps its source's mark\n"
                  << "  --from <id|path>      Source preset: the baseline the machine options\n"
                  << "                        override, as 'start --preset' does; the files it\n"
                  << "                        holds beside its document (not its thumbnail)\n"
                  << "                        come with it\n"
                  << "  --output <path>       Write to this path instead of the user directory\n"
                  << "  --unpack              With --output, write a directory laid out as the\n"
                  << "                        archive is, for editing\n"
                  << "  --library <dirpath>   The preset's own library: the items in <dirpath>,\n"
                  << "                        each a payload beside its sidecar as in the\n"
                  << "                        built-in library, carried as library/ in place\n"
                  << "                        of any the --from preset has. The drives and\n"
                  << "                        the deck may name them by id\n"
                  << "\n"
                  << "Machine options, as for 'start' (see 'start --help'):\n"
                  << "  --machine-description, --speed, --screen-mode, --auto-boot, --links,\n"
                  << "  --configure and --nvram-byte (recorded as nvram), --mos,\n"
                  << "  --language-rom (recorded as the model's language slot), --fdc,\n"
                  << "  --floppy (a relative path is taken from the working directory),\n"
                  << "  --sideways, --station, --hide-builtin-library, and --<extension>\n"
                  << "  [k=v:...] for any extension (an Econet transport such as --aun is\n"
                  << "  recorded as the station's).\n"
                  << "Options that configure the launch rather than the machine (--port,\n"
                  << "--wait, --advertise, ...) and those with no preset form\n"
                  << "(--write-protect, --hide, --motherboard-link, a board RTC) are refused.\n"
                  << "\n"
                  << "The preset is written as a .beebium-preset zip archive holding\n"
                  << "preset.json. The preset ID is derived by slugifying the name.\n"
                  << "Outputs the created preset ID (or path if --output used).\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Separate the preset's own options from the machine options, which
        // go to parse_start_arguments as `start` would receive them (with
        // --from as its --preset), but MachineOnly: an option that configures
        // the launch or the board, which a preset cannot record, is refused.
        std::string preset_name;
        std::string preset_description;
        std::string release_date;
        std::string output_filepath;
        std::optional<std::filesystem::path> library_dirpath;
        bool unpack = false;
        bool base = false;
        std::vector<std::string> machine_args{argv[0]};
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (arg == "--name" && i + 1 < argc) {
                preset_name = argv[++i];
            } else if (arg == "--description" && i + 1 < argc) {
                preset_description = argv[++i];
            } else if (arg == "--release-date" && i + 1 < argc) {
                release_date = argv[++i];
            } else if (arg == "--output" && i + 1 < argc) {
                output_filepath = argv[++i];
            } else if (arg == "--unpack") {
                unpack = true;
            } else if (arg == "--base") {
                base = true;
            } else if (arg == "--library" && i + 1 < argc) {
                library_dirpath = std::filesystem::path(argv[++i]);
            } else if (arg == "--from" && i + 1 < argc) {
                machine_args.push_back("--preset");
                machine_args.push_back(argv[++i]);
            } else {
                machine_args.push_back(std::move(arg));
            }
        }
        if (preset_name.empty()) {
            std::cerr << "Error: --name is required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }
        if (unpack && output_filepath.empty()) {
            std::cerr << "Error: --unpack requires --output\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        ServerConfig<MachineType> config;
        {
            std::vector<char*> machine_argv;
            for (auto& a : machine_args) machine_argv.push_back(a.data());
            machine_argv.push_back(nullptr);
            if (auto exit_code = parse_start_arguments<MachineType>(
                    static_cast<int>(machine_args.size()), machine_argv.data(), 1, config,
                    StartOptionScope::MachineOnly)) {
                return *exit_code;
            }
        }
        if (auto err = validate_config(config)) {
            std::cerr << "Error: " << *err << "\n";
            return ExitCode::USAGE;
        }
        // The preset's own library: the one --library gives, checked item by
        // item, or the one the --from preset carries.
        std::vector<beebium::zip::ZipMember> library_members;
        if (library_dirpath) {
            std::string library_error;
            if (!read_preset_library_members(*library_dirpath, library_members, library_error)) {
                std::cerr << "Error: " << library_error << "\n";
                return ExitCode::DATAERR;
            }
        }
        std::optional<ReferenceContainer> library_container;
        if (config.launch.preset) library_container.emplace(config.launch.preset->container());
        auto is_own = [&](const std::string& reference) {
            if (library_dirpath) {
                std::error_code ec;
                return is_bare_reference(reference) &&
                       std::filesystem::is_regular_file(*library_dirpath / (reference + ".json"),
                                                        ec);
            }
            return is_preset_library_id(library_container ? &*library_container : nullptr,
                                        reference);
        };
        std::vector<std::string> disc_references;
        for (const auto& reference : config.machine.floppy_filepaths) {
            if (!is_own(reference)) disc_references.push_back(reference);
        }
        if (auto err = preset_library_disc_error(disc_references)) {
            std::cerr << "Error: " << *err << "\n";
            return ExitCode::USAGE;
        }
        if (!is_own(config.machine.tape_filepath)) {
            if (auto err = preset_library_tape_error(config.machine.tape_filepath)) {
                std::cerr << "Error: " << *err << "\n";
                return ExitCode::USAGE;
            }
        }

        // Determine output path
        std::filesystem::path target_filepath;
        std::string preset_id;

        if (!output_filepath.empty()) {
            target_filepath = output_filepath;
            // For --output, just output the path
            preset_id = output_filepath;
        } else {
            // Create in user presets directory
            if (!PresetPaths::ensure_user_presets_dirpath_exists()) {
                std::cerr << "Error: cannot create user presets directory\n";
                return ExitCode::IOERR;
            }

            // Generate unique ID
            preset_id = PresetPaths::generate_unique_preset_id(PresetPaths::slugify(preset_name));
            target_filepath = PresetPaths::user_filepath_for(preset_id);
        }

        // Never over the source itself: the result is another preset.
        if (config.launch.preset && config.launch.preset->is_at(target_filepath)) {
            std::cerr << "Error: --output names the preset being read: "
                      << target_filepath.string() << "; write the new preset elsewhere\n";
            return ExitCode::USAGE;
        }

        // The document, and what the source preset holds beside its own (its
        // machine settings arrived through parse_start_arguments, its
        // descriptive fields are the copy's baseline).
        std::string members_error;
        int members_exit_code = ExitCode::OK;
        auto header =
            recorded_preset_header(config, preset_name, preset_description, release_date);
        header.base = header.base || base;
        const auto document =
            recorded_preset_document(config, config.machine, header, members_error);
        if (!document) {
            std::cerr << "Error: " << members_error << "\n";
            return ExitCode::USAGE;
        }
        auto members = recorded_preset_members(config, *document, /*with_thumbnail=*/false,
                                               members_error, members_exit_code);
        if (!members) {
            std::cerr << "Error: " << members_error << "\n";
            return members_exit_code;
        }
        if (library_dirpath) {
            const std::string prefix = std::string(PRESET_LIBRARY_DIRNAME) + "/";
            std::erase_if(*members, [&](const auto& m) { return m.name.starts_with(prefix); });
            for (auto& member : library_members) members->push_back(std::move(member));
        }
        const auto store_error = unpack ? write_preset_directory(*members, target_filepath)
                                        : write_preset(std::move(*members), target_filepath);
        if (!store_error.empty()) {
            std::cerr << "Error: " << store_error << "\n";
            return ExitCode::IOERR;
        }

        // Output the created preset ID (or path)
        std::cout << preset_id << "\n";
        return ExitCode::OK;
    }
};

// ResolvePreset subcommand - load a preset exactly as `start` would and print
// the machine it describes, with every key filled in
template<typename MachineType>
class ResolvePresetSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "resolve-preset"; }
    std::string_view description() const override {
        return "Print a preset as start would load it, with every key filled in";
    }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " resolve-preset <id|filepath> [--json]\n"
                  << "\n"
                  << "Loads a preset the way 'start --preset' does -- the same loader, the same\n"
                  << "extension normalisation and validation, including each extension plugin's\n"
                  << "own check of its configuration -- without building a machine, and\n"
                  << "prints the machine it describes as a preset document in which every key\n"
                  << "is present: defaults filled in, relative paths resolved, the model's\n"
                  << "default ROMs as explicit sideways slots, and every extension parameter\n"
                  << "given (each extension also lists its attaches_to points).\n"
                  << "\n"
                  << "Without --json, the document goes to stdout and any diagnostics to stderr.\n"
                  << "With --json, stdout is one object:\n"
                  << "  {\"preset\": <document, or null if none could be loaded>,\n"
                  << "   \"diagnostics\": [{\"severity\": \"error\"|\"warning\",\n"
                  << "                    \"path\": <JSON pointer into the preset>,\n"
                  << "                    \"location\": <where that is, as a user calls it>,\n"
                  << "                    \"message\": <text>}, ...]}\n"
                  << "\n"
                  << "Exits 0 when there are no errors, 66 when the preset cannot be found or\n"
                  << "read, and 78 when it does not describe a valid machine for this model.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        std::string preset_arg;
        bool json_output = false;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (arg == "--json") {
                json_output = true;
            } else if (!arg.empty() && arg[0] != '-' && preset_arg.empty()) {
                preset_arg = std::string(arg);
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }
        if (preset_arg.empty()) {
            std::cerr << "Error: a preset id or file path is required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        std::vector<Diagnostic> diagnostics;
        auto error = [&](std::string path, std::string message) {
            diagnostics.push_back({std::move(path), std::move(message)});
        };
        auto warning = [&](std::string path, std::string message) {
            diagnostics.push_back(
                {std::move(path), std::move(message), Diagnostic::Severity::Warning});
        };

        std::optional<nlohmann::ordered_json> document;
        PresetLocations locations;
        int exit_code = resolve(argv[0], preset_arg, document, locations, error, warning);

        if (json_output) {
            nlohmann::ordered_json out;
            out["preset"] = document ? *document : nlohmann::ordered_json(nullptr);
            out["diagnostics"] = nlohmann::ordered_json::array();
            for (const auto& d : diagnostics) {
                out["diagnostics"].push_back({{"severity", std::string(d.severity_name())},
                                              {"path", d.path},
                                              {"location", locations.describe(d.path)},
                                              {"message", d.message}});
            }
            std::cout << out.dump(2) << "\n";
        } else {
            if (document) {
                std::cout << document->dump(2) << "\n";
            }
            for (const auto& d : diagnostics) {
                std::cerr << (d.is_error() ? "Error: " : "Warning: ");
                if (!d.path.empty()) std::cerr << d.path << ": ";
                std::cerr << d.message << "\n";
            }
        }
        return exit_code;
    }

private:
    // What the preset's entries are called, as far as resolving got: enough
    // to say where a diagnostic's path is in the words the schema uses.
    struct PresetLocations {
        std::vector<int> sideways_slots;                  // slot of sideways_bank.slots[i]
        std::map<std::string, std::string> instance_names;  // preset pointer -> name

        // Where `path` is, as a user calls it: the extension or transport
        // instance it is in, the floppy drive or sideways slot, else the
        // top-level key's label; empty for the whole document.
        std::string describe(const std::string& path) const {
            if (path.empty()) return {};
            std::vector<std::string> parts;
            for (std::size_t start = 1; start <= path.size();) {
                const auto end = std::min(path.find('/', start), path.size());
                parts.push_back(path.substr(start, end - start));
                start = end + 1;
            }
            auto index = [&](std::size_t i) -> std::optional<std::size_t> {
                if (i >= parts.size() || parts[i].empty() ||
                    parts[i].find_first_not_of("0123456789") != std::string::npos) {
                    return std::nullopt;
                }
                return std::stoul(parts[i]);
            };
            for (const auto& [pointer, name] : instance_names) {
                if (path == pointer || path.starts_with(pointer + "/")) return name;
            }
            if (parts[0] == "storage" && parts.size() > 1 && parts[1] == "floppy_drives") {
                if (auto drive = index(2)) return floppy_drive_label(*drive);
            }
            if (parts[0] == "storage" && parts.size() > 1 && parts[1] == "cassette") {
                return cassette_label();
            }
            if (parts[0] == "sideways_bank" && parts.size() > 1 && parts[1] == "slots") {
                if (auto i = index(2); i && *i < sideways_slots.size()) {
                    return sideways_slot_label(sideways_slots[*i]);
                }
            }
            return preset_key_label(parts[0]);
        }
    };

    template<typename Error, typename Warning>
    static int resolve(const char* argv0, const std::string& preset_arg,
                       std::optional<nlohmann::ordered_json>& document,
                       PresetLocations& locations, Error error, Warning warning) {
        using Memory = typename MachineType::Memory;

        // Find and load the preset as `start --preset` does.
        std::string open_error;
        auto source = PresetPaths::open(preset_arg, open_error);
        if (!source) {
            error("", open_error);
            return ExitCode::NOINPUT;
        }
        auto loaded = load_preset(*source);
        for (const auto& w : loaded.warnings()) {
            warning(w.path, w.message);
        }
        if (!loaded) {
            for (const auto& e : loaded.errors()) error(e.path, e.message);
            return loaded.unreadable ? ExitCode::NOINPUT : ExitCode::CONFIG;
        }
        const PresetConfig& preset = *loaded.config;
        for (const auto& slot : preset.sideways) locations.sideways_slots.push_back(slot.slot);
        if (auto err = preset_model_error<Memory>(preset)) {
            error("/model", *err);
            return ExitCode::CONFIG;
        }

        // Build the configuration exactly as parse_start_arguments does with
        // no other arguments.
        ServerConfig<MachineType> config;
        config.launch.preset = std::move(*source);
        apply_preset(config, preset);
        if (auto err = populate_extension_resolver(argv0, {}, config)) {
            error("", "cannot scan the extension directories");
            return *err;
        }
        // Each extension instance from the preset, and its transport, by the
        // name its manifest gives it.
        for (const auto& inst : config.machine.extension_instances) {
            if (!inst.from_preset || inst.preset_pointer.empty()) continue;
            const auto* m = config.launch.extension_resolver.find_by_name(inst.name);
            locations.instance_names[inst.preset_pointer] =
                m && !m->display_name.empty() ? m->display_name : inst.name;
        }
        bool failed = false;
        for (const auto& d : fold_in_preset(config)) {
            if (d.is_error()) {
                error(d.path, d.message);
                failed = true;
            } else {
                warning(d.path, d.message);
            }
        }
        if (auto err = validate_startup_links(config)) {
            error("/startup", *err);
            failed = true;
        }
        if (auto err = validate_sideways_slots(config)) {
            // Locate it at the preset's slot entry for the request at fault.
            std::string path = "/sideways_bank";
            if (err->index) {
                const auto slot = config.machine.sideways_configs[*err->index].slot;
                for (std::size_t i = 0; i < preset.sideways.size(); ++i) {
                    if (preset.sideways[i].slot == slot) {
                        path = "/sideways_bank/slots/" + std::to_string(i);
                    }
                }
            }
            error(path, err->message);
            failed = true;
        }
        if constexpr (HasDiscControllerSocket<Memory>) {
            if (!config.machine.fdc_type.empty() && config.machine.fdc_type != "none" &&
                !DiscControllerRegistry::find(config.machine.fdc_type)) {
                error("/storage/fdc_socket/id",
                      "unknown disc controller '" + config.machine.fdc_type + "' (see list-fdcs)");
                failed = true;
            }
        } else if (!config.machine.fdc_type.empty()) {
            warning("/storage/fdc_socket/id",
                    "ignored: this model has a built-in disc controller");
        }
        apply_rom_defaults(config);
        if (check_bundled_images_exist(config, error, warning)) failed = true;
        check_roms_exist(config, preset, warning);
        check_dfs_controllers(config, preset, warning);
        check_floppies_exist(config, warning);
        check_tape_exists(config, warning);

        std::string write_error;
        document = preset_document<MachineType>(
            config.machine, config.launch.extension_resolver,
            PresetDocumentHeader{preset_display_name<Memory>(preset), preset.description,
                                 preset.release_date,
                                 preset.thumbnail_capture_delay_seconds, preset.base},
            DocumentKeys::Every, write_error);
        if (!document) {
            error("/econet", write_error);
            return ExitCode::CONFIG;
        }
        return failed ? ExitCode::CONFIG : ExitCode::OK;
    }

    // A ROM the machine would load but that cannot be found is reported, not
    // fatal: the ROM directory may differ where the preset is launched.
    template<typename Warning>
    static void check_roms_exist(const ServerConfig<MachineType>& config,
                                 const PresetConfig& preset, Warning warning) {
        auto check = [&](const std::string& path, const std::string& rom) {
            try {
                (void)RomPaths::find_rom(rom, config.launch.reference_container());
            } catch (const std::exception& e) {
                warning(path, e.what());
            }
        };
        check(preset.mos_image_uri ? "/mos_image_uri" : "", config.machine.mos_filepath);
        for (const auto& [slot, image] : config.machine.rom_slots) {
            if (image == EMPTY_SLOT_MARKER) continue;
            std::string path = sideways_image_path(preset, slot);
            if (image == RAM_SLOT_MARKER) {
                for (const auto& c : config.machine.sideways_configs) {
                    if (c.slot == slot && !c.image_filepath.empty()) {
                        check(path, c.image_filepath);
                    }
                }
                continue;
            }
            check(path, image);
        }
    }

    // A known DFS fitted with the other disc controller (or with none) is
    // reported, not fatal: a DNFS may be fitted for its NFS alone. ROMs that
    // cannot be read are check_roms_exist's to report.
    template<typename Warning>
    static void check_dfs_controllers(const ServerConfig<MachineType>& config,
                                      const PresetConfig& preset, Warning warning) {
        using Memory = typename MachineType::Memory;
        const std::string fitted = fitted_fdc_chip<Memory>(config.machine.fdc_type);
        for (const auto& [slot, image] : config.machine.rom_slots) {
            if (image == EMPTY_SLOT_MARKER || image == RAM_SLOT_MARKER) continue;
            RomPaths::LoadedRom rom;
            try {
                rom = RomPaths::load_rom(image, config.launch.reference_container());
            } catch (const std::exception&) {
                continue;
            }
            const DfsRom* dfs = find_dfs_rom(rom.data);
            if (!dfs) continue;
            if (auto complaint = dfs_controller_mismatch(*dfs, fitted)) {
                warning(sideways_image_path(preset, slot), *complaint);
            }
        }
    }

    // Where the preset names a sideways slot's image, or empty for a slot it
    // leaves to the model's defaults.
    static std::string sideways_image_path(const PresetConfig& preset, uint8_t slot) {
        std::string path;
        for (std::size_t i = 0; i < preset.sideways.size(); ++i) {
            if (preset.sideways[i].slot == slot) {
                path = "/sideways_bank/slots/" + std::to_string(i) + "/image_uri";
            }
        }
        return path;
    }

    // A bare name in a parameter declared bundled must name a ROM its plugin
    // ships, or the launch fails; one in a parameter declaring a media kind (a
    // hard disc) is searched for (see ResourcePaths.hpp), and one found
    // nowhere is a warning, since the launch may see the directories
    // differently.
    template<typename Error, typename Warning>
    static bool check_bundled_images_exist(const ServerConfig<MachineType>& config,
                                           Error error, Warning warning) {
        bool failed = false;
        const auto images = bundled_images(config.launch.extension_resolver);
        const auto container = config.launch.reference_container();
        for (const auto& inst : config.machine.extension_instances) {
            const auto* m = config.launch.extension_resolver.find_by_name(inst.name);
            if (!m) continue;
            for (const auto& p : m->parameters) {
                if (p.bundled.empty() && p.media.empty()) continue;
                auto it = inst.config.find(p.key);
                if (it == inst.config.end() || !is_bare_reference(it->second)) continue;
                const auto path = inst.from_preset ? instance_parameter_pointer(inst, p.key)
                                                   : std::string();
                if (!p.bundled.empty()) {
                    if (!find_bundled_image(images, *m, p, it->second)) {
                        error(path, "'" + it->second + "' is not a ROM " + inst.name + " ships");
                        failed = true;
                    }
                    continue;
                }
                try {
                    (void)resolve_reference(it->second, ResourceKind::Disc, container, {});
                } catch (const std::exception& e) {
                    warning(path, e.what());
                }
            }
        }
        return failed;
    }

    template<typename Warning>
    static void check_floppies_exist(const ServerConfig<MachineType>& config, Warning warning) {
        using Memory = typename MachineType::Memory;
        const auto container = config.launch.reference_container();
        // The drives come with a disc controller (#292): with the socket
        // empty there are none to put a disc in.
        bool no_drives = !HasDiscDrives<Memory>;
        if constexpr (HasDiscControllerSocket<Memory>) {
            no_drives = config.machine.fdc_type.empty() || config.machine.fdc_type == "none";
        }
        for (std::size_t drive = 0; drive < config.machine.floppy_filepaths.size(); ++drive) {
            const auto& uri = config.machine.floppy_filepaths[drive];
            if (uri.empty()) continue;
            const auto path = "/storage/floppy_drives/" + std::to_string(drive) + "/image_uri";
            if (no_drives) {
                warning(path, "ignored: this machine has no disc controller, so it has no drives");
                continue;
            }
            std::filesystem::path filepath;
            if (uri.find("://") != std::string::npos) {
                auto url = beebium::DiscUrl::parse(uri);
                if (!url || !url->is_local()) continue;
                filepath = url->to_filepath();
            } else {
                try {
                    filepath = resolve_reference(uri, ResourceKind::Disc, container, {}).path;
                } catch (const std::exception& e) {
                    warning(path, e.what());
                    continue;
                }
            }
            if (!container.has_file(filepath)) {
                warning(path, "disc image not found: " + filepath.string());
            }
        }
    }

    // The preset's tape, checked as a floppy is: a missing image is a warning.
    // A tape on a model without a cassette interface is ignored, with a
    // warning at the key.
    template<typename Warning>
    static void check_tape_exists(const ServerConfig<MachineType>& config, Warning warning) {
        using Memory = typename MachineType::Memory;
        const auto& uri = config.machine.tape_filepath;
        if (uri.empty()) return;
        const std::string path = "/storage/cassette/image_uri";
        if constexpr (!HasCassette<Memory>) {
            warning(path, "ignored: this model has no cassette interface");
            return;
        } else {
            const auto container = config.launch.reference_container();
            std::filesystem::path filepath;
            if (uri.find("://") != std::string::npos) {
                auto url = beebium::DiscUrl::parse(uri);
                if (!url || !url->is_local()) return;
                filepath = url->to_filepath();
            } else {
                try {
                    filepath = resolve_reference(uri, ResourceKind::Tape, container, {}).path;
                } catch (const std::exception& e) {
                    warning(path, e.what());
                    return;
                }
            }
            if (!container.has_file(filepath)) {
                warning(path, "tape image not found: " + filepath.string());
            }
        }
    }

};

// DeletePreset subcommand - delete a user preset
template<typename MachineType>
class DeletePresetSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "delete-preset"; }
    std::string_view description() const override { return "Delete a user preset"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " delete-preset <id>\n"
                  << "\n"
                  << "Deletes a user preset. System presets cannot be deleted.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        // Handle --help
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Parse subcommand options
        std::string preset_id;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (!arg.empty() && arg[0] != '-') {
                if (preset_id.empty()) {
                    preset_id = std::string(arg);
                } else {
                    std::cerr << "Too many arguments\n";
                    help(argv[0]);
                    return ExitCode::USAGE;
                }
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }

        if (preset_id.empty()) {
            std::cerr << "Error: preset ID required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        // Find preset file
        auto entry = PresetPaths::find(preset_id);
        if (!entry) {
            std::cerr << "Error: preset not found: " << preset_id << "\n";
            return ExitCode::NOINPUT;
        }

        if (entry->origin == PresetPaths::Origin::System) {
            std::cerr << "Error: cannot delete system preset: " << preset_id << "\n";
            return ExitCode::USAGE;
        }

        // Delete the file
        std::error_code ec;
        if (!std::filesystem::remove(entry->filepath, ec)) {
            std::cerr << "Error: cannot delete preset file: " << entry->filepath.string();
            if (ec) {
                std::cerr << " (" << ec.message() << ")";
            }
            std::cerr << "\n";
            return ExitCode::IOERR;
        }

        return ExitCode::OK;
    }
};

// ImportPreset subcommand - import a preset file into user directory
template<typename MachineType>
class ImportPresetSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "import-preset"; }
    std::string_view description() const override { return "Import a preset into the user directory"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name << " import-preset <path>\n"
                  << "\n"
                  << "Stores a preset in the user presets directory as a .beebium-preset zip\n"
                  << "archive: an archive as it is, a directory laid out as one archived,\n"
                  << "or a lone preset file wrapped. Works on any model's preset: its model\n"
                  << "field must name a known model, and nothing more is checked here.\n"
                  << "resolve-preset and start, in the executable for that model, check the\n"
                  << "whole preset.\n"
                  << "Outputs the imported preset ID.\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        // Handle --help
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Parse subcommand options
        std::filesystem::path source_filepath;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (!arg.empty() && arg[0] != '-') {
                if (source_filepath.empty()) {
                    source_filepath = std::string(arg);
                } else {
                    std::cerr << "Too many arguments\n";
                    help(argv[0]);
                    return ExitCode::USAGE;
                }
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }

        if (source_filepath.empty()) {
            std::cerr << "Error: filepath required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        std::string open_error;
        auto source = PresetSource::open(source_filepath, open_error);
        if (!source) {
            std::cerr << "Error: " << open_error << "\n";
            return ExitCode::NOINPUT;
        }
        std::string parse_error;
        auto parsed = source->parse_document(parse_error);
        if (!parsed) {
            std::cerr << "Error: " << parse_error << "\n";
            return ExitCode::DATAERR;
        }
        const nlohmann::json& preset = *parsed;

        // The preset must name a known model; any executable stores it.
        if (!preset.contains("model") || !preset["model"].is_string()) {
            std::cerr << "Error: preset missing 'model' field\n";
            return ExitCode::DATAERR;
        }
        const std::string preset_model = preset["model"].get<std::string>();
        if (!beebium::machine_models::find(preset_model)) {
            std::string known;
            for (const auto& model : beebium::machine_models::kAll) {
                known += (known.empty() ? "" : ", ") + std::string(model.id);
            }
            std::cerr << "Error: preset model '" << preset_model
                      << "' is not a known model (one of: " << known << ")\n";
            return ExitCode::DATAERR;
        }

        // A preset borrows only from its own library (#321).
        if (preset.contains("storage") && preset["storage"].is_object() &&
            preset["storage"].contains("floppy_drives") &&
            preset["storage"]["floppy_drives"].is_array()) {
            std::vector<std::string> references;
            for (const auto& drive : preset["storage"]["floppy_drives"]) {
                if (drive.is_object() && drive.contains("image_uri") &&
                    drive["image_uri"].is_string()) {
                    references.push_back(drive["image_uri"].get<std::string>());
                }
            }
            if (auto err = preset_library_disc_error(references, &source->container())) {
                std::cerr << "Error: " << *err << "\n";
                return ExitCode::DATAERR;
            }
        }
        if (preset.contains("storage") && preset["storage"].is_object() &&
            preset["storage"].contains("cassette") && preset["storage"]["cassette"].is_object() &&
            preset["storage"]["cassette"].contains("image_uri") &&
            preset["storage"]["cassette"]["image_uri"].is_string()) {
            if (auto err = preset_library_tape_error(
                    preset["storage"]["cassette"]["image_uri"].get<std::string>(),
                    &source->container())) {
                std::cerr << "Error: " << *err << "\n";
                return ExitCode::DATAERR;
            }
        }

        // The id comes from the name it is imported by (PresetPaths::name_of).
        std::string preset_id = PresetPaths::slugify(PresetPaths::name_of(source_filepath));
        if (preset_id.empty()) {
            // Fall back to using name field if present
            if (preset.contains("name") && preset["name"].is_string()) {
                preset_id = PresetPaths::slugify(preset["name"].get<std::string>());
            }
        }
        if (preset_id.empty()) {
            preset_id = "imported-preset";
        }

        // Ensure user presets directory exists
        if (!PresetPaths::ensure_user_presets_dirpath_exists()) {
            std::cerr << "Error: cannot create user presets directory\n";
            return ExitCode::IOERR;
        }

        // Generate unique ID to avoid conflicts
        preset_id = PresetPaths::generate_unique_preset_id(preset_id);

        // Write to user presets directory
        std::filesystem::path target_filepath = PresetPaths::user_filepath_for(preset_id);

        // The document is stored as written, not re-serialised, with every
        // file the preset holds beside it.
        std::vector<beebium::zip::ZipMember> members;
        try {
            members = preset_members(*source);
        } catch (const std::exception& e) {
            std::cerr << "Error: cannot read the preset: " << e.what() << "\n";
            return ExitCode::IOERR;
        }
        if (auto write_error = write_preset(std::move(members), target_filepath);
            !write_error.empty()) {
            std::cerr << "Error: " << write_error << "\n";
            return ExitCode::IOERR;
        }

        std::cout << preset_id << "\n";
        return ExitCode::OK;
    }
};

// ExportPreset subcommand - export a preset to a file
template<typename MachineType>
class ExportPresetSubcommand : public Subcommand<MachineType> {
public:
    std::string_view name() const override { return "export-preset"; }
    std::string_view description() const override { return "Export a preset to a file"; }

    void help(const char* program_name) const override {
        std::cerr << "Usage: " << program_name
                  << " export-preset <id-or-path> --output <path> [--unpack]\n"
                  << "\n"
                  << "Exports a preset (a preset file, directory or archive, or the system\n"
                  << "or user preset with that id) as a .beebium-preset zip archive holding\n"
                  << "preset.json and every file the preset holds beside it.\n"
                  << "\n"
                  << "Options:\n"
                  << "  --output <path>   Output path (required)\n"
                  << "  --unpack          Write a new directory laid out as the archive is,\n"
                  << "                    for editing, instead of the archive\n";
    }

    int invoke(int argc, char* argv[], const GlobalConfig& global) const override {
        // Handle --help
        if (global.help_requested) {
            help(argv[0]);
            return ExitCode::OK;
        }

        // Parse subcommand options
        std::string preset_arg;
        std::filesystem::path output_filepath;
        bool unpack = false;
        for (int i = global.subcommand_argv_start; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                help(argv[0]);
                return ExitCode::OK;
            } else if (arg == "--unpack") {
                unpack = true;
            } else if (arg == "--output" || arg == "-o") {
                if (i + 1 >= argc) {
                    std::cerr << "Error: --output requires a path\n";
                    help(argv[0]);
                    return ExitCode::USAGE;
                }
                output_filepath = argv[++i];
            } else if (!arg.empty() && arg[0] != '-') {
                if (preset_arg.empty()) {
                    preset_arg = std::string(arg);
                } else {
                    std::cerr << "Too many arguments\n";
                    help(argv[0]);
                    return ExitCode::USAGE;
                }
            } else {
                std::cerr << "Unknown argument: " << arg << "\n";
                help(argv[0]);
                return ExitCode::USAGE;
            }
        }

        if (preset_arg.empty()) {
            std::cerr << "Error: preset ID or path required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        if (output_filepath.empty()) {
            std::cerr << "Error: --output is required\n";
            help(argv[0]);
            return ExitCode::USAGE;
        }

        std::string open_error;
        auto source = PresetPaths::open(preset_arg, open_error);
        if (!source) {
            std::cerr << "Error: " << open_error << "\n";
            return ExitCode::NOINPUT;
        }
        if (source->is_at(output_filepath)) {
            std::cerr << "Error: --output names the preset being read: "
                      << output_filepath.string() << "; export it elsewhere\n";
            return ExitCode::USAGE;
        }

        std::vector<beebium::zip::ZipMember> members;
        try {
            members = preset_members(*source);
        } catch (const std::exception& e) {
            std::cerr << "Error: cannot read the preset: " << e.what() << "\n";
            return ExitCode::IOERR;
        }
        const auto write_error = unpack ? write_preset_directory(members, output_filepath)
                                        : write_preset(std::move(members), output_filepath);
        if (!write_error.empty()) {
            std::cerr << "Error: " << write_error << "\n";
            return ExitCode::IOERR;
        }

        return ExitCode::OK;
    }
};

} // namespace beebium::server
