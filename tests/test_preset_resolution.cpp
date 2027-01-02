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

// The preset machinery on its own: PresetResolution.hpp with no server, no
// services and no built-in extensions -- the manifests here are synthetic.

#include <beebium/Machines.hpp>
#include <beebium/Sha1.hpp>
#include <beebium/server/PresetResolution.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "test_temp_paths.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <string_view>

using namespace beebium::server;
using Catch::Matchers::ContainsSubstring;
using MachineType = beebium::ModelB;
using Config = ServerConfig<MachineType>;

namespace {

// A SCSI adapter on the 1 MHz bus, a disc on its bus, a serial device and an
// Econet transport, as a resolver lists them.
const std::vector<beebium::ExtensionManifest>& manifests() {
    static const std::vector<beebium::ExtensionManifest> kManifests = [] {
        beebium::ExtensionManifest adapter;
        adapter.name = "adapter";
        adapter.attaches_to = {"1mhz-bus"};
        adapter.provides = {"scsi"};

        beebium::ExtensionManifest disc;
        disc.name = "disc";
        disc.attaches_to = {"scsi"};
        beebium::ParameterSchema id{"scsi-id", "integer", "Target", -1, false, false, "0"};
        id.min = 0;
        id.max = 7;
        id.unique = true;
        disc.parameters = {id};

        beebium::ExtensionManifest serial;
        serial.name = "serial";
        serial.attaches_to = {"serial-port"};
        serial.parameters = {{"baud", "integer", "Baud", -1, false, false, "19200"}};

        beebium::ExtensionManifest transport;
        transport.name = "net";
        transport.extension_kind = "econet-transport";
        transport.parameters = {{"port", "string", "Port", -1, false, false, "32768"}};

        return std::vector<beebium::ExtensionManifest>{adapter, disc, serial, transport};
    }();
    return kManifests;
}

Config config_with_manifests() {
    Config config;
    config.launch.extension_resolver.add_source("test", manifests());
    return config;
}

PresetConfig load(const beebium::test::ScopedTempDir& dir, const std::string& body) {
    auto filepath = dir / "test.preset.beebium";
    std::ofstream(filepath) << body;
    auto result = load_preset(filepath);
    REQUIRE(result.success());
    return *result.config;
}

}  // namespace

TEST_CASE("fold_in_preset normalises, names and attaches a preset's extensions",
          "[preset-resolution]") {
    beebium::test::ScopedTempDir dir("beebium-preset-resolution-");
    auto config = config_with_manifests();
    apply_preset(config, load(dir, R"({"extensions": [
        {"name": "adapter"}, {"name": "disc", "config": {"scsi-id": 3}},
        {"name": "serial"}]})"));

    auto problems = fold_in_preset(config);

    CHECK(problems.empty());
    REQUIRE(config.machine.extension_instances.size() == 3);
    CHECK(config.machine.extension_instances[0].config.at("id") == "adapter");
    CHECK(config.machine.extension_instances[1].config.at("scsi-id") == "3");
    CHECK(config.machine.extension_instances[2].config.at("baud") == "19200");  // default
    CHECK(config.machine.extension_instances[2].explicit_keys.empty());
}

TEST_CASE("fold_in_preset locates each problem at its preset entry",
          "[preset-resolution]") {
    beebium::test::ScopedTempDir dir("beebium-preset-resolution-");

    auto bad_value = config_with_manifests();
    apply_preset(bad_value, load(dir, R"({"extensions": [
        {"name": "adapter"}, {"name": "disc", "config": {"scsi-id": 9}}]})"));
    auto problems = fold_in_preset(bad_value);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].path == "/extensions/1");
    CHECK_THAT(problems[0].message, ContainsSubstring("must be 0-7"));

    auto no_adapter = config_with_manifests();
    apply_preset(no_adapter, load(dir, R"({"extensions": [{"name": "disc"}]})"));
    problems = fold_in_preset(no_adapter);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].path == "/extensions/0");
    CHECK_THAT(problems[0].message, ContainsSubstring("adapter"));
}

