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

#pragma once

#include <beebium/disc/DiscUrl.hpp>
#include <beebium/econet/StationSelection.hpp>
#include <beebium/extension/ExtensionArgParser.hpp>
#include <beebium/server/CliArgParsers.hpp>
#include <beebium/server/PresetSource.hpp>
#include <beebium/server/ResourcePaths.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace beebium::server {

// Preset storage configuration
struct PresetStorageConfig {
    std::optional<std::string> fdc_socket_id;     // e.g., "acorn-1770", "none"
    std::map<uint8_t, std::optional<std::string>> floppy_drives;  // drive -> image_uri (nullopt = empty)
    // storage.cassette.image_uri: unset when the preset does not say, set to
    // nullopt for an explicitly empty deck.
    std::optional<std::optional<std::string>> cassette_image_uri;
};

// Generic Econet transport sub-configuration: names a transport
// extension (built-in or plugin) and carries its parameters as a flat
// key/value map. AUN, Piconet, and any future transport flow through
// this single shape.
//
// is_list schema params may be given as a JSON array, each item a string or,
// for a parameter with fields, an object; these land in list_parameters.
// Scalar values land in parameters. Both are normalised downstream against
// the manifest schema.
struct PresetTransportConfig {
    std::string name;                            // e.g. "aun" or "piconet"
    std::map<std::string, std::string> parameters;
    std::map<std::string, std::vector<beebium::ConfigListItem>> list_parameters;
};

// Preset Econet configuration
struct PresetEconetConfig {
    int station = 0;                                 // 1-254; unused when auto_range is set
    // Set when the preset's station is "auto" / "auto:lo-hi" (issue #67): the
    // number is chosen at launch, so `station` is unused.
    std::optional<beebium::econet::StationRange> auto_range;
    std::optional<PresetTransportConfig> transport;  // present means "use this transport"
};

// Top-level preset configuration
// Extension instance in a preset file
struct PresetExtensionConfig {
    std::string name;                                              // canonical extension name
    std::map<std::string, std::string> config;                     // scalar key-value configuration
    std::map<std::string, std::vector<beebium::ConfigListItem>> list_config;  // is_list params (JSON arrays)
};

// The startup keyboard links (the options byte read at power-up), in one of
// two forms: screen_mode and auto_boot, or the raw links byte. A preset gives
// one form, never both.
struct PresetStartupConfig {
    std::optional<int> screen_mode;               // 0-7
    std::optional<bool> auto_boot;                // boot on power-up (reversed SHIFT-BREAK)
    std::optional<int> links;                     // 0-255, the whole byte
};

// The non-volatile configuration, as the preset writes it: option values by
// key, and bytes by address. What they may be depends on the model's store
// and its vocabulary, so they are checked against it when folded in
// (merge_preset_nvram).
struct PresetNvramConfig {
    std::vector<std::pair<std::string, nlohmann::json>> configure;
    std::map<int, std::uint8_t> bytes;
};

struct PresetConfig {
    std::string name;  // empty when the preset gives none (see preset_display_name)
    std::optional<std::string> description;       // One-line description shown in the picker
    std::optional<std::string> release_date;      // YYYY, YYYY-MM or YYYY-MM-DD
    bool base = false;  // the plainest machine of its model, for a picker to list first
    std::optional<std::string> machine_description;  // The machine's description template
    std::optional<std::string> model;             // For validation against executable
    std::optional<PresetStorageConfig> storage;
    std::optional<PresetEconetConfig> econet;
    std::optional<double> thumbnail_capture_delay_seconds;  // For capture-screenshot subcommand
    std::vector<PresetExtensionConfig> extensions{};
    std::vector<SidewaysConfig> sideways{};       // sideways_bank.slots (slot/type/image)
    std::optional<double> speed;                  // multiplier; 0.0 = unlimited (as --speed)
    std::optional<PresetStartupConfig> startup;
    std::optional<PresetNvramConfig> nvram;
    std::optional<std::string> mos_image_uri;     // MOS ROM name or path, as --mos
    // library.hide_builtin: the built-in library's kinds the machine does
    // not offer (see normalise_library_hide_builtin).
    std::vector<std::string> library_hide_builtin{};
};

// The kinds of built-in library item a preset's library.hide_builtin, or
// --hide-builtin-library, may hide, in the order they are written.
inline constexpr std::array<std::string_view, 3> kLibraryHideableKinds{"floppy-disc", "tape",
                                                                         "rom"};

