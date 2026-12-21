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

#include "beebium/extension/PluginLoader.hpp"
#include "beebium/extension/ExtensionAbi.hpp"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <tuple>
#include <utility>

// Platform-specific dynamic loading
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// JSON parsing (nlohmann/json used elsewhere in the project)
#include <nlohmann/json.hpp>

namespace beebium {

namespace {

// Platform-specific shared library suffix
#ifdef __APPLE__
constexpr const char* kSharedLibSuffix = ".dylib";
#elif defined(_WIN32)
constexpr const char* kSharedLibSuffix = ".dll";
#else
constexpr const char* kSharedLibSuffix = ".so";
#endif

// Entry point function type
using CreateExtensionFn = Extension* (*)(const ExtensionManifest&);

// Load a shared library. When global=true, the library's symbols are made
// available for subsequently loaded plugins to resolve against. This is
// needed for provider plugins (e.g. acorn-scsi provides "scsi") whose
// symbols are used by child plugins (e.g. scsi-hard-disc).
//
// RTLD_NODELETE: belt-and-braces with the no-op destructor below.
//
// The motivating reason is protobuf's global generated-descriptor pool:
// every .pb.cc registers its file descriptor during static
// initialisation, the pool has process-scope lifetime, and
// AddDescriptors() abort()s on a duplicate file registration. Without
// NODELETE, an innocent dlclose-then-dlopen cycle (two unrelated tests,
// or any future hot-reload) re-runs the static init and crashes.
//
// As a bonus, vtables and other static state owned by plugin code stay
// valid for objects that outlive any dlclose -- the failure mode the
// scsi-hard-disc regression test (#42) was added to catch.
//
// In practice on the macOS dyld we test against, NODELETE alone is not
// sufficient; calling dlclose with NODELETE still causes the lib to be
// re-initialised on the next dlopen. So the destructor below also
// declines to call dlclose at all. We keep NODELETE here as
// documentation of intent and as a defence-in-depth backstop against
// the error-path dlclose calls in load_extension.
//
// Cost is minimal: plugins are small, never more than a handful per
// process, and at process exit the OS reclaims everything anyway.
void* platform_dlopen(const std::filesystem::path& filepath, bool global = false) {
#ifdef _WIN32
    (void)global;  // Windows DLLs always use explicit import/export
    return LoadLibraryW(filepath.c_str());
#else
    int flags = RTLD_NOW | RTLD_NODELETE
              | (global ? RTLD_GLOBAL : RTLD_LOCAL);
    return dlopen(filepath.c_str(), flags);
#endif
}

void platform_dlclose(void* handle) {
    if (handle) {
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(handle));
#else
        dlclose(handle);
#endif
    }
}

void* platform_dlsym(void* handle, const char* symbol) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), symbol));
#else
    return dlsym(handle, symbol);
#endif
}

std::string platform_dlerror() {
#ifdef _WIN32
    DWORD err = GetLastError();
    if (err == 0) return "";
    char* msg = nullptr;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM,
                   nullptr, err, 0, reinterpret_cast<char*>(&msg), 0, nullptr);
    std::string result = msg ? msg : "unknown error";
    LocalFree(msg);
    return result;
#else
    const char* msg = dlerror();
    return msg ? msg : "";
#endif
}

// A parameter's or a field's choices: each a bare value, or {"value": ...,
// "label": ..., "description": ...}.
std::vector<ParameterChoice> parse_choices(const nlohmann::json& j) {
    std::vector<ParameterChoice> choices;
    if (!j.contains("choices") || !j["choices"].is_array()) return choices;
    for (const auto& c : j["choices"]) {
        if (c.is_string()) {
            choices.push_back({c.get<std::string>(), c.get<std::string>()});
        } else if (c.is_object() && c.contains("value")) {
            auto value = c.value("value", "");
            choices.push_back({value, c.value("label", value), c.value("description", "")});
        }
    }
    return choices;
}

// A parameter's or a field's integer bounds, min and max.
std::pair<std::optional<long long>, std::optional<long long>> parse_bounds(
        const nlohmann::json& j) {
    auto bound = [&](const char* key) -> std::optional<long long> {
        if (j.contains(key) && j[key].is_number_integer()) return j[key].get<long long>();
        return std::nullopt;
    };
    return {bound("min"), bound("max")};
}