TEST_CASE("fold_in_preset merges the sideways and startup baselines under the CLI",
          "[preset-resolution]") {
    beebium::test::ScopedTempDir dir("beebium-preset-resolution-");
    auto config = config_with_manifests();
    apply_preset(config, load(dir, R"({"startup": {"screen_mode": 3, "auto_boot": true},
        "sideways_bank": {"slots": [{"slot": 14, "type": "empty"}]}})"));
    config.machine.screen_mode = 1;  // as a CLI --screen-mode 1 would have left it
    config.machine.screen_mode_set = true;

    CHECK(fold_in_preset(config).empty());
    CHECK(config.machine.screen_mode == 1);
    CHECK(config.machine.auto_boot);
    CHECK(config.machine.rom_slots.at(14) == EMPTY_SLOT_MARKER);
}

namespace {

// A ROM directory holding the two-part set `logo` and the single ROM `basic`,
// each with its sidecar.
void write_rom_library(const std::filesystem::path& dirpath) {
    auto write = [&](const std::string& filename, char fill) {
        const std::vector<uint8_t> bytes(16384, uint8_t(fill));
        std::ofstream(dirpath / filename, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        return beebium::sha1_hex(bytes);
    };
    const std::string common =
        R"("title": "T", "publisher": "Acornsoft", "description": "D.", "source": "S.",
           "licence": "L.", "models": ["model-b"], "requires": {"socket": "sideways"})";
    const auto part1 = write("logo.1.rom", '1');
    const auto part2 = write("logo.2.rom", '2');
    std::ofstream(dirpath / "logo.json")
        << R"({"schema": 1, "kind": "rom", "parts": [{"filename": "logo.1.rom", "sha1": ")"
        << part1 << R"("}, {"filename": "logo.2.rom", "sha1": ")" << part2 << R"("}], )"
        << common << "}";
    const auto basic = write("basic.rom", 'b');
    std::ofstream(dirpath / "basic.json")
        << R"({"schema": 1, "kind": "rom", "filename": "basic.rom", "sha1": ")" << basic
        << R"(", )" << common << "}";
    const auto mos = write("mos.rom", 'm');
    std::ofstream(dirpath / "mos.json")
        << R"({"schema": 1, "kind": "rom", "filename": "mos.rom", "sha1": ")" << mos
        << R"(", "title": "M", "publisher": "Acorn", "description": "D.", "source": "S.",
           "licence": "L.", "models": ["model-b"], "requires": {"socket": "mos"}})";
}

beebium::server::SidewaysConfig rom_at(int slot, const std::string& image) {
    return {static_cast<std::uint8_t>(slot), SidewaysSlotType::Rom, image};
}

}  // namespace

TEST_CASE("A ROM set named by its id puts part 2 in the bank below when it is free",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    Config config;
    config.launch.rom_dirpath = dir.path().string();
    config.machine.sideways_configs = {rom_at(13, "logo"), rom_at(15, "basic"),
                                       rom_at(10, "other.rom")};
    CHECK_FALSE(fit_rom_library_ids(config).has_value());
    CHECK(config.machine.rom_slots.at(13) == "logo.1.rom");
    CHECK(config.machine.rom_slots.at(12) == "logo.2.rom");
    CHECK(config.machine.rom_slots.at(15) == "basic.rom");
    // A reference that is not a library id is left for the ROM search.
    CHECK(config.machine.sideways_configs[2].image_filepath == "other.rom");
    CHECK(config.machine.sideways_configs.size() == 4);
    CHECK(config.machine.sideways_configs[3].slot == 12);
}