// `kinds` as library.hide_builtin holds them: each once, in
// kLibraryHideableKinds' order; or nullopt, with `error` a sentence, when one
// is not a kind.
inline std::optional<std::vector<std::string>> normalise_library_hide_builtin(
    const std::vector<std::string>& kinds, std::string& error) {
    for (const auto& kind : kinds) {
        if (std::find(kLibraryHideableKinds.begin(), kLibraryHideableKinds.end(), kind) ==
            kLibraryHideableKinds.end()) {
            error = "'" + kind + "' is not a library kind; the kinds are floppy-disc, tape and rom.";
            return std::nullopt;
        }
    }
    std::vector<std::string> normalised;
    for (auto kind : kLibraryHideableKinds) {
        if (std::find(kinds.begin(), kinds.end(), kind) != kinds.end()) {
            normalised.emplace_back(kind);
        }
    }
    return normalised;
}

// --hide-builtin-library's comma-separated list of kinds, normalised.
inline std::optional<std::vector<std::string>> parse_library_hide_builtin(std::string_view text,
                                                                          std::string& error) {
    std::vector<std::string> kinds;
    for (;;) {
        const auto comma = text.find(',');
        kinds.emplace_back(text.substr(0, comma));
        if (comma == std::string_view::npos) break;
        text.remove_prefix(comma + 1);
    }
    return normalise_library_hide_builtin(kinds, error);
}

// A remark about one place in a preset file, located by a JSON pointer
// (e.g. "/startup/links"; "" for the file as a whole): an error, which stops
// the preset being used, or a warning, which does not. The one shape every
// stage of loading and resolving a preset reports in, and the one
// resolve-preset prints.
struct Diagnostic {
    enum class Severity { Error, Warning };

    std::string path;
    std::string message;
    Severity severity = Severity::Error;

    bool is_error() const { return severity == Severity::Error; }
    std::string_view severity_name() const { return is_error() ? "error" : "warning"; }
};

// Result of loading a preset file: the configuration, or every error that
// stopped it, and any warnings (unknown keys, keys in a form that is read but
// no longer written).
struct PresetLoadResult {
    std::optional<PresetConfig> config;
    std::vector<Diagnostic> diagnostics{};
    // The file could not be read as a JSON object at all (as against holding
    // something invalid).
    bool unreadable = false;

    bool success() const { return config.has_value(); }
    explicit operator bool() const { return success(); }

    // The first error that stopped the load, or nullptr.
    const Diagnostic* error() const {
        for (const auto& d : diagnostics) {
            if (d.is_error()) return &d;
        }
        return nullptr;
    }
    std::vector<Diagnostic> errors() const {
        std::vector<Diagnostic> result;
        for (const auto& d : diagnostics) {
            if (d.is_error()) result.push_back(d);
        }
        return result;
    }
    std::vector<Diagnostic> warnings() const {
        std::vector<Diagnostic> result;
        for (const auto& d : diagnostics) {
            if (!d.is_error()) result.push_back(d);
        }
        return result;
    }
};

// The top-level keys of a preset file: the one list of them. The loader reads
// the keys in this order and warns of any other, apply_preset folds each into
// a ServerConfig, preset_document writes them in this order, and
// describe-preset-schema describes the machine settings among them in this
// order. Each of those handles every key in a switch over PresetKey, so a key
// added here and not handled somewhere is a compiler warning (-Wswitch).
enum class PresetKey {
    Model,
    Name,
    ReleaseDate,
    Description,
    Base,
    MachineDescription,
    Speed,
    Startup,
    Nvram,
    MosImageUri,
    Storage,
    SidewaysBank,
    Econet,
    Extensions,
    Library,
    ThumbnailCaptureDelaySeconds,
    AutoBoot,  // the older place for startup.auto_boot: read, never written
};

struct PresetKeyInfo {
    PresetKey key;
    std::string_view name;    // the key in a preset file
    std::string_view type;    // its JSON shape
    std::string_view cli;     // the start options that set the same thing
    std::string_view config;  // the ServerConfig fields it lands in (machine.* or launch.*)
    bool written;             // preset_document writes it
    std::string_view label;   // what a user calls it: describe-preset-schema's
                              // section label and a diagnostic's location
};