ExtensionManifest parse_manifest(const std::filesystem::path& manifest_filepath) {
    std::ifstream file(manifest_filepath);
    if (!file) {
        throw std::runtime_error(
            "Cannot open manifest: " + manifest_filepath.string());
    }

    nlohmann::json j;
    try {
        j = nlohmann::json::parse(file);
    } catch (const nlohmann::json::parse_error& e) {
        throw std::runtime_error(
            "Invalid JSON in manifest " + manifest_filepath.string() + ": " + e.what());
    }

    ExtensionManifest manifest;
    manifest.name = j.value("name", "");
    manifest.display_name = j.value("display_name", "");
    manifest.description = j.value("description", "");
    manifest.library_stem = j.value("library", "");
    manifest.cli_name = j.value("cli", "");
    // extension_kind: defaults to "peripheral" when absent (existing manifests).
    manifest.extension_kind = j.value("extension_kind", "peripheral");
    manifest.short_name = j.value("short_name", "");
    manifest.storage = j.value("storage", "");
    manifest.keywords = j.value("keywords", std::vector<std::string>{});
    manifest.manifest_dirpath = manifest_filepath.parent_path();

    if (manifest.name.empty()) {
        throw std::runtime_error(
            "Manifest missing 'name' field: " + manifest_filepath.string());
    }
    if (manifest.library_stem.empty()) {
        throw std::runtime_error(
            "Manifest missing 'library' field: " + manifest_filepath.string());
    }

    // Parse provides list (extension points this extension creates)
    if (j.contains("provides") && j["provides"].is_array()) {
        for (const auto& p : j["provides"]) {
            if (p.is_string()) {
                manifest.provides.push_back(p.get<std::string>());
            }
        }
    }

    // Parse provides_sideways (the sideways sockets an instance brings).
    if (j.contains("provides_sideways") && j["provides_sideways"].is_object()) {
        const auto& p = j["provides_sideways"];
        SidewaysProvision provision;
        provision.banks = p.value("banks", 0);
        provision.bank_capabilities =
            p.value("bank_capabilities", std::vector<std::string>{});
        manifest.provides_sideways = std::move(provision);
    }

    // Parse attaches_to_one_of (points of which an instance attaches to one).
    if (j.contains("attaches_to_one_of") && j["attaches_to_one_of"].is_array()) {
        for (const auto& a : j["attaches_to_one_of"]) {
            if (a.is_string()) {
                manifest.attaches_to_one_of.push_back(a.get<std::string>());
            }
        }
    }

    // Parse attaches_to list (extension points this extension attaches to; an
    // extension may attach to several, e.g. an adapter spanning two ports).
    if (j.contains("attaches_to") && j["attaches_to"].is_array()) {
        for (const auto& a : j["attaches_to"]) {
            if (a.is_string()) {
                manifest.attaches_to.push_back(a.get<std::string>());
            }
        }
    }

    // Parse declared ROM images (optional; plugins that ship firmware).
    // Malformed entries -- non-object, or missing key/filename -- are skipped;
    // a non-array `roms` is ignored, matching the leniency of provides/attaches_to.
    if (j.contains("roms") && j["roms"].is_array()) {
        for (const auto& r : j["roms"]) {
            if (!r.is_object()) continue;
            RomImage rom;
            rom.key = r.value("key", "");
            rom.filename = r.value("filename", "");
            rom.size = r.value("size", static_cast<std::uint64_t>(0));
            rom.display_name = r.value("display_name", "");
            if (!rom.key.empty() && !rom.filename.empty()) {
                manifest.roms.push_back(std::move(rom));
            }
        }
    }

    // Parse parameter schema
    if (j.contains("parameters") && j["parameters"].is_array()) {
        for (const auto& p : j["parameters"]) {
            ParameterSchema param;
            param.key = p.value("key", "");
            param.type = p.value("type", "string");
            param.description = p.value("description", "");
            param.position = p.value("position", -1);
            param.required = p.value("required", false);
            param.is_list = p.value("is_list", false);
            param.default_value = p.value("default", "");
            param.provider_of = p.value("provider_of", "");
            param.unique = p.value("unique", false);
            if (p.contains("unique_with")) {
                param.unique_with = p["unique_with"].get<std::vector<std::string>>();
            }
            param.bundled = p.value("bundled", "");
            param.media = p.value("media", "");
            param.resource = p.value("resource", "");
            if (!param.resource.empty() && param.resource != "rom") {
                throw std::runtime_error("Manifest " + manifest_filepath.string() +
                                         ": parameter '" + param.key +
                                         "' resource must be \"rom\"");
            }
            if (!param.resource.empty() && (!param.bundled.empty() || !param.media.empty())) {
                throw std::runtime_error("Manifest " + manifest_filepath.string() +
                                         ": parameter '" + param.key +
                                         "' cannot be a resource and bundled or media");
            }
            if (!param.bundled.empty() && !param.media.empty()) {
                throw std::runtime_error("Manifest " + manifest_filepath.string() +
                                         ": parameter '" + param.key +
                                         "' cannot be both bundled and media");
            }
            if (p.contains("access")) {
                if (!p["access"].is_string()) {
                    throw std::runtime_error("Manifest " + manifest_filepath.string() +
                                             ": parameter '" + param.key +
                                             "' access must be \"read\" or \"write\"");
                }
                if (!is_path_type(param.type)) {
                    throw std::runtime_error(
                        "Manifest " + manifest_filepath.string() + ": parameter '" + param.key +
                        "' declares access, which only a filepath or dirpath parameter has");
                }
                param.access = p["access"].get<std::string>();
            }
            if (auto err = check_access(param)) {
                throw std::runtime_error("Manifest " + manifest_filepath.string() + ": " + *err);
            }
            param.label = p.value("label", "");
            param.choices_from = p.value("choices_from", "");
            param.default_from = p.value("default_from", "");
            std::tie(param.min, param.max) = parse_bounds(p);
            if (p.contains("excludes") && p["excludes"].is_array()) {
                for (const auto& key : p["excludes"]) {
                    if (key.is_string()) param.excludes.push_back(key.get<std::string>());
                }
            }
            param.choices = parse_choices(p);
            // A list parameter's items may have fields; the template giving
            // their string form must describe them, or the manifest is
            // refused.
            param.item_format = p.value("item_format", "");
            if (p.contains("fields") && p["fields"].is_array()) {
                for (const auto& f : p["fields"]) {
                    if (!f.is_object()) continue;
                    ParameterField field;
                    field.key = f.value("key", "");
                    field.label = f.value("label", "");
                    field.description = f.value("description", "");
                    field.type = f.value("type", "string");
                    field.required = f.value("required", false);
                    field.default_value = f.value("default", "");
                    std::tie(field.min, field.max) = parse_bounds(f);
                    field.choices = parse_choices(f);
                    param.fields.push_back(std::move(field));
                }
            }
            if (auto err = check_item_format(param)) {
                throw std::runtime_error(
                    "Manifest " + manifest_filepath.string() + ": " + *err);
            }
            if (!param.key.empty()) {
                manifest.parameters.push_back(std::move(param));
            }
        }
    }

    // Parse the groups of alternative parameters; a malformed group refuses
    // the manifest, since its members' exclusions would be wrong.
    if (j.contains("groups") && j["groups"].is_array()) {
        for (const auto& g : j["groups"]) {
            if (!g.is_object()) continue;
            ParameterGroup group;
            group.key = g.value("key", "");
            group.label = g.value("label", "");
            group.description = g.value("description", "");
            if (g.contains("parameters") && g["parameters"].is_array()) {
                for (const auto& key : g["parameters"]) {
                    if (key.is_string()) group.parameters.push_back(key.get<std::string>());
                }
            }
            if (g.contains("none") && g["none"].is_object()) {
                group.none = ParameterGroupNone{g["none"].value("label", ""),
                                                g["none"].value("description", "")};
            }
            manifest.groups.push_back(std::move(group));
        }
    }
    if (auto err = apply_parameter_groups(manifest)) {
        throw std::runtime_error(
            "Manifest " + manifest_filepath.string() + ": " + *err);
    }

    return manifest;
}

}  // namespace