namespace {

// A 32K PALPROM `pal` with its sidecar's palprom block, in `dirpath`.
void write_palprom_library(const std::filesystem::path& dirpath) {
    std::vector<uint8_t> bytes(32768, uint8_t('a'));
    std::fill(bytes.begin() + 16384, bytes.end(), uint8_t('b'));
    std::ofstream(dirpath / "pal.rom", std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    std::ofstream(dirpath / "pal.json")
        << R"({"schema": 1, "kind": "rom", "filename": "pal.rom", "sha1": ")"
        << beebium::sha1_hex(bytes)
        << R"(", "title": "P", "publisher": "Computer Concepts", "description": "D.",
           "source": "S.", "licence": "L.", "models": ["model-b"],
           "requires": {"socket": "sideways"},
           "palprom": {"window": "16k", "triggers": [
               {"mask": "&3FE0", "match": "&3FC0", "bank": 0},
               {"mask": "&3FE0", "match": "&3FE0", "bank": 1}]}})";
}

}  // namespace

TEST_CASE("A PALPROM named by its library id, or by its file, is fitted as its carrier",
          "[preset-resolution][library][palprom]") {
    beebium::test::ScopedTempDir dir("beebium-palproms-");
    write_rom_library(dir.path());
    write_palprom_library(dir.path());
    Config config;
    config.launch.rom_dirpath = dir.path().string();
    config.machine.sideways_configs = {rom_at(13, "pal"), rom_at(15, "basic"),
                                       rom_at(10, "other.rom")};
    CHECK_FALSE(fit_rom_library_ids(config).has_value());
    CHECK(config.machine.rom_slots.at(13) == "pal.rom");
    REQUIRE(config.machine.palprom_slots.count(13) == 1);
    CHECK(config.machine.palprom_slots.at(13).triggers.size() == 2);
    CHECK(config.machine.palprom_slots.at(13).triggers[1].bank == 1);
    CHECK(config.machine.palprom_slots.size() == 1);

    // A document records the fitted ROM by its file: that is still the
    // library's PALPROM.
    Config again;
    again.launch.rom_dirpath = dir.path().string();
    again.machine.sideways_configs = {rom_at(4, "pal.rom")};
    CHECK_FALSE(fit_rom_library_ids(again).has_value());
    CHECK(again.machine.palprom_slots.count(4) == 1);
}

namespace {

// A machine with sixteen independent sockets, where every bank is its own.
using RomRamConfig = ServerConfig<beebium::ModelBRomRamBoard>;

RomRamConfig rom_ram_config(const std::filesystem::path& rom_dirpath,
                            std::vector<beebium::server::SidewaysConfig> configs) {
    RomRamConfig config;
    config.launch.rom_dirpath = rom_dirpath.string();
    config.machine.sideways_configs = std::move(configs);
    return config;
}

// Empty entries naming every bank in [first, last].
std::vector<beebium::server::SidewaysConfig> fill_banks(int first, int last) {
    std::vector<beebium::server::SidewaysConfig> configs;
    for (int bank = first; bank <= last; ++bank) {
        configs.push_back({static_cast<std::uint8_t>(bank), SidewaysSlotType::Empty, ""});
    }
    return configs;
}

}  // namespace

TEST_CASE("A ROM set's part 2 goes to the nearest free bank, below first, then above",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());

    SECTION("13 and 12 when 12 is free") {
        auto config = rom_ram_config(dir.path(), {rom_at(13, "logo")});
        CHECK_FALSE(fit_rom_library_ids(config).has_value());
        CHECK(config.machine.rom_slots.at(13) == "logo.1.rom");
        CHECK(config.machine.rom_slots.at(12) == "logo.2.rom");
    }
    SECTION("13 and 11 when 12 is taken and 11 is free") {
        auto config = rom_ram_config(dir.path(), {rom_at(13, "logo"), rom_at(12, "basic")});
        CHECK_FALSE(fit_rom_library_ids(config).has_value());
        CHECK(config.machine.rom_slots.at(11) == "logo.2.rom");
        CHECK(config.machine.rom_slots.at(12) == "basic.rom");
    }
    SECTION("13 and 14 when nothing below is free") {
        auto configs = fill_banks(0, 12);
        configs.push_back(rom_at(13, "logo"));
        auto config = rom_ram_config(dir.path(), configs);
        CHECK_FALSE(fit_rom_library_ids(config).has_value());
        CHECK(config.machine.rom_slots.at(14) == "logo.2.rom");
    }
    SECTION("0 and 1, above only, from bank 0") {
        auto config = rom_ram_config(dir.path(), {rom_at(0, "logo")});
        CHECK_FALSE(fit_rom_library_ids(config).has_value());
        CHECK(config.machine.rom_slots.at(0) == "logo.1.rom");
        CHECK(config.machine.rom_slots.at(1) == "logo.2.rom");
    }
}