inline constexpr std::array<PresetKeyInfo, 17> kPresetKeys{{
    {PresetKey::Model, "model", "string", "", "(checked against the executable)", true, "Model"},
    {PresetKey::Name, "name", "string", "", "launch.preset_name", true, "Name"},
    {PresetKey::ReleaseDate, "release_date", "string", "", "", true, "Release date"},
    {PresetKey::Description, "description", "string", "", "", true, "Description"},
    {PresetKey::Base, "base", "bool", "", "", true, "Base machine"},
    {PresetKey::MachineDescription, "machine_description", "string", "--machine-description",
     "machine.machine_description", true, "Machine description"},
    {PresetKey::Speed, "speed", "number or \"unlimited\"", "--speed",
     "machine.speed_multiplier_override", true, "Speed"},
    {PresetKey::Startup, "startup", "object", "--screen-mode, --auto-boot, --links",
     "machine.screen_mode, auto_boot, raw_links", true, "Keyboard links"},
    {PresetKey::Nvram, "nvram", "object",
     "--configure, --nvram-byte, --auto-boot, --screen-mode", "machine.nvram", true,
     "Configuration"},
    {PresetKey::MosImageUri, "mos_image_uri", "string", "--mos", "machine.mos_filepath", true,
     "MOS ROM"},
    {PresetKey::Storage, "storage", "object", "--fdc, --floppy, --tape",
     "machine.fdc_type, floppy_filepaths, tape_filepath", true, "Storage"},
    {PresetKey::SidewaysBank, "sideways_bank", "object", "--sideways, --language-rom",
     "machine.sideways_configs, rom_slots", true, "Sideways ROM / RAM"},
    {PresetKey::Econet, "econet", "object", "--station, an Econet transport (--aun, ...)",
     "machine.station_number, station_auto_range, extension_instances", true, "Econet"},
    {PresetKey::Extensions, "extensions", "array", "--<extension>", "machine.extension_instances",
     true, "Extensions"},
    {PresetKey::Library, "library", "object", "--hide-builtin-library",
     "machine.library_hide_builtin", true, "Library"},
    {PresetKey::ThumbnailCaptureDelaySeconds, "thumbnail_capture_delay_seconds", "number", "",
     "", true, "Thumbnail delay"},
    {PresetKey::AutoBoot, "auto_boot", "bool", "", "(read as startup.auto_boot)", false,
     "Auto boot"},
}};

// What a user calls a preset's top-level key, or the key itself when it is
// not one of the preset's keys.
inline std::string preset_key_label(std::string_view name) {
    for (const auto& info : kPresetKeys) {
        if (info.name == name) return std::string(info.label);
    }
    return std::string(name);
}

// What a user calls floppy drive `drive`.
inline std::string floppy_drive_label(std::size_t drive) {
    return "Floppy drive " + std::to_string(drive);
}

// What a user calls the cassette deck.
inline std::string cassette_label() {
    return "Cassette";
}

// What a user calls sideways slot `slot`.
inline std::string sideways_slot_label(int slot) {
    return "Sideways slot " + std::to_string(slot);
}

// One entry per key, in PresetKey's order.
static_assert([] {
    for (std::size_t i = 0; i < kPresetKeys.size(); ++i) {
        if (static_cast<std::size_t>(kPresetKeys[i].key) != i) return false;
    }
    return kPresetKeys.size() == static_cast<std::size_t>(PresetKey::AutoBoot) + 1;
}());

// The registry entry for a key name, or nullptr if the key is not one.
inline const PresetKeyInfo* find_preset_key(std::string_view name) {
    for (const auto& info : kPresetKeys) {
        if (info.name == name) return &info;
    }
    return nullptr;
}

// Parse the startup section. Returns the config, or nullopt with every error
// found.
inline std::pair<std::optional<PresetStartupConfig>, std::vector<Diagnostic>>
parse_startup_section(const nlohmann::json& startup_json) {
    PresetStartupConfig startup;
    std::vector<Diagnostic> errors;
    auto int_in_range = [&](const char* key, int lo, int hi,
                            std::optional<int>& out) -> std::string {
        if (!startup_json.contains(key)) return {};
        const auto& v = startup_json[key];
        if (!v.is_number_integer() || v.get<int64_t>() < lo || v.get<int64_t>() > hi) {
            return std::string("startup '") + key + "' must be an integer " +
                   std::to_string(lo) + "-" + std::to_string(hi);
        }
        out = v.get<int>();
        return {};
    };
    if (auto e = int_in_range("screen_mode", 0, 7, startup.screen_mode); !e.empty()) {
        errors.push_back({"/startup/screen_mode", e});
    }
    if (auto e = int_in_range("links", 0, 255, startup.links); !e.empty()) {
        errors.push_back({"/startup/links", e});
    }
    if (startup_json.contains("auto_boot")) {
        if (startup_json["auto_boot"].is_boolean()) {
            startup.auto_boot = startup_json["auto_boot"].get<bool>();
        } else {
            errors.push_back(
                {"/startup/auto_boot", "startup 'auto_boot' must be true or false"});
        }
    }
    if (startup.links && (startup.screen_mode || startup.auto_boot)) {
        errors.push_back(
            {"/startup/links",
             "startup 'links' cannot be combined with 'screen_mode' or 'auto_boot'"});
    }
    if (!errors.empty()) return {std::nullopt, std::move(errors)};
    return {startup, {}};
}