PluginLoader::~PluginLoader() {
    // No dlclose. Once a plugin is loaded its proto descriptors are
    // permanently registered in the process-global pool, so the lib
    // must stay mapped for the lifetime of the process; calling
    // dlclose just to have it undone by RTLD_NODELETE only adds noise.
    // The OS reclaims the mapping at process exit.
}

std::vector<ExtensionManifest> PluginLoader::scan_manifests(
        const std::filesystem::path& extension_dirpath,
        MissingDirPolicy on_missing) {
    std::vector<ExtensionManifest> manifests;

    if (!std::filesystem::exists(extension_dirpath)) {
        if (on_missing == MissingDirPolicy::Throw) {
            throw std::runtime_error(
                "Extension directory does not exist: " + extension_dirpath.string());
        }
        return manifests;
    }

    for (const auto& entry : std::filesystem::directory_iterator(extension_dirpath)) {
        // Check for manifest.json directly in extension_dirpath
        if (entry.is_regular_file() && entry.path().filename() == "manifest.json") {
            try {
                manifests.push_back(parse_manifest(entry.path()));
            } catch (const std::exception& e) {
                std::cerr << "Warning: " << e.what() << "\n";
            }
        }
        // Check for subdirectories containing manifest.json
        if (entry.is_directory()) {
            auto manifest_filepath = entry.path() / "manifest.json";
            if (std::filesystem::exists(manifest_filepath)) {
                try {
                    manifests.push_back(parse_manifest(manifest_filepath));
                } catch (const std::exception& e) {
                    std::cerr << "Warning: " << e.what() << "\n";
                }
            }
        }
    }

    return manifests;
}