TEST_CASE("A ROM set with no free bank left for a part is an error",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    auto configs = fill_banks(0, 12);
    for (auto& more : fill_banks(14, 15)) configs.push_back(more);
    configs.push_back(rom_at(13, "logo"));
    auto config = rom_ram_config(dir.path(), configs);
    CHECK(fit_rom_library_ids(config) ==
          "T, fitted from sideways bank 13, has no free sideways bank left for its part 2.");
}

TEST_CASE("On a Model B a ROM set's part never shares a socket that another bank names",
          "[preset-resolution][library]") {
    // The Model B's four sockets each answer on four banks: socket 0 on 0, 4,
    // 8 and 12, socket 1 on 1, 5, 9 and 13, and so on.
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    Config below;
    below.launch.rom_dirpath = dir.path().string();
    below.machine.sideways_configs = {rom_at(13, "logo"), rom_at(12, "basic")};
    CHECK_FALSE(fit_rom_library_ids(below).has_value());
    CHECK(below.machine.rom_slots.at(11) == "logo.2.rom");
    // With sockets 0, 2 and 3 named, only part 1's own socket is left, and
    // bank 9, which reaches it, is not free.
    Config none;
    none.launch.rom_dirpath = dir.path().string();
    none.machine.sideways_configs = {rom_at(13, "logo"), rom_at(12, "basic"),
                                     {14, SidewaysSlotType::Empty, ""},
                                     {15, SidewaysSlotType::Empty, ""}};
    CHECK(fit_rom_library_ids(none) ==
          "T, fitted from sideways bank 13, has no free sideways bank left for its part 2.");
}

TEST_CASE("A ROM set's part files named one by one are fitted where they are named",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    auto config = rom_ram_config(dir.path(), {rom_at(13, "logo.2.rom"), rom_at(5, "logo.1.rom")});
    CHECK_FALSE(fit_rom_library_ids(config).has_value());
    CHECK(config.machine.sideways_configs.size() == 2);
    CHECK(config.machine.sideways_configs[0].image_filepath == "logo.2.rom");
    CHECK(config.machine.sideways_configs[1].image_filepath == "logo.1.rom");
    CHECK_FALSE(validate_sideways_slots(config).has_value());
}

TEST_CASE("A preset may name a ROM set at bank 0 when a bank above is free",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    RomRamConfig config;
    config.launch.rom_dirpath = dir.path().string();
    apply_preset(config, load(dir, R"({"sideways_bank": {"slots": [
        {"slot": 0, "type": "rom", "image_uri": "logo"}]}})"));
    CHECK(fold_in_preset(config).empty());
    CHECK(config.machine.rom_slots.at(0) == "logo.1.rom");
    CHECK(config.machine.rom_slots.at(1) == "logo.2.rom");
}

TEST_CASE("The MOS named by its library id is its file, and only a MOS's id is",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    Config config;
    config.launch.rom_dirpath = dir.path().string();
    config.machine.mos_filepath = "mos";
    CHECK_FALSE(fit_rom_library_ids(config).has_value());
    CHECK(config.machine.mos_filepath == "mos.rom");
    config.machine.mos_filepath = "basic";
    CHECK(fit_rom_library_ids(config) == "The MOS basic is T, which is not a MOS ROM.");
    config.machine.mos_filepath = "elsewhere.rom";
    CHECK_FALSE(fit_rom_library_ids(config).has_value());
    CHECK(config.machine.mos_filepath == "elsewhere.rom");
}