// Parse the nvram section's shape: an object with an object `configure` and an
// object `bytes` of values 0-255 by decimal address. Returns the config, or
// nullopt with every error found.
inline std::pair<std::optional<PresetNvramConfig>, std::vector<Diagnostic>> parse_nvram_section(
    const nlohmann::json& nvram_json) {
    PresetNvramConfig nvram;
    std::vector<Diagnostic> errors;
    for (const auto& [key, value] : nvram_json.items()) {
        if (key != "configure" && key != "bytes") {
            errors.push_back({"/nvram/" + key, "nvram takes 'configure' and 'bytes', not '" + key +
                                                   "'"});
        } else if (!value.is_object()) {
            errors.push_back({"/nvram/" + key, "nvram '" + key + "' must be an object"});
        } else if (key == "configure") {
            for (const auto& [option, setting] : value.items()) {
                nvram.configure.emplace_back(option, setting);
            }
        } else {
            for (const auto& [address, byte] : value.items()) {
                const std::string path = "/nvram/bytes/" + address;
                const bool decimal =
                    !address.empty() && address.size() <= 4 &&
                    address.find_first_not_of("0123456789") == std::string::npos &&
                    (address.size() == 1 || address[0] != '0');
                if (!decimal) {
                    errors.push_back({path, "nvram 'bytes' names each byte by its address, a "
                                            "decimal number, not '" + address + "'"});
                } else if (!byte.is_number_integer() || byte.get<int64_t>() < 0 ||
                           byte.get<int64_t>() > 255) {
                    errors.push_back({path, "nvram byte " + address +
                                                " must be a number from 0 to 255"});
                } else {
                    nvram.bytes[std::stoi(address)] = byte.get<std::uint8_t>();
                }
            }
        }
    }
    if (!errors.empty()) return {std::nullopt, std::move(errors)};
    return {std::move(nvram), {}};
}

// A floppy image reference as a preset records it: a URI or a bare name as
// given (a bare name is searched for when the disc is loaded), any other path
// anchored in base_dirpath (see ResourcePaths.hpp) and spelled as the file://
// URI DiscUrl decodes.
inline std::string normalize_image_uri(const std::string& uri_or_path,
                                       const std::filesystem::path& base_dirpath) {
    if (uri_or_path.find("://") != std::string::npos || is_bare_reference(uri_or_path)) {
        return uri_or_path;
    }
    const std::filesystem::path path(anchor_reference(uri_or_path, base_dirpath));
    return beebium::file_url_from_filepath(path.lexically_normal());
}

// Parse the storage section from JSON
inline std::optional<PresetStorageConfig> parse_storage_section(
    const nlohmann::json& storage_json,
    const std::filesystem::path& preset_dirpath) {

    PresetStorageConfig storage;

    // Parse fdc_socket
    if (storage_json.contains("fdc_socket")) {
        const auto& fdc = storage_json["fdc_socket"];
        if (fdc.is_object()) {
            if (fdc.contains("id") && fdc["id"].is_string()) {
                storage.fdc_socket_id = fdc["id"].get<std::string>();
            }
        }
    }

    // Parse floppy_drives array
    if (storage_json.contains("floppy_drives") && storage_json["floppy_drives"].is_array()) {
        for (const auto& drive_json : storage_json["floppy_drives"]) {
            if (!drive_json.is_object() || !drive_json.contains("drive")) {
                continue;
            }

            uint8_t drive_num = drive_json["drive"].get<uint8_t>();

            if (drive_json.contains("image_uri")) {
                if (drive_json["image_uri"].is_null()) {
                    storage.floppy_drives[drive_num] = std::nullopt;  // Explicit empty
                } else if (drive_json["image_uri"].is_string()) {
                    std::string uri = drive_json["image_uri"].get<std::string>();
                    storage.floppy_drives[drive_num] = normalize_image_uri(uri, preset_dirpath);
                }
            }
        }
    }

    // Parse the cassette deck: storage.cassette.image_uri, a tape image named as
    // a floppy's is.
    if (storage_json.contains("cassette") && storage_json["cassette"].is_object()) {
        const auto& cassette = storage_json["cassette"];
        if (cassette.contains("image_uri")) {
            if (cassette["image_uri"].is_null()) {
                storage.cassette_image_uri = std::optional<std::string>{};  // explicit empty
            } else if (cassette["image_uri"].is_string()) {
                storage.cassette_image_uri =
                    normalize_image_uri(cassette["image_uri"].get<std::string>(), preset_dirpath);
            }
        }
    }

    return storage;
}