std::unique_ptr<Extension> PluginLoader::load_extension(
        const ExtensionManifest& manifest,
        std::map<std::string, std::string> config,
        std::map<std::string, std::vector<std::string>> list_config) {
    // Load-time firmware check. Every ROM the manifest declares must be
    // present and valid beside the manifest before we load the library: a
    // missing or malformed firmware image is a broken installation, and the
    // machine must not boot silently without the coprocessor. Fail here,
    // naming the plugin and the path, before any dlopen.
    for (const auto& rom : manifest.roms) {
        auto rom_path = manifest.manifest_dirpath / "roms" / rom.filename;
        try {
            validate_rom_image(rom_path, rom.size);
        } catch (const std::exception& e) {
            throw std::runtime_error(
                "Extension '" + manifest.name + "' cannot load: " + e.what());
        }
    }

    void* handle = open_library(manifest);

    // Find the entry point
    auto* create_fn = reinterpret_cast<CreateExtensionFn>(
        platform_dlsym(handle, "beebium_create_extension"));
    if (!create_fn) {
        throw std::runtime_error(
            "Extension library for '" + manifest.name
            + "' does not export 'beebium_create_extension'");
    }

    // Create the extension, passing the manifest
    Extension* ext = create_fn(manifest);
    if (!ext) {
        throw std::runtime_error(
            "beebium_create_extension() returned null for '" + manifest.name + "'");
    }

    // Set config before returning (config is available during init()).
    if (!config.empty()) {
        ext->set_config(std::move(config));
    }
    if (!list_config.empty()) {
        ext->set_list_config(std::move(list_config));
    }

    // Caller takes ownership and is responsible for downcasting to the
    // appropriate extension-point base (PeripheralExtension,
    // EconetTransportExtension, etc.) per manifest.extension_kind.
    return std::unique_ptr<Extension>(ext);
}

void* PluginLoader::open_library(const ExtensionManifest& manifest) {
    // Build library path
    std::string library_filename = manifest.library_stem + kSharedLibSuffix;
    auto library_filepath = manifest.manifest_dirpath / library_filename;

    if (!std::filesystem::exists(library_filepath)) {
        // Also try lib prefix on POSIX
        library_filepath = manifest.manifest_dirpath / ("lib" + library_filename);
        if (!std::filesystem::exists(library_filepath)) {
            throw std::runtime_error(
                "Extension library not found for '" + manifest.name + "': "
                + (manifest.manifest_dirpath / library_filename).string());
        }
    }
    for (const auto& loaded : loaded_plugins_) {
        if (loaded.library_filepath == library_filepath) return loaded.handle;
    }

    // Load the shared library. Provider plugins (those with "provides" in
    // their manifest) are loaded with RTLD_GLOBAL so child plugins can
    // resolve their symbols at load time.
    bool is_provider = !manifest.provides.empty();
    void* handle = platform_dlopen(library_filepath, is_provider);
    if (!handle) {
        throw std::runtime_error(
            "Failed to load extension library '" + library_filepath.string()
            + "': " + platform_dlerror());
    }

    // Refuse a plugin built against another extension ABI before touching
    // anything else in it: its view of the shared types would be wrong.
    using AbiVersionFn = std::uint32_t (*)();
    auto* abi_fn = reinterpret_cast<AbiVersionFn>(
        platform_dlsym(handle, kPluginAbiVersionSymbol));
    if (!abi_fn) {
        platform_dlclose(handle);
        throw std::runtime_error(
            "Extension '" + manifest.name + "' (" + library_filepath.string()
            + ") carries no extension ABI version; it was built before this server, "
              "which has ABI version " + std::to_string(kExtensionAbiVersion)
            + ". Rebuild the plugin.");
    }
    if (const auto plugin_abi = abi_fn(); plugin_abi != kExtensionAbiVersion) {
        platform_dlclose(handle);
        throw std::runtime_error(
            "Extension '" + manifest.name + "' (" + library_filepath.string()
            + ") was built for extension ABI version " + std::to_string(plugin_abi)
            + ", but this server has version " + std::to_string(kExtensionAbiVersion)
            + "; rebuild the plugin against this server.");
    }

    loaded_plugins_.push_back({handle, library_filepath});
    return handle;
}

std::vector<ConfigDiagnostic> PluginLoader::validate_config(
        const ExtensionManifest& manifest,
        const std::map<std::string, std::string>& config,
        const std::map<std::string, std::vector<std::string>>& list_config) {
    void* handle = open_library(manifest);
    auto* validate_fn = reinterpret_cast<ValidateConfigFn>(
        platform_dlsym(handle, kValidateConfigSymbol));
    std::vector<ConfigDiagnostic> diagnostics;
    if (validate_fn) {
        validate_fn(manifest, config, list_config, diagnostics);
    }
    return diagnostics;
}

const ExtensionManifest* PluginLoader::find_manifest(
        const std::vector<ExtensionManifest>& manifests,
        std::string_view name) {
    for (const auto& m : manifests) {
        if (m.name == name) {
            return &m;
        }
    }
    return nullptr;
}

}  // namespace beebium