TEST_CASE("A preset's ROM set is fitted as the command line's is", "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-rom-sets-");
    write_rom_library(dir.path());
    auto config = config_with_manifests();
    config.launch.rom_dirpath = dir.path().string();
    apply_preset(config, load(dir, R"({"sideways_bank": {"slots": [
        {"slot": 13, "type": "rom", "image_uri": "logo"}]}})"));
    CHECK(fold_in_preset(config).empty());
    CHECK(config.machine.rom_slots.at(13) == "logo.1.rom");
    CHECK(config.machine.rom_slots.at(12) == "logo.2.rom");
}

TEST_CASE("A ROM of the preset's own library is fitted by its id from the preset",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-preset-library-");
    const auto preset_dirpath = dir.path() / "preset";
    const auto library_dirpath = preset_dirpath / "library";
    std::filesystem::create_directories(library_dirpath);
    std::filesystem::create_directories(dir.path() / "roms");
    write_rom_library(library_dirpath);
    std::ofstream(preset_dirpath / "preset.json") << R"({"model": "model-b"})";
    Config config;
    config.launch.rom_dirpath = (dir.path() / "roms").string();
    std::string error;
    config.launch.preset = PresetSource::open(preset_dirpath, error);
    REQUIRE(config.launch.preset);
    config.machine.sideways_configs = {rom_at(13, "logo"), rom_at(15, "basic")};
    config.machine.mos_filepath = "mos";
    CHECK_FALSE(fit_rom_library_ids(config).has_value());
    const auto in_preset = [&](const char* filename) {
        return (std::filesystem::absolute(preset_dirpath) / "library" / filename).string();
    };
    CHECK(config.machine.rom_slots.at(15) == in_preset("basic.rom"));
    CHECK(config.machine.rom_slots.at(13) == in_preset("logo.1.rom"));
    CHECK(config.machine.rom_slots.at(12) == in_preset("logo.2.rom"));
    CHECK(config.machine.mos_filepath == in_preset("mos.rom"));
}

TEST_CASE("library.hide_builtin is read in order, folded in under the command line",
          "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-preset-library-");
    const auto preset = load(dir, R"({"library": {"hide_builtin": ["tape", "floppy-disc", "tape"]}})");
    CHECK(preset.library_hide_builtin == std::vector<std::string>{"floppy-disc", "tape"});
    Config config;
    apply_preset(config, preset);
    CHECK(config.machine.library_hide_builtin == std::vector<std::string>{"floppy-disc", "tape"});
    Config given;
    given.machine.library_hide_builtin = {"rom"};
    apply_preset(given, preset);
    CHECK(given.machine.library_hide_builtin == std::vector<std::string>{"rom"});
}

TEST_CASE("library.hide_builtin names only the library's kinds", "[preset-resolution][library]") {
    beebium::test::ScopedTempDir dir("beebium-preset-library-");
    auto filepath = dir / "test.preset.beebium";
    std::ofstream(filepath) << R"({"library": {"hide_builtin": ["cartridge"]}})";
    auto result = load_preset(filepath);
    REQUIRE_FALSE(result.success());
    CHECK(result.error()->path == "/library/hide_builtin");
    CHECK_THAT(result.error()->message,
               ContainsSubstring("'cartridge' is not a library kind; the kinds are floppy-disc, "
                                 "tape and rom."));
    std::string error;
    CHECK(parse_library_hide_builtin("rom,floppy-disc", error) ==
          std::vector<std::string>{"floppy-disc", "rom"});
    CHECK_FALSE(parse_library_hide_builtin("floppy-disc,", error).has_value());
}

TEST_CASE("preset_model_error names both models", "[preset-resolution]") {
    PresetConfig preset;
    CHECK_FALSE(preset_model_error<MachineType::Memory>(preset).has_value());
    preset.model = "model-b-plus";
    auto error = preset_model_error<MachineType::Memory>(preset);
    REQUIRE(error.has_value());
    CHECK_THAT(*error, ContainsSubstring("model-b-plus"));
    CHECK_THAT(*error, ContainsSubstring("model-b'"));
}