// A preset config value as a parameter's value is written: a string as it is,
// an integer in decimal, a boolean as true or false; nullopt for anything else.
inline std::optional<std::string> preset_config_text(const nlohmann::json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_number_integer()) return std::to_string(value.get<int64_t>());
    if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
    return std::nullopt;
}

// An extension's config object, or an Econet transport's parameters, read into
// scalar values and list items: an array is a list parameter's items, each a
// string (or a number or boolean, as text) or an object of fields. The
// manifest checks them downstream (normalise_preset_extensions).
inline void read_preset_extension_config(
        const nlohmann::json& object, std::map<std::string, std::string>& config,
        std::map<std::string, std::vector<beebium::ConfigListItem>>& list_config) {
    for (const auto& [key, value] : object.items()) {
        if (auto text = preset_config_text(value)) {
            config[key] = std::move(*text);
        } else if (value.is_array()) {
            auto& items = list_config[key];
            for (const auto& element : value) {
                if (auto item_text = preset_config_text(element)) {
                    items.emplace_back(std::move(*item_text));
                } else if (element.is_object()) {
                    // A field of any other JSON type keeps its JSON text, which
                    // the field's type check then refuses.
                    beebium::ListItemFields fields;
                    for (const auto& [field, field_value] : element.items()) {
                        if (field_value.is_null()) continue;
                        fields[field] =
                            preset_config_text(field_value).value_or(field_value.dump());
                    }
                    items.emplace_back(std::move(fields));
                }
            }
        }
    }
}

// Parse the econet section from JSON.
// Returns the parsed config, or nullopt with every error found.
inline std::pair<std::optional<PresetEconetConfig>, std::vector<Diagnostic>>
parse_econet_section(const nlohmann::json& econet_json) {

    PresetEconetConfig econet;
    std::vector<Diagnostic> errors;

    // Station (required within econet section): an integer 1-254, or the string
    // "auto" / "auto:lo-hi" to choose a free number at launch (issue #67).
    if (!econet_json.contains("station")) {
        errors.push_back({"/econet/station", "Econet section requires a 'station' field"});
    } else if (econet_json["station"].is_number_integer()) {
        econet.station = econet_json["station"].get<int>();
        if (econet.station < 1 || econet.station > 254) {
            errors.push_back({"/econet/station",
                              "Econet station number must be between 1 and 254, got " +
                                  std::to_string(econet.station)});
        }
    } else if (econet_json["station"].is_string()) {
        std::string error;
        auto spec = beebium::econet::parse_station_spec(
            econet_json["station"].get<std::string>(), error);
        if (!spec.has_value()) {
            errors.push_back({"/econet/station", "Econet 'station': " + error});
        } else if (spec->is_auto) {
            econet.auto_range = spec->range;
        } else {
            econet.station = spec->fixed;
        }
    } else {
        errors.push_back({"/econet/station", "Econet 'station' must be an integer or \"auto\""});
    }

    // Transport (optional): { name: "<extension-name>", parameters: {...} }.
    // null means no transport, as an absent key does.
    if (econet_json.contains("transport") && !econet_json["transport"].is_null()) {
        const auto& transport_json = econet_json["transport"];
        if (!transport_json.is_object()) {
            errors.push_back({"/econet/transport", "Econet 'transport' must be an object"});
        } else if (!transport_json.contains("name") || !transport_json["name"].is_string()) {
            errors.push_back({"/econet/transport/name",
                              "Econet 'transport' requires a string 'name' field"});
        } else if (transport_json["name"].get<std::string>().empty()) {
            errors.push_back({"/econet/transport/name",
                              "Econet 'transport.name' must not be empty"});
        } else {
            PresetTransportConfig transport;
            transport.name = transport_json["name"].get<std::string>();
            if (transport_json.contains("parameters") && transport_json["parameters"].is_object()) {
                read_preset_extension_config(transport_json["parameters"], transport.parameters,
                                             transport.list_parameters);
            }
            econet.transport = std::move(transport);
        }
    }

    // Reject the legacy preset shape with a helpful error so users
    // migrating from older presets aren't left puzzled.
    if (econet_json.contains("piconet")) {
        errors.push_back({"/econet/piconet",
                          "Econet 'piconet' is no longer accepted in presets; use "
                          "'transport': { 'name': 'piconet', 'parameters': "
                          "{ 'device_path': '/dev/ttyX' } }"});
    }
    if (econet_json.contains("aun_port")) {
        errors.push_back({"/econet/aun_port",
                          "Econet 'aun_port' is no longer accepted in presets; use "
                          "'transport': { 'name': 'aun', 'parameters': { 'port': 'N' } }"});
    }

    // Unknown keys silently ignored for forward compatibility
    if (!errors.empty()) return {std::nullopt, std::move(errors)};
    return {std::move(econet), {}};
}