TEST_CASE("apply_rom_defaults gives the model's MOS and language ROM", "[preset-resolution]") {
    Config config;
    apply_rom_defaults(config);
    CHECK(config.machine.mos_filepath == MachineType::Memory::DEFAULT_MOS_ROM);
    CHECK(config.machine.rom_slots.at(MachineType::Memory::DEFAULT_LANGUAGE_SLOT) ==
          MachineType::Memory::DEFAULT_LANGUAGE_ROM);
}

TEST_CASE("the preset JSON helpers", "[preset-resolution]") {
    SidewaysConfig ram{};
    ram.slot = 4;
    ram.type = SidewaysSlotType::Ram;
    CHECK(sideways_slot_json(ram, false) == nlohmann::ordered_json{{"slot", 4}, {"type", "ram"}});
    CHECK(sideways_slot_json(ram, true) ==
          nlohmann::ordered_json{{"slot", 4}, {"type", "ram"}, {"image_uri", nullptr},
                                 {"write_protected", false}});

    Config config;
    config.machine.station_number = 80;
    CHECK(station_json(config.machine) == 80);
    config.machine.station_auto_range = beebium::econet::StationRange{40, 49};
    CHECK(station_json(config.machine) == "auto:40-49");

    const auto& serial = manifests()[2];
    CHECK(extension_config_json(&serial, {{"baud", "9600"}}, {}, false) ==
          nlohmann::ordered_json{{"baud", 9600}});
}

// ---------------------------------------------------------------------------
// preset_document: the one writer, in either mode
// ---------------------------------------------------------------------------

namespace {

std::vector<std::string> keys_of(const nlohmann::ordered_json& doc) {
    std::vector<std::string> keys;
    for (const auto& item : doc.items()) keys.push_back(item.key());
    return keys;
}

// A configuration that sets something in every section.
Config populated_config() {
    auto config = config_with_manifests();
    config.machine.machine_description = "Station {econet-station}";
    config.machine.screen_mode = 3;
    config.machine.screen_mode_set = true;
    config.machine.speed_multiplier_override = 2.0;
    config.machine.mos_filepath = "my-mos.rom";
    config.machine.fdc_type = "acorn-1770";
    config.machine.floppy_filepaths[0] = "file:///discs/game.ssd";
    config.machine.sideways_configs.push_back({14, SidewaysSlotType::Rom, "dfs.rom", false});
    config.machine.rom_slots[14] = "dfs.rom";
    config.machine.station_number = 80;
    Config::ExtensionInstance net{"net", {{"port", "0"}}, {}, false, {"port"}};
    Config::ExtensionInstance serial{"serial", {{"baud", "9600"}}, {}, false, {"baud"}};
    config.machine.extension_instances = {net, serial};
    config.machine.library_hide_builtin = {"floppy-disc"};
    return config;
}

}  // namespace

TEST_CASE("preset_document writes every key in the one order, Given a subsequence of Every",
          "[preset-resolution][document]") {
    auto config = populated_config();
    PresetDocumentHeader header{"Test", "A test", "1985", 1.5, true};
    std::string error;

    auto every = preset_document<MachineType>(config.machine, config.launch.extension_resolver, header, DocumentKeys::Every, error);
    auto given = preset_document<MachineType>(config.machine, config.launch.extension_resolver, header, DocumentKeys::Given, error);
    REQUIRE(every.has_value());
    REQUIRE(given.has_value());

    const std::vector<std::string> all_keys{
        "model", "name", "release_date", "description", "base", "machine_description", "speed", "startup",
        "mos_image_uri", "storage", "sideways_bank", "econet", "extensions", "library",
        "thumbnail_capture_delay_seconds"};
    CHECK(keys_of(*every) == all_keys);
    // A fully populated configuration gives every key in both modes.
    CHECK(keys_of(*given) == all_keys);
}

TEST_CASE("preset_document with Given leaves defaults out; with Every fills them in",
          "[preset-resolution][document]") {
    Config config = config_with_manifests();
    apply_rom_defaults(config);
    config.machine.mos_filepath.clear();  // as if no --mos was given
    PresetDocumentHeader header;
    header.name = "Bare";
    std::string error;

    auto given = preset_document<MachineType>(config.machine, config.launch.extension_resolver, header, DocumentKeys::Given, error);
    REQUIRE(given.has_value());
    CHECK(keys_of(*given) == std::vector<std::string>{"model", "name"});

    auto every = preset_document<MachineType>(config.machine, config.launch.extension_resolver, header, DocumentKeys::Every, error);
    REQUIRE(every.has_value());
    CHECK(every->at("speed") == 1.0);
    CHECK(every->at("startup") ==
          nlohmann::ordered_json{{"screen_mode", 7}, {"auto_boot", false}});
    CHECK(every->at("econet").is_null());
    CHECK(every->at("storage").at("floppy_drives").size() == 2);
}

TEST_CASE("preset_document refuses a transport with no station", "[preset-resolution][document]") {
    auto config = config_with_manifests();
    config.machine.extension_instances.push_back({"net", {}, {}, false, {}});
    std::string error;
    PresetDocumentHeader header;
    header.name = "X";
    CHECK_FALSE(preset_document<MachineType>(config.machine, config.launch.extension_resolver, header, DocumentKeys::Given, error).has_value());
    CHECK_THAT(error, ContainsSubstring("requires --station"));
}

TEST_CASE("an extension that fails normalisation keeps the config the preset gave",
          "[preset-resolution]") {
    beebium::test::ScopedTempDir dir("beebium-preset-resolution-");
    auto config = config_with_manifests();
    apply_preset(config, load(dir, R"({"extensions": [
        {"name": "serial", "config": {"baud": "fast"}}]})"));

    REQUIRE(fold_in_preset(config).size() == 1);
    CHECK(config.machine.extension_instances[0].config.at("baud") == "fast");
}

TEST_CASE("the preset key registry names every key the loader accepts, once",
          "[preset-resolution][registry]") {
    std::set<std::string_view> names;
    for (const auto& info : kPresetKeys) {
        CHECK(names.insert(info.name).second);
        CHECK(find_preset_key(info.name) == &info);
    }
    CHECK(find_preset_key("colour") == nullptr);
    // Every key but the legacy auto_boot is written.
    for (const auto& info : kPresetKeys) {
        CHECK(info.written == (info.key != PresetKey::AutoBoot));
    }
}

namespace {
template<typename Memory>
bool offers_analogue_port() {
    const auto points = beebium::server::machine_attachment_points<Memory>();
    return std::find(points.begin(), points.end(), "analogue-port") != points.end();
}
}  // namespace

TEST_CASE("every Model B family machine offers the analogue-port attachment point (#98)",
          "[preset-resolution][analogue_port]") {
    CHECK(offers_analogue_port<beebium::ModelBHardware>());
    CHECK(offers_analogue_port<beebium::ModelBPlusHardware>());
    CHECK(offers_analogue_port<beebium::ModelBPlus128KHardware>());
    CHECK(offers_analogue_port<beebium::ModelBRomRamBoardHardware>());
    CHECK(offers_analogue_port<beebium::ModelBAtplSidewiseHardware>());
    CHECK(offers_analogue_port<beebium::ModelBWatfordRomRamHardware>());
    CHECK(offers_analogue_port<beebium::ModelBIntegraBHardware>());
}

namespace {

using MasterConfig = ServerConfig<beebium::Master128>;

// The problems folding in a Master preset with this nvram section gives.
std::vector<Diagnostic> fold_nvram(MasterConfig& config, const std::string& nvram) {
    beebium::test::ScopedTempDir dir("beebium-preset-resolution-");
    apply_preset(config, load(dir, R"({"nvram": )" + nvram + "}"));
    return fold_in_preset(config);
}

nlohmann::ordered_json nvram_of(const MasterConfig& config, DocumentKeys keys) {
    PresetDocumentHeader header;
    header.name = "X";
    std::string error;
    auto document = preset_document<beebium::Master128>(
        config.machine, config.launch.extension_resolver, header, keys, error);
    REQUIRE(document.has_value());
    return document->value("nvram", nlohmann::ordered_json());
}

}  // namespace