// Parse the sideways_bank section from JSON.
//
// Shape: { "slots": [ { "slot": <0-15>, "type": "rom"|"ram"|"empty",
//                       "image_uri": "<rom-name-or-path>",
//                       "source": "mos" (optional) }, ... ] }
//
// "source": "mos" marks a Master bank 9-15 that the MOS ROM fills, as
// resolve-preset writes it: the entry is re-derived from the MOS in force and
// its image_uri is only what the machine had when it was written.
//
// ROM/RAM image references are not rewritten to file:// URIs the way disc
// images are: a bare name is resolved downstream via the ROM search path (like
// --sideways and the machine's default ROMs), and load_preset resolves a
// relative path with a directory against the preset's directory. Slot
// existence and per-machine topology are validated later against the
// configured machine variant; here we only check structural validity and
// the 0-15 slot range, mirroring parse_sideways_arg.
//
// Returns the parsed slots, or nullopt with every error found.
inline std::pair<std::optional<std::vector<SidewaysConfig>>, std::vector<Diagnostic>>
parse_sideways_section(const nlohmann::json& sideways_json) {
    std::vector<SidewaysConfig> slots;
    std::vector<Diagnostic> errors;

    if (!sideways_json.contains("slots")) {
        return {std::move(slots), {}};  // No slots: nothing to configure.
    }
    if (!sideways_json["slots"].is_array()) {
        return {std::nullopt, {{"/sideways_bank/slots", "Sideways 'slots' must be an array"}}};
    }

    const auto& slots_json = sideways_json["slots"];
    for (std::size_t index = 0; index < slots_json.size(); ++index) {
        const auto& slot_json = slots_json[index];
        const std::string entry = "/sideways_bank/slots/" + std::to_string(index);
        if (!slot_json.is_object()) {
            errors.push_back({entry, "Sideways slot entry must be an object"});
            continue;
        }

        SidewaysConfig cfg{};
        const auto errors_before = errors.size();

        // Slot number (required, 0-15).
        int slot = -1;
        if (!slot_json.contains("slot") || !slot_json["slot"].is_number_integer()) {
            errors.push_back({entry + "/slot", "Sideways slot entry requires an integer 'slot' field"});
        } else {
            slot = slot_json["slot"].get<int>();
            if (slot < 0 || slot > 15) {
                errors.push_back({entry + "/slot", "Sideways slot must be between 0 and 15, got " +
                                                       std::to_string(slot)});
            } else {
                cfg.slot = static_cast<std::uint8_t>(slot);
            }
        }
        // The entry's own name in the messages below, once its slot is known.
        const std::string slot_label = errors.size() == errors_before
                                           ? "Sideways slot " + std::to_string(slot)
                                           : "Sideways slot entry " + std::to_string(index);

        // Type (required).
        if (!slot_json.contains("type") || !slot_json["type"].is_string()) {
            errors.push_back({entry + "/type", "Sideways slot entry requires a string 'type' field"});
            continue;
        }
        std::string type_raw = slot_json["type"].get<std::string>();
        std::string type_lc = ascii_to_lower(type_raw);

        // Image (optional string).
        std::string image;
        if (slot_json.contains("image_uri") && slot_json["image_uri"].is_string()) {
            image = slot_json["image_uri"].get<std::string>();
        }

        if (type_lc == "rom") {
            cfg.type = SidewaysSlotType::Rom;
            if (image.empty()) {
                errors.push_back({entry + "/image_uri", slot_label + ": 'rom' type requires an 'image_uri'"});
            }
            cfg.image_filepath = image;
        } else if (type_lc == "ram") {
            cfg.type = SidewaysSlotType::Ram;
            cfg.image_filepath = image;  // Optional preload image.
            // Optional write-protect switch power-on position (RAM only).
            if (slot_json.contains("write_protected")
                && slot_json["write_protected"].is_boolean()) {
                cfg.write_protected = slot_json["write_protected"].get<bool>();
            }
        } else if (type_lc == "empty") {
            cfg.type = SidewaysSlotType::Empty;
            if (!image.empty()) {
                errors.push_back({entry + "/image_uri", slot_label + ": 'empty' type cannot have an 'image_uri'"});
            }
        } else {
            errors.push_back({entry + "/type", slot_label + ": invalid type '" + type_raw +
                                                   "' (expected one of: rom, ram, empty)"});
        }

        // Where the entry came from (optional): only "mos" is defined.
        if (slot_json.contains("source")) {
            if (slot_json["source"].is_string() && slot_json["source"] == "mos") {
                cfg.from_mos = true;
            } else {
                errors.push_back({entry + "/source",
                                  slot_label + ": 'source' can only be \"mos\", for a bank "
                                               "the MOS ROM fills"});
            }
        }

        if (errors.size() == errors_before) slots.push_back(std::move(cfg));
    }

    if (!errors.empty()) return {std::nullopt, std::move(errors)};
    return {std::move(slots), {}};
}