TEST_CASE("a preset's nvram is laid under the command line's, words then bytes",
          "[preset-resolution][nvram]") {
    MasterConfig config;
    const auto& words = *nvram_model<beebium::Master128Hardware>()->vocabulary;
    config.machine.nvram.words = parse_configure_words(words, "FILE 9, UNPLUG 5").bits;
    config.machine.nvram.bytes = {{46, {0xFF, 2}}};

    CHECK(fold_nvram(config, R"({"configure": {"boot": true, "file": 13, "unplug": [4]},
                                 "bytes": {"46": 1, "30": 7}})").empty());

    const auto given = nvram_of(config, DocumentKeys::Given);
    CHECK(given == nlohmann::ordered_json{
                       {"configure", {{"file", 9}, {"unplug", {4, 5}}, {"boot", true}}},
                       {"bytes", {{"30", 7}, {"46", 2}}}});
    const auto every = nvram_of(config, DocumentKeys::Every);
    CHECK(every.at("configure").size() == words.options.size() - 1);  // all but the station
    CHECK(every.at("configure").at("lang") == 12);

    // Written and read again, it is the same.
    MasterConfig again;
    CHECK(fold_nvram(again, every.dump()).empty());
    CHECK(nvram_of(again, DocumentKeys::Every) == every);
}

TEST_CASE("a preset byte that contradicts an option is used, with a warning",
          "[preset-resolution][nvram]") {
    MasterConfig config;
    auto problems = fold_nvram(config, R"({"configure": {"boot": true, "loud": true},
                                           "bytes": {"16": 130}})");
    REQUIRE(problems.size() == 1);
    CHECK_FALSE(problems[0].is_error());
    CHECK(problems[0].path == "/nvram/bytes/16");
    CHECK_THAT(problems[0].message, ContainsSubstring("'boot'"));
    CHECK(nvram_of(config, DocumentKeys::Given).at("configure").at("boot") == false);
}

TEST_CASE("a preset's nvram faults are errors at their keys", "[preset-resolution][nvram]") {
    MasterConfig config;
    auto problems = fold_nvram(config, R"({"configure": {"boots": true, "mode": 9, "station": 3},
                                           "bytes": {"50": 1}})");
    std::map<std::string, std::string> messages;
    for (const auto& p : problems) {
        CHECK(p.is_error());
        messages[p.path] = p.message;
    }
    REQUIRE(messages.size() == 4);
    CHECK_THAT(messages.at("/nvram/configure/boots"),
               ContainsSubstring("is not one of this model's configuration options"));
    CHECK_THAT(messages.at("/nvram/configure/mode"), ContainsSubstring("from 0 to 7"));
    CHECK_THAT(messages.at("/nvram/configure/station"), ContainsSubstring("econet.station"));
    CHECK_THAT(messages.at("/nvram/bytes/50"), ContainsSubstring("bytes 0 to 49"));
}

TEST_CASE("nvram is refused on a model with no store", "[preset-resolution][nvram]") {
    beebium::test::ScopedTempDir dir("beebium-preset-resolution-");
    Config config;
    apply_preset(config, load(dir, R"({"nvram": {}})"));
    const auto problems = fold_in_preset(config);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].path == "/nvram");
    CHECK(problems[0].message == NO_NVRAM_MESSAGE);
}

TEST_CASE("what a saved machine keeps becomes the configuration made from it",
          "[preset-resolution][nvram]") {
    MasterConfig config;
    auto store = nvram_model<beebium::Master128Hardware>()->seed;
    store[16] |= 0x10;  // *CONFIGURE BOOT
    store[46] = 9;
    config.saved_nvram = store;
    // The preset's own MODE 3 has been changed back since.
    CHECK(fold_nvram(config, R"({"configure": {"mode": 3}})").empty());
    CHECK(nvram_of(config, DocumentKeys::Given) ==
          nlohmann::ordered_json{{"configure", {{"mode", 7}, {"boot", true}}},
                                 {"bytes", {{"46", 9}}}});
}