// Load and parse a preset.
//
// Returns a PresetLoadResult containing either the parsed configuration or
// every error the preset holds, each located by its JSON pointer. A fault in
// one key does not hide a fault in another, so a user (or the Configurator)
// sees them all at once. Unknown top-level keys are ignored with a warning
// (PresetLoadResult::warnings).
//
// Usage:
//   auto result = load_preset("/path/to/game.beebium-preset");
//   if (result) {
//       // Use result.config
//   } else {
//       std::cerr << "Error: " << result.error << "\n";
//   }
inline PresetLoadResult load_preset(const PresetSource& source) {
    auto failed = [](std::string path, std::string message, bool unreadable = false) {
        return PresetLoadResult{std::nullopt, {Diagnostic{std::move(path), std::move(message)}},
                                unreadable};
    };

    std::string parse_error;
    auto parsed = source.parse_document(parse_error);
    if (!parsed) return failed("", parse_error, true);
    const nlohmann::json& json = *parsed;

    // Relative paths in the preset resolve from the directory it is written
    // in, wherever the preset was named from.
    const auto preset_dirpath = source.container().dirpath();

    // Parse into PresetConfig
    PresetConfig config;
    std::vector<Diagnostic> diagnostics;
    auto error = [&](std::string path, std::string message) {
        diagnostics.push_back({std::move(path), message + ": " + source.path().string()});
    };

    for (const auto& [key, value] : json.items()) {
        if (!find_preset_key(key)) {
            diagnostics.push_back({"/" + key, "unknown key '" + key + "' is ignored",
                                   Diagnostic::Severity::Warning});
        }
    }

    for (const auto& info : kPresetKeys) {
        const std::string name(info.name);
        if (!json.contains(name)) continue;
        const auto& value = json[name];
        switch (info.key) {
            case PresetKey::Model:
                // For validation against the executable.
                if (value.is_string()) config.model = value.get<std::string>();
                break;
            case PresetKey::Name:
                if (value.is_string()) config.name = value.get<std::string>();
                break;
            case PresetKey::ReleaseDate:
                // Descriptive, shown by front-ends' preset pickers.
                if (value.is_string()) config.release_date = value.get<std::string>();
                break;
            case PresetKey::Description:
                if (value.is_string()) config.description = value.get<std::string>();
                break;
            case PresetKey::Base:
                // Descriptive, for front-ends' preset pickers.
                if (value.is_boolean()) {
                    config.base = value.get<bool>();
                } else if (!value.is_null()) {
                    error("/base", "Preset 'base' must be true or false");
                }
                break;
            case PresetKey::MachineDescription:
                // The label the launched machine carries; a CLI --machine-description
                // overrides it.
                if (value.is_string()) config.machine_description = value.get<std::string>();
                break;
            case PresetKey::Speed:
                // A positive multiplier or "unlimited", as --speed.
                try {
                    if (value.is_number()) {
                        config.speed = parse_speed_arg(value.dump());
                    } else if (value.is_string()) {
                        config.speed = parse_speed_arg(value.get<std::string>());
                    } else {
                        throw std::runtime_error("");
                    }
                } catch (const std::runtime_error&) {
                    error("/speed", "Preset 'speed' must be a positive number or \"unlimited\"");
                }
                break;
            case PresetKey::Startup: {
                // The startup keyboard links, as --screen-mode/--auto-boot or --links.
                if (!value.is_object()) {
                    error("/startup", "Preset 'startup' must be an object");
                    break;
                }
                auto [startup, errors] = parse_startup_section(value);
                for (const auto& e : errors) error(e.path, "Preset " + e.message);
                config.startup = startup;
                break;
            }
            case PresetKey::Nvram: {
                if (!value.is_object()) {
                    error("/nvram", "Preset 'nvram' must be an object");
                    break;
                }
                auto [nvram, errors] = parse_nvram_section(value);
                for (const auto& e : errors) error(e.path, "Preset " + e.message);
                config.nvram = std::move(nvram);
                break;
            }
            case PresetKey::MosImageUri:
                // A ROM name or path, resolved like --mos.
                if (value.is_string()) {
                    config.mos_image_uri =
                        anchor_reference(value.get<std::string>(), preset_dirpath);
                }
                break;
            case PresetKey::Storage:
                if (value.is_object()) {
                    config.storage = parse_storage_section(value, preset_dirpath);
                }
                break;
            case PresetKey::SidewaysBank: {
                if (!value.is_object()) break;
                auto [slots, errors] = parse_sideways_section(value);
                for (const auto& e : errors) error(e.path, e.message);
                if (!slots) break;
                for (auto& slot : *slots) {
                    slot.image_filepath =
                        anchor_reference(slot.image_filepath, preset_dirpath);
                }
                config.sideways = std::move(*slots);
                break;
            }
            case PresetKey::Econet: {
                if (!value.is_object()) break;
                auto [econet, errors] = parse_econet_section(value);
                for (const auto& e : errors) error(e.path, e.message);
                if (econet) config.econet = std::move(*econet);
                break;
            }
            case PresetKey::Extensions:
                if (!value.is_array()) break;
                for (const auto& ext_json : value) {
                    if (!ext_json.is_object() || !ext_json.contains("name")) continue;

                    PresetExtensionConfig ext_config;
                    ext_config.name = ext_json["name"].get<std::string>();

                    if (ext_json.contains("config") && ext_json["config"].is_object()) {
                        // A relative file path is resolved against the
                        // preset's directory once the manifest says which
                        // parameters are file paths (normalise_preset_extensions).
                        read_preset_extension_config(ext_json["config"], ext_config.config,
                                                     ext_config.list_config);
                    }

                    config.extensions.push_back(std::move(ext_config));
                }
                break;
            case PresetKey::Library: {
                // What the preset's own library (its library/ directory)
                // stands in for: the built-in kinds it hides.
                if (!value.is_object()) {
                    error("/library", "Preset 'library' must be an object");
                    break;
                }
                for (const auto& [library_key, entry] : value.items()) {
                    if (library_key != "hide_builtin") {
                        diagnostics.push_back({"/library/" + library_key,
                                               "unknown key '" + library_key + "' in 'library' is ignored",
                                               Diagnostic::Severity::Warning});
                    }
                }
                const auto hide = value.find("hide_builtin");
                if (hide == value.end()) break;
                std::vector<std::string> kinds;
                bool strings = hide->is_array();
                if (strings) {
                    for (const auto& kind : *hide) {
                        if (!kind.is_string()) {
                            strings = false;
                            break;
                        }
                        kinds.push_back(kind.get<std::string>());
                    }
                }
                if (!strings) {
                    error("/library/hide_builtin",
                          "Preset 'library.hide_builtin' must be a list of library kinds");
                    break;
                }
                std::string message;
                if (auto normalised = normalise_library_hide_builtin(kinds, message)) {
                    config.library_hide_builtin = std::move(*normalised);
                } else {
                    error("/library/hide_builtin", "Preset 'library.hide_builtin': " + message);
                }
                break;
            }
            case PresetKey::ThumbnailCaptureDelaySeconds:
                // For the capture-screenshot subcommand.
                if (value.is_number()) {
                    config.thumbnail_capture_delay_seconds = value.get<double>();
                }
                break;
            case PresetKey::AutoBoot:
                // The form presets were written in before the startup section,
                // read as startup.auto_boot (after startup, so the two can be
                // checked against each other).
                if (!value.is_boolean()) break;
                if (config.startup && (config.startup->auto_boot || config.startup->links)) {
                    error("/auto_boot",
                          "Preset gives both a top-level 'auto_boot' and a 'startup' "
                          "section that sets the links; move it into 'startup'");
                    break;
                }
                if (!config.startup) config.startup.emplace();
                config.startup->auto_boot = value.get<bool>();
                diagnostics.push_back(
                    {"/auto_boot",
                     "a top-level 'auto_boot' is read as 'startup.auto_boot'; write it there "
                     "instead",
                     Diagnostic::Severity::Warning});
                break;
        }
    }

    const bool has_errors = std::any_of(diagnostics.begin(), diagnostics.end(),
                                        [](const Diagnostic& d) { return d.is_error(); });
    if (has_errors) return {std::nullopt, std::move(diagnostics), false};
    return {std::move(config), std::move(diagnostics), false};
}

// Load and parse the preset at `path` (see PresetSource::open).
inline PresetLoadResult load_preset(const std::filesystem::path& path) {
    std::string error;
    auto source = PresetSource::open(path, error);
    if (!source) return PresetLoadResult{std::nullopt, {Diagnostic{"", std::move(error)}}, true};
    return load_preset(*source);
}

} // namespace beebium::server
