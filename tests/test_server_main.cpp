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

// test_server_main.cpp
// Tests for server_main helper functions (validate_config, load_roms, etc.)

#include <beebium/server/ServerMain.hpp>
#include <beebium/server/BuiltinExtensions.hpp>
#include <beebium/Machines.hpp>
#include <beebium/TeletextGrid.hpp>
#include <beebium/TeletextText.hpp>
#include <catch2/catch_test_macros.hpp>

#include "test_env.hpp"
#include "test_temp_paths.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

using namespace beebium::server;
using MachineType = beebium::ModelB;

// ============================================================================
// validate_config() tests
// ============================================================================

TEST_CASE("validate_config: valid empty config returns nullopt", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;

    auto error = validate_config<MachineType>(config);

    REQUIRE_FALSE(error.has_value());
}

TEST_CASE("validate_config: --links with --screen-mode returns error", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;
    config.machine.raw_links = 128;
    config.machine.screen_mode_set = true;

    auto error = validate_config<MachineType>(config);

    REQUIRE(error.has_value());
    REQUIRE(error->find("--links") != std::string::npos);
    REQUIRE(error->find("--screen-mode") != std::string::npos);
}

TEST_CASE("validate_config: --links with --auto-boot returns error", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;
    config.machine.raw_links = 128;
    config.machine.auto_boot_set = true;

    auto error = validate_config<MachineType>(config);

    REQUIRE(error.has_value());
    REQUIRE(error->find("--links") != std::string::npos);
    REQUIRE(error->find("--auto-boot") != std::string::npos);
}

TEST_CASE("validate_config: --links with both --screen-mode and --auto-boot returns error", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;
    config.machine.raw_links = 128;
    config.machine.screen_mode_set = true;
    config.machine.auto_boot_set = true;

    auto error = validate_config<MachineType>(config);

    REQUIRE(error.has_value());
}

TEST_CASE("validate_config: --screen-mode without --links returns nullopt", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;
    config.machine.screen_mode = 4;
    config.machine.screen_mode_set = true;

    auto error = validate_config<MachineType>(config);

    REQUIRE_FALSE(error.has_value());
}

TEST_CASE("validate_config: --auto-boot without --links returns nullopt", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;
    config.machine.auto_boot = true;
    config.machine.auto_boot_set = true;

    auto error = validate_config<MachineType>(config);

    REQUIRE_FALSE(error.has_value());
}

TEST_CASE("validate_config: both --screen-mode and --auto-boot without --links returns nullopt", "[server_main][validate_config]") {
    ServerConfig<MachineType> config;
    config.machine.screen_mode = 4;
    config.machine.screen_mode_set = true;
    config.machine.auto_boot = true;
    config.machine.auto_boot_set = true;

    auto error = validate_config<MachineType>(config);

    REQUIRE_FALSE(error.has_value());
}

// ============================================================================
// apply_preset() + merge_preset_sideways_configs() - sideways slots
// ============================================================================

TEST_CASE("apply_preset: records preset sideways slots as baseline",
          "[server_main][preset][sideways]") {
    ServerConfig<MachineType> config;
    PresetConfig preset;
    preset.sideways = {
        SidewaysConfig{14, SidewaysSlotType::Rom, "acorn-dfs_2_26.rom"},
    };

    apply_preset(config, preset);

    // apply_preset only stages the baseline; it does not yet touch the active
    // sideways_configs or rom_slots (the merge does, after CLI parsing).
    REQUIRE(config.preset_sideways_configs.size() == 1);
    REQUIRE(config.preset_sideways_configs[0].slot == 14);
    REQUIRE(config.machine.sideways_configs.empty());
    REQUIRE(config.machine.rom_slots.count(14) == 0);
}

TEST_CASE("merge_preset_sideways_configs: applies a preset ROM slot",
          "[server_main][preset][sideways]") {
    ServerConfig<MachineType> config;
    config.preset_sideways_configs = {
        SidewaysConfig{14, SidewaysSlotType::Rom, "acorn-dfs_2_26.rom"},
    };

    merge_preset_sideways_configs(config);

    REQUIRE(config.machine.sideways_configs.size() == 1);
    REQUIRE(config.machine.sideways_configs[0].slot == 14);
    REQUIRE(config.machine.sideways_configs[0].type == SidewaysSlotType::Rom);
    REQUIRE(config.machine.rom_slots[14] == "acorn-dfs_2_26.rom");
}

TEST_CASE("merge_preset_sideways_configs: empty and ram slots map to markers",
          "[server_main][preset][sideways]") {
    ServerConfig<MachineType> config;
    config.preset_sideways_configs = {
        SidewaysConfig{13, SidewaysSlotType::Empty, ""},
        SidewaysConfig{4, SidewaysSlotType::Ram, ""},
    };

    merge_preset_sideways_configs(config);

    REQUIRE(config.machine.rom_slots[13] == EMPTY_SLOT_MARKER);
    REQUIRE(config.machine.rom_slots[4] == RAM_SLOT_MARKER);
}

TEST_CASE("merge_preset_sideways_configs: CLI --sideways overrides preset for same slot",
          "[server_main][preset][sideways]") {
    ServerConfig<MachineType> config;
    // Simulate a CLI --sideways 14:empty already parsed, as the second pass of
    // parse_start_arguments would leave it.
    config.machine.sideways_configs.push_back(SidewaysConfig{14, SidewaysSlotType::Empty, ""});
    config.machine.rom_slots[14] = EMPTY_SLOT_MARKER;
    // The preset wants DFS in slot 14.
    config.preset_sideways_configs = {
        SidewaysConfig{14, SidewaysSlotType::Rom, "acorn-dfs_2_26.rom"},
    };

    merge_preset_sideways_configs(config);

    // CLI wins: exactly one slot-14 entry, still Empty, no duplicate added.
    REQUIRE(config.machine.sideways_configs.size() == 1);
    REQUIRE(config.machine.sideways_configs[0].type == SidewaysSlotType::Empty);
    REQUIRE(config.machine.rom_slots[14] == EMPTY_SLOT_MARKER);
}

// ============================================================================
// merge_preset_extensions() - CLI --aun/--piconet overrides preset (#150)
// ============================================================================

namespace {

// Give `config` a resolver that recognises "aun" and "piconet" as transports.
// The manifests are static because add_source() stores pointers into them and
// the resolver outlives this call.
void install_transport_manifests(ServerConfig<MachineType>& config) {
    static const std::vector<beebium::ExtensionManifest> manifests = [] {
        auto transport = [](std::string name) {
            beebium::ExtensionManifest m;
            m.name = name;
            m.cli_name = name;
            m.extension_kind = "econet-transport";
            return m;
        };
        return std::vector<beebium::ExtensionManifest>{transport("aun"),
                                                       transport("piconet")};
    }();
    config.launch.extension_resolver.add_source("test", manifests);
}

using Inst = ServerConfig<MachineType>::ExtensionInstance;

}  // namespace

TEST_CASE("merge_preset_extensions: a CLI --aun merges over the preset's aun",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    // Preset aun carries the net; the CLI aun overrides the port and adds keys.
    config.machine.extension_instances.push_back(
        Inst{"aun", {{"net", "0"}, {"port", "32768"}}, {}, /*from_preset=*/true});
    config.machine.extension_instances.push_back(
        Inst{"aun", {{"port", "0"}, {"map-file", "none"}}, {}, false,
             /*explicit_keys=*/{"port", "map-file"}});

    merge_preset_extensions(config);

    // One transport survives: the CLI instance, with the preset's net kept and
    // the CLI's port and map-file winning.
    REQUIRE(config.machine.extension_instances.size() == 1);
    const auto& inst = config.machine.extension_instances[0];
    CHECK(inst.name == "aun");
    CHECK_FALSE(inst.from_preset);
    CHECK(inst.config.at("net") == "0");         // from the preset
    CHECK(inst.config.at("port") == "0");        // CLI wins
    CHECK(inst.config.at("map-file") == "none"); // CLI adds
}

TEST_CASE("merge_preset_extensions: a different CLI transport replaces the preset's",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    config.machine.extension_instances.push_back(
        Inst{"aun", {{"net", "0"}}, {}, /*from_preset=*/true});
    config.machine.extension_instances.push_back(
        Inst{"piconet", {{"device_path", "/dev/ttyUSB0"}}, {}, false,
             /*explicit_keys=*/{"device_path"}});

    merge_preset_extensions(config);

    REQUIRE(config.machine.extension_instances.size() == 1);
    CHECK(config.machine.extension_instances[0].name == "piconet");  // preset aun dropped
}

TEST_CASE("merge_preset_extensions: a preset transport alone is left in place",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    config.machine.extension_instances.push_back(
        Inst{"aun", {{"net", "0"}}, {}, /*from_preset=*/true});

    merge_preset_extensions(config);

    REQUIRE(config.machine.extension_instances.size() == 1);
    CHECK(config.machine.extension_instances[0].name == "aun");
    CHECK(config.machine.extension_instances[0].from_preset);
}

TEST_CASE("merge_preset_extensions: list parameters follow the CLI per key",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    Inst preset{"aun", {}, {}, /*from_preset=*/true};
    preset.list_config["map"] = {"0.254@10.0.0.1@32768"};
    preset.list_config["subnet"] = {"128@192.168.5.0/24"};
    Inst cli{"aun", {}, {}, false};
    cli.list_config["map"] = {"0.80@127.0.0.1@40001"};  // CLI sets map
    cli.explicit_keys = {"map"};                        // the user typed map=
    config.machine.extension_instances.push_back(std::move(preset));
    config.machine.extension_instances.push_back(std::move(cli));

    merge_preset_extensions(config);

    REQUIRE(config.machine.extension_instances.size() == 1);
    const auto& inst = config.machine.extension_instances[0];
    // The CLI's map list wins outright; the preset's subnet (a key the CLI did
    // not set) is kept.
    REQUIRE(inst.list_config.at("map").size() == 1);
    CHECK(inst.list_config.at("map")[0] == "0.80@127.0.0.1@40001");
    CHECK(inst.list_config.at("subnet")[0] == "128@192.168.5.0/24");
}

TEST_CASE("merge_preset_extensions: two CLI transports are left for the one-transport check",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    config.machine.extension_instances.push_back(Inst{"aun", {}, {}, false});
    config.machine.extension_instances.push_back(Inst{"piconet", {}, {}, false});

    merge_preset_extensions(config);

    // No preset transport to reconcile: both stay, so install_econet still
    // reports "got 2".
    CHECK(config.machine.extension_instances.size() == 2);
}

// #166: parse_extension_args fills every optional key with its default before
// the merge runs, so the CLI instance carries a value for keys the user never
// typed. Those DEFAULTED keys must not beat the preset -- only typed keys do.
TEST_CASE("merge_preset_extensions: a CLI's defaulted keys do not mask the preset",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    // Preset carries a chosen port and net.
    config.machine.extension_instances.push_back(Inst{
        "aun", {{"port", "0"}, {"net", "5"}, {"discovery", "off"}}, {},
        /*from_preset=*/true});
    // CLI as parse_extension_args would build it: the user typed only
    // discovery=off:map-file=none, but port and net arrived as manifest
    // defaults. Only the two typed keys are explicit.
    config.machine.extension_instances.push_back(Inst{
        "aun",
        {{"port", "32768"}, {"net", "0"}, {"discovery", "off"}, {"map-file", "none"}},
        {},
        false,
        /*explicit_keys=*/{"discovery", "map-file"}});

    merge_preset_extensions(config);

    REQUIRE(config.machine.extension_instances.size() == 1);
    const auto& inst = config.machine.extension_instances[0];
    CHECK(inst.config.at("port") == "0");         // preset wins over the default
    CHECK(inst.config.at("net") == "5");          // preset wins over the default
    CHECK(inst.config.at("discovery") == "off");  // user typed it (same value)
    CHECK(inst.config.at("map-file") == "none");  // user typed it
}

// #166: the headline symptom -- a preset with discovery=off plus any --aun used
// to turn discovery back on, because discovery arrived defaulted as "on".
TEST_CASE("merge_preset_extensions: a preset discovery=off survives an unrelated --aun",
          "[server_main][preset][transport]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    config.machine.extension_instances.push_back(
        Inst{"aun", {{"discovery", "off"}, {"port", "0"}}, {}, /*from_preset=*/true});
    // The user typed only port=0; discovery arrived as the default "on".
    config.machine.extension_instances.push_back(Inst{
        "aun", {{"port", "0"}, {"discovery", "on"}}, {}, false,
        /*explicit_keys=*/{"port"}});

    merge_preset_extensions(config);

    REQUIRE(config.machine.extension_instances.size() == 1);
    const auto& inst = config.machine.extension_instances[0];
    CHECK(inst.config.at("discovery") == "off");  // preset survives
    CHECK(inst.config.at("port") == "0");          // user typed it
}

TEST_CASE("merge_preset_extensions: a peripheral without a matching id is added alongside",
          "[server_main][preset][extensions]") {
    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    config.machine.extension_instances.push_back(
        Inst{"scsi-hard-disc", {{"id", "boot"}, {"scsi-id", "0"}}, {}, /*from_preset=*/true});
    config.machine.extension_instances.push_back(Inst{"scsi-hard-disc", {{"scsi-id", "1"}}, {}, false,
                                              /*explicit_keys=*/{"scsi-id"}});

    merge_preset_extensions(config);

    CHECK(config.machine.extension_instances.size() == 2);
}

// The AUN transport's display name is what a machine-name template's
// {econet-transport} shows and the default label its sidebar panel carries
// (#153): the protocol's own short name, as Piconet's is.
TEST_CASE("The AUN transport is displayed as 'AUN'", "[server_main][transport][name-template]") {
    const auto* aun = beebium::builtin_extensions::find("aun");
    REQUIRE(aun != nullptr);
    CHECK(aun->manifest.display_name == "AUN");
}

// #166 end-to-end against the REAL AUN manifest: parse the CLI exactly as
// server_main does (defaults and all), then merge. This is the seam the #150
// tests missed by using manifests without defaults. Reproduces the reported
// `--preset model-b-disc-aun-auto --aun discovery=off:map-file=none` case.
TEST_CASE("merge_preset_extensions: real AUN manifest, only typed keys beat the preset",
          "[server_main][preset][transport]") {
    const auto* aun = beebium::builtin_extensions::find("aun");
    REQUIRE(aun != nullptr);

    // The CLI as server_main builds it: parse the typed string against the real
    // schema, so port/net arrive as manifest defaults and only discovery and
    // map-file are explicit.
    auto parsed = beebium::parse_extension_args(
        "aun", "discovery=off:map-file=none", aun->manifest.parameters);
    REQUIRE(parsed.ok);
    CHECK(parsed.config.at("port") == "32768");  // default filled in
    CHECK(parsed.explicit_keys.count("port") == 0);

    ServerConfig<MachineType> config;
    install_transport_manifests(config);
    // The preset chose port 0 and net 7.
    config.machine.extension_instances.push_back(
        Inst{"aun", {{"port", "0"}, {"net", "7"}}, {}, /*from_preset=*/true});
    config.machine.extension_instances.push_back(Inst{"aun", std::move(parsed.config),
                                              std::move(parsed.list_config), false,
                                              std::move(parsed.explicit_keys)});

    merge_preset_extensions(config);

    REQUIRE(config.machine.extension_instances.size() == 1);
    const auto& inst = config.machine.extension_instances[0];
    CHECK(inst.config.at("port") == "0");         // preset, not the 32768 default
    CHECK(inst.config.at("net") == "7");          // preset, not the 0 default
    CHECK(inst.config.at("discovery") == "off");  // user typed it
    CHECK(inst.config.at("map-file") == "none");  // user typed it
}

// ============================================================================
// apply_rom_defaults(): the ROMs a machine gets when the config names none,
// decided without a machine
// ============================================================================

TEST_CASE("apply_rom_defaults: fills the default MOS and language ROM",
          "[server_main][apply_rom_defaults]") {
    using Memory = MachineType::Memory;
    ServerConfig<MachineType> config;

    apply_rom_defaults(config);

    CHECK(config.machine.mos_filepath == Memory::DEFAULT_MOS_ROM);
    REQUIRE(config.machine.rom_slots.count(Memory::DEFAULT_LANGUAGE_SLOT) == 1);
    CHECK(config.machine.rom_slots[Memory::DEFAULT_LANGUAGE_SLOT] == Memory::DEFAULT_LANGUAGE_ROM);
}

TEST_CASE("apply_rom_defaults: leaves a configured MOS and language slot alone",
          "[server_main][apply_rom_defaults]") {
    using Memory = MachineType::Memory;
    ServerConfig<MachineType> config;
    config.machine.mos_filepath = "my-mos.rom";
    config.machine.rom_slots[Memory::DEFAULT_LANGUAGE_SLOT] = EMPTY_SLOT_MARKER;

    apply_rom_defaults(config);

    CHECK(config.machine.mos_filepath == "my-mos.rom");
    CHECK(config.machine.rom_slots[Memory::DEFAULT_LANGUAGE_SLOT] == EMPTY_SLOT_MARKER);
}

// ============================================================================
// load_roms() tests
// ============================================================================

#ifdef BEEBIUM_ROM_DIR
// Helper to set up config for testing
// For machines with a default DFS (like Model B+), this would clear the DFS slot
// to avoid loading a ROM that might not exist in the test environment.
// Model B has no default DFS since it has no FDC by default.
void setup_test_config(ServerConfig<MachineType>& /*config*/) {
    // Model B has no default DFS ROM, so nothing to clear
}

TEST_CASE("load_roms: applies default MOS ROM when not specified", "[server_main][load_roms]") {
    using Memory = MachineType::Memory;
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);
    // config.machine.mos_filepath is empty, should use default

    load_roms(machine, config);

    REQUIRE(config.machine.mos_filepath == Memory::DEFAULT_MOS_ROM);
}

TEST_CASE("load_roms: uses specified MOS ROM filepath", "[server_main][load_roms]") {
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);
    config.machine.mos_filepath = "acorn-mos_1_20.rom";  // Explicit MOS

    load_roms(machine, config);

    REQUIRE(config.machine.mos_filepath == "acorn-mos_1_20.rom");
}

TEST_CASE("load_roms: applies default language ROM when slot not overridden", "[server_main][load_roms]") {
    using Memory = MachineType::Memory;
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);

    load_roms(machine, config);

    REQUIRE(config.machine.rom_slots.count(Memory::DEFAULT_LANGUAGE_SLOT) == 1);
    REQUIRE(config.machine.rom_slots[Memory::DEFAULT_LANGUAGE_SLOT] == Memory::DEFAULT_LANGUAGE_ROM);
}

TEST_CASE("load_roms: does not override user-specified language slot", "[server_main][load_roms]") {
    using Memory = MachineType::Memory;
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);
    config.machine.rom_slots[Memory::DEFAULT_LANGUAGE_SLOT] = "acorn-mos_1_20.rom";  // Use MOS as test ROM

    load_roms(machine, config);

    // Should not have been overwritten with default
    REQUIRE(config.machine.rom_slots[Memory::DEFAULT_LANGUAGE_SLOT] == "acorn-mos_1_20.rom");
}

namespace {

// A 32K image whose halves hold 'a' and 'b', written to `filepath`.
void write_two_bank_image(const std::filesystem::path& filepath) {
    std::vector<uint8_t> bytes(32768, uint8_t('a'));
    std::fill(bytes.begin() + 16384, bytes.end(), uint8_t('b'));
    std::ofstream(filepath, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

}  // namespace

TEST_CASE("load_roms: a PALPROM is fitted as a carrier in one socket",
          "[server_main][load_roms][palprom]") {
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);
    beebium::test::ScopedTempDir dir("beebium-palprom-load-");
    const auto image_filepath = dir.path() / "pal.rom";
    write_two_bank_image(image_filepath);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);
    config.machine.rom_slots[13] = image_filepath.string();
    config.machine.palprom_slots[13] = beebium::PalpromSpec{
        beebium::PalpromWindow::Full16K,
        {beebium::PalpromTrigger{0x3FE0, 0x3FC0, 0, std::nullopt, std::nullopt},
         beebium::PalpromTrigger{0x3FE0, 0x3FE0, 1, std::nullopt, std::nullopt}}};
    load_roms(machine, config);

    auto& sideways = machine.state().memory.sideways;
    REQUIRE(sideways.socket(beebium::AliasedBankedMemory::slot_to_socket(13)).carrier());
    CHECK(sideways.slot_info(13).type == beebium::SlotType::Rom);
    CHECK(sideways.peek_bank(13, 0x3FE0) == 'a');
    CHECK(sideways.read_bank(13, 0x3FE0) == 'b');
    CHECK(sideways.read_bank(13, 0x0000) == 'b');
    CHECK(sideways.read_bank(13, 0x3FC0) == 'a');
}

TEST_CASE("load_roms: a ROM image larger than 16K fitted by its path is refused",
          "[server_main][load_roms][palprom]") {
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);
    beebium::test::ScopedTempDir dir("beebium-palprom-load-");
    const auto image_filepath = dir.path() / "inter-word.rom";
    write_two_bank_image(image_filepath);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);
    config.machine.rom_slots[13] = image_filepath.string();
    try {
        load_roms(machine, config);
        FAIL("a 32K image by path was fitted");
    } catch (const std::runtime_error& e) {
        CHECK(std::string(e.what()) ==
              "inter-word.rom is 32K; a PALPROM is fitted from the library, whose sidecar says "
              "how it switches banks.");
    }
}

TEST_CASE("load_roms: handles empty slot marker", "[server_main][load_roms]") {
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);
    config.machine.rom_slots[10] = EMPTY_SLOT_MARKER;

    // Should not throw
    REQUIRE_NOTHROW(load_roms(machine, config));
}

TEST_CASE("load_roms: loads MOS ROM into machine memory", "[server_main][load_roms]") {
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);

    // Should not throw
    REQUIRE_NOTHROW(load_roms(machine, config));

    // After load_roms, can read from the MOS ROM area (0xC000-0xFFFF)
    // The reset vector at 0xFFFC/0xFFFD should contain the entry point
    // (MOS 1.20 reset vector is $D9CD)
    uint8_t reset_low = machine.state().memory.read(0xFFFC);
    uint8_t reset_high = machine.state().memory.read(0xFFFD);
    uint16_t reset_vector = reset_low | (reset_high << 8);

    // MOS 1.20 reset vector should be in the range 0xC000-0xFFFF
    REQUIRE(reset_vector >= 0xC000);
}

TEST_CASE("load_roms: preset sideways DFS loads into slot 14",
          "[server_main][load_roms][preset][sideways]") {
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    MachineType machine;
    ServerConfig<MachineType> config;
    setup_test_config(config);

    // A "Model B (Disc)" preset: plain Model B has no default DFS, so the
    // preset must supply one. apply_preset stages it; merge folds it in.
    PresetConfig preset;
    preset.sideways = {
        SidewaysConfig{14, SidewaysSlotType::Rom, "acorn-dfs_2_26.rom"},
    };
    apply_preset(config, preset);
    merge_preset_sideways_configs(config);

    REQUIRE(config.machine.rom_slots[14] == "acorn-dfs_2_26.rom");
    REQUIRE_NOTHROW(load_roms(machine, config));
}

// ============================================================================
// install_disc_controller() tests
// ============================================================================

TEST_CASE("install_disc_controller: returns nullopt when no FDC specified", "[server_main][install_disc_controller]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    // config.machine.fdc_type is empty

    auto result = install_disc_controller(machine, config);

    REQUIRE_FALSE(result.has_value());
}

TEST_CASE("install_disc_controller: returns nullopt for 'none' type", "[server_main][install_disc_controller]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    config.machine.fdc_type = "none";

    auto result = install_disc_controller(machine, config);

    REQUIRE_FALSE(result.has_value());
}

TEST_CASE("install_disc_controller: installs valid FDC type", "[server_main][install_disc_controller]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    config.machine.fdc_type = "acorn-1770";

    auto result = install_disc_controller(machine, config);

    REQUIRE_FALSE(result.has_value());
    // Machine should now have a disc controller installed
    REQUIRE(machine.state().memory.has_disc_controller());
}

TEST_CASE("install_disc_controller: returns error for unknown FDC type", "[server_main][install_disc_controller]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    config.machine.fdc_type = "unknown-controller";

    auto result = install_disc_controller(machine, config);

    REQUIRE(result.has_value());
    REQUIRE(*result == 1);
}

// ============================================================================
// load_disc_images() tests
// ============================================================================

TEST_CASE("load_disc_images: handles empty floppy paths (no-op)", "[server_main][load_disc_images]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    // config.machine.floppy_filepaths are empty

    // Should not throw
    REQUIRE_NOTHROW(load_disc_images(
        machine, config,
        DiscPaths::CopyDestination{std::filesystem::temp_directory_path(), std::nullopt}));
}

// ============================================================================
// apply_startup_options() tests
// ============================================================================

TEST_CASE("apply_startup_options: does nothing when no options set", "[server_main][apply_startup_options]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    // All startup options are at default values

    // Should not throw
    REQUIRE_NOTHROW(apply_startup_options(machine, config));
}

TEST_CASE("apply_startup_options: sets raw links when specified", "[server_main][apply_startup_options]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    config.machine.raw_links = 0xAB;

    apply_startup_options(machine, config);

    REQUIRE(machine.state().memory.startup_options() == 0xAB);
}

TEST_CASE("apply_startup_options: sets screen mode when specified", "[server_main][apply_startup_options]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    config.machine.screen_mode = 4;
    config.machine.screen_mode_set = true;

    apply_startup_options(machine, config);

    // Screen mode is encoded in bits 0-2 of startup options
    uint8_t startup = machine.state().memory.startup_options();
    REQUIRE((startup & 0x07) == 4);
}

TEST_CASE("apply_startup_options: sets auto-boot when specified", "[server_main][apply_startup_options]") {
    MachineType machine;
    ServerConfig<MachineType> config;
    config.machine.auto_boot = true;
    config.machine.auto_boot_set = true;

    // Should not throw
    REQUIRE_NOTHROW(apply_startup_options(machine, config));
}
#endif

// ============================================================================
// Signal handler tests
// ============================================================================

#include <beebium/server/Platform.hpp>
#include <chrono>
#include <csignal>
#include <future>
#include <thread>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {

// Deliver a shutdown request the way the operating system would, so these
// tests exercise the real handler rather than calling the callback directly.
// On Windows the console control handler is what the OS invokes, and it runs
// on a thread of the OS's choosing; raising a console event from a test
// process is unreliable, so the handler is entered directly.
void raise_shutdown_signal() {
#ifdef _WIN32
    beebium::server::platform::detail::console_ctrl_handler(CTRL_BREAK_EVENT);
#else
    std::raise(SIGTERM);
#endif
}

}  // namespace

TEST_CASE("shutdown handler: callback runs without the main thread polling",
          "[server_main][signal]") {
    // The signal handler may do only async-signal-safe work, so the callback
    // runs on a dispatch thread. Nothing here polls or pumps a loop: the point
    // is that shutdown does not depend on the main thread making progress.
    std::promise<void> called;
    auto called_future = called.get_future();
    std::atomic<bool> fired{false};
    beebium::server::platform::install_shutdown_handler([&called, &fired] {
        if (!fired.exchange(true)) {
            called.set_value();
        }
    });

    raise_shutdown_signal();

    REQUIRE(called_future.wait_for(std::chrono::seconds(2)) ==
            std::future_status::ready);

    beebium::server::platform::remove_shutdown_handler();
}

TEST_CASE("shutdown handler: no callback runs without a signal",
          "[server_main][signal]") {
    std::atomic<bool> callback_called{false};
    beebium::server::platform::install_shutdown_handler([&callback_called] {
        callback_called = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    REQUIRE_FALSE(callback_called.load());

    beebium::server::platform::remove_shutdown_handler();
}

TEST_CASE("shutdown handler: request_shutdown takes the signal's path",
          "[server_main][signal][exit-with-parent]") {
    // A shutdown asked for from inside the process (#254) runs the installed
    // callback exactly as SIGTERM does, on the dispatch thread.
    std::promise<void> called;
    auto called_future = called.get_future();
    std::atomic<bool> fired{false};
    beebium::server::platform::install_shutdown_handler([&called, &fired] {
        if (!fired.exchange(true)) {
            called.set_value();
        }
    });

    beebium::server::platform::request_shutdown();

    REQUIRE(called_future.wait_for(std::chrono::seconds(2)) ==
            std::future_status::ready);
    beebium::server::platform::remove_shutdown_handler();
}

TEST_CASE("shutdown handler: the end of the watched input requests shutdown",
          "[server_main][signal][exit-with-parent]") {
    // --exit-with-parent: the server watches stdin, a pipe its launcher
    // holds. Bytes on it change nothing; its end, however the launcher
    // ended, is a shutdown. A pipe stands in for stdin here.
    int fds[2];
#ifdef _WIN32
    REQUIRE(_pipe(fds, 256, _O_BINARY) == 0);
#else
    REQUIRE(::pipe(fds) == 0);
#endif
    std::promise<void> called;
    auto called_future = called.get_future();
    std::atomic<bool> fired{false};
    beebium::server::platform::install_shutdown_handler([&called, &fired] {
        if (!fired.exchange(true)) {
            called.set_value();
        }
    });

    beebium::server::platform::request_shutdown_at_end_of_input(fds[0]);
    const char bytes[] = "anything";
#ifdef _WIN32
    REQUIRE(_write(fds[1], bytes, sizeof bytes) == static_cast<int>(sizeof bytes));
#else
    REQUIRE(::write(fds[1], bytes, sizeof bytes) == static_cast<ssize_t>(sizeof bytes));
#endif
    CHECK(called_future.wait_for(std::chrono::milliseconds(200)) ==
          std::future_status::timeout);

#ifdef _WIN32
    _close(fds[1]);
#else
    ::close(fds[1]);
#endif
    REQUIRE(called_future.wait_for(std::chrono::seconds(2)) ==
            std::future_status::ready);
    beebium::server::platform::remove_shutdown_handler();
    // The watcher has returned, so its end of the pipe is free to close.
#ifdef _WIN32
    _close(fds[0]);
#else
    ::close(fds[0]);
#endif
}

namespace {

// Descriptor helpers spelled once for the CRT on Windows and POSIX.
#ifdef _WIN32
int make_pipe(int fds[2]) { return _pipe(fds, 256, _O_BINARY); }
void close_fd(int fd) { _close(fd); }
int dup_fd(int fd) { return _dup(fd); }
void dup2_fd(int from, int to) { _dup2(from, to); }
long write_fd(int fd, const char* bytes, unsigned count) { return _write(fd, bytes, count); }
#else
int make_pipe(int fds[2]) { return ::pipe(fds); }
void close_fd(int fd) { ::close(fd); }
int dup_fd(int fd) { return ::dup(fd); }
void dup2_fd(int from, int to) { ::dup2(from, to); }
long write_fd(int fd, const char* bytes, unsigned count) {
    return static_cast<long>(::write(fd, bytes, count));
}
#endif

}  // namespace

TEST_CASE("shutdown handler: a released server outlives its launcher's pipes",
          "[server_main][signal][exit-with-parent]") {
    // ReleaseFromLauncher (#254): the end of the watched input no longer
    // means shutdown, and a write to stderr, a pipe whose reader (the
    // launcher) has gone, still succeeds -- it goes to the null device --
    // where it would otherwise raise SIGPIPE and end the process.
    namespace platform = beebium::server::platform;
    std::atomic<bool> fired{false};
    platform::install_shutdown_handler([&fired] { fired = true; });

    int watched[2];
    REQUIRE(make_pipe(watched) == 0);
    platform::request_shutdown_at_end_of_input(watched[0]);

    const int saved_stdout = dup_fd(1);
    const int saved_stderr = dup_fd(2);
    int orphaned[2];
    REQUIRE(make_pipe(orphaned) == 0);
    dup2_fd(orphaned[1], 2);
    close_fd(orphaned[1]);
    close_fd(orphaned[0]);  // the launcher, reading stderr, has gone

    CHECK(platform::release_from_launcher());
    CHECK_FALSE(platform::release_from_launcher());  // once only
    const long written = write_fd(2, "x", 1);

    close_fd(watched[1]);  // the launcher's end of stdin closes
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    dup2_fd(saved_stdout, 1);
    dup2_fd(saved_stderr, 2);
    close_fd(saved_stdout);
    close_fd(saved_stderr);
    close_fd(watched[0]);
    platform::remove_shutdown_handler();
    // Process-wide state: leave the next test a launcher still attached.
    platform::detail::g_released_from_launcher = false;
    platform::detail::g_input_watch_armed = false;

    CHECK(written == 1);
    CHECK_FALSE(fired.load());
}

TEST_CASE("validate_config: --exit-with-parent is refused with --wait=cli",
          "[server_main][validate_config][exit-with-parent]") {
    ServerConfig<MachineType> config;
    config.launch.exit_with_parent = true;
    config.launch.wait_mode = WaitMode::Api;
    CHECK_FALSE(validate_config<MachineType>(config).has_value());

    config.launch.wait_mode = WaitMode::Cli;
    const auto error = validate_config<MachineType>(config);
    REQUIRE(error.has_value());
    CHECK(error->find("--exit-with-parent") != std::string::npos);
    CHECK(error->find("--wait=cli") != std::string::npos);
}

TEST_CASE("shutdown handler: remove_shutdown_handler leaves no callback in flight",
          "[server_main][signal]") {
    // Callbacks capture objects owned by the caller's stack frame, so the
    // caller must be able to destroy them once the handler is removed. That
    // requires removal to wait out any invocation already running.
    std::atomic<bool> inside_callback{false};
    std::atomic<bool> callback_finished{false};
    beebium::server::platform::install_shutdown_handler(
        [&inside_callback, &callback_finished] {
            inside_callback = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            callback_finished = true;
        });

    raise_shutdown_signal();
    // Wait until the callback is definitely running, then remove the handler.
    for (int i = 0; i < 200 && !inside_callback.load(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(inside_callback.load());

    beebium::server::platform::remove_shutdown_handler();

    REQUIRE(callback_finished.load());
}

TEST_CASE("shutdown handler: stops a machine paused before the emulation loop",
          "[server_main][signal]") {
    // Reproduces the paused-server hang: a machine paused by --wait=api or by
    // the debugger blocks in wait_if_paused(), whose only exit condition is
    // request_shutdown(). If shutdown dispatch needed the emulation loop to
    // cycle, this wait could never end.
    MachineType machine;
    beebium::server::platform::install_shutdown_handler(
        [&machine] { machine.request_shutdown(); });

    machine.pause();
    auto waiting = std::async(std::launch::async,
                              [&machine] { return machine.wait_if_paused(); });

    raise_shutdown_signal();

    bool released = waiting.wait_for(std::chrono::seconds(2)) ==
                    std::future_status::ready;
    if (!released) {
        // Release the blocked thread so this test cannot hang the run when it
        // fails, then report the failure.
        machine.request_shutdown();
        waiting.wait();
    }
    beebium::server::platform::remove_shutdown_handler();
    REQUIRE(released);
    REQUIRE(machine.shutdown_requested());
}

// ============================================================================
// Interruptible stdin wait (WaitMode::Cli)
// ============================================================================

namespace {

// Redirects stdin to a pipe for the duration of the scope, so the wait under
// test can be fed a line -- or starved of one -- deterministically.
class StdinPipe {
public:
    StdinPipe() {
#ifdef _WIN32
        saved_ = GetStdHandle(STD_INPUT_HANDLE);
        CreatePipe(&read_, &write_, NULL, 0);
        SetStdHandle(STD_INPUT_HANDLE, read_);
#else
        saved_ = dup(STDIN_FILENO);
        int fds[2];
        REQUIRE(pipe(fds) == 0);
        read_ = fds[0];
        write_ = fds[1];
        dup2(read_, STDIN_FILENO);
#endif
    }

    ~StdinPipe() {
#ifdef _WIN32
        SetStdHandle(STD_INPUT_HANDLE, saved_);
        CloseHandle(write_);
        CloseHandle(read_);
#else
        dup2(saved_, STDIN_FILENO);
        close(saved_);
        close(write_);
        close(read_);
#endif
    }

    void write_line() {
        const char line[] = "\n";
#ifdef _WIN32
        DWORD written = 0;
        WriteFile(write_, line, 1, &written, NULL);
#else
        ssize_t written = ::write(write_, line, 1);
        (void)written;
#endif
    }

    StdinPipe(const StdinPipe&) = delete;
    StdinPipe& operator=(const StdinPipe&) = delete;

private:
#ifdef _WIN32
    HANDLE saved_ = INVALID_HANDLE_VALUE;
    HANDLE read_ = INVALID_HANDLE_VALUE;
    HANDLE write_ = INVALID_HANDLE_VALUE;
#else
    int saved_ = -1;
    int read_ = -1;
    int write_ = -1;
#endif
};

}  // namespace

TEST_CASE("Cli wait: abandons the wait when asked to stop", "[server_main][signal]") {
    // --wait=cli blocks before the emulation loop exists. A blocking read is
    // restarted after a handled signal, so the wait has to poll the flag the
    // shutdown handler clears -- otherwise a server waiting for RETURN can
    // never be told to stop.
    StdinPipe stdin_pipe;
    std::atomic<bool> keep_waiting{true};

    auto waiting = std::async(std::launch::async, [&keep_waiting] {
        return beebium::server::platform::wait_for_line_or_abandon(keep_waiting);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    keep_waiting = false;

    REQUIRE(waiting.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    REQUIRE_FALSE(waiting.get());
}

TEST_CASE("Cli wait: returns when a line arrives", "[server_main][signal]") {
    StdinPipe stdin_pipe;
    std::atomic<bool> keep_waiting{true};

    auto waiting = std::async(std::launch::async, [&keep_waiting] {
        return beebium::server::platform::wait_for_line_or_abandon(keep_waiting);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    stdin_pipe.write_line();

    REQUIRE(waiting.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    REQUIRE(waiting.get());
    REQUIRE(keep_waiting.load());
}

TEST_CASE("signal handler: invoke_shutdown sets g_running false and interrupts waits",
          "[server_main][signal]") {
    // Reset g_running
    g_running = true;

    MachineType machine;
    bool pacing_stopped = false;

    g_request_machine_shutdown = [&machine]() { machine.request_shutdown(); };
    g_request_pacing_stop = [&pacing_stopped]() { pacing_stopped = true; };
    g_notify_clients_shutdown = nullptr;

    invoke_shutdown();

    REQUIRE_FALSE(g_running);
    REQUIRE(machine.shutdown_requested());
    REQUIRE(pacing_stopped);

    // Clean up
    g_request_machine_shutdown = nullptr;
    g_request_pacing_stop = nullptr;
    g_running = true;
}

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

TEST_CASE("stderr_accepts_nonblocking_write reflects pipe writability",
          "[server_main]") {
    // The emulation loop calls this before its pacing log so a piped, undrained
    // stderr that has filled up cannot block write() and freeze emulation --
    // the fault that hangs an app-launched server. A full pipe must read as
    // "would block" (skip the log); draining it must restore writability.
    int saved_stderr = dup(STDERR_FILENO);
    REQUIRE(saved_stderr >= 0);

    int fds[2];
    REQUIRE(pipe(fds) == 0);
    // Non-blocking write end so filling it here cannot block the test itself.
    fcntl(fds[1], F_SETFL, O_NONBLOCK);
    char junk[4096];
    while (write(fds[1], junk, sizeof(junk)) > 0) { /* fill the buffer */ }

    // Point stderr at the now-full pipe.
    REQUIRE(dup2(fds[1], STDERR_FILENO) >= 0);
    // A pipe is not a terminal, so the log would be suppressed on this ground
    // alone -- and it would block, so the writability gate rejects it too.
    CHECK_FALSE(beebium::server::stderr_is_terminal());
    CHECK_FALSE(beebium::server::stderr_accepts_nonblocking_write());

    // Draining frees space, so it becomes writable again -- but how much has to
    // go before the kernel says so scales with the pipe's capacity, which is not
    // the same everywhere (64 KiB on most hosts, 256 KiB on a Raspberry Pi
    // kernel). So drain until it reports writable rather than assuming one read
    // is enough, and bound the attempts so a genuine never-writable pipe fails
    // the test instead of hanging it. Retry a signal-interrupted read rather
    // than mistaking EINTR for a drained pipe under load on a busy runner.
    char sink[8192];
    bool writable = false;
    long total_drained = 0;
    for (int attempt = 0; attempt < 64 && !writable; ++attempt) {
        ssize_t drained;
        do {
            drained = read(fds[0], sink, sizeof(sink));
        } while (drained < 0 && errno == EINTR);
        REQUIRE(drained > 0);
        total_drained += drained;
        writable = beebium::server::stderr_accepts_nonblocking_write();
    }
    INFO("drained " << total_drained << " bytes");
    CHECK(writable);

    dup2(saved_stderr, STDERR_FILENO);
    close(saved_stderr);
    close(fds[0]);
    close(fds[1]);
}

TEST_CASE("SIGTERM: terminates a paused server process within 2 seconds",
          "[server_main][signal][integration]") {
    // Fork a child that parks in the wait a paused machine uses, with nothing
    // polling. This is the shape of a server started with --wait=api, or one
    // the debugger has stopped: if signal dispatch depended on the emulation
    // loop cycling, the child would need SIGKILL.
    pid_t child = fork();
    REQUIRE(child >= 0);

    if (child == 0) {
        MachineType machine;
        beebium::server::platform::install_shutdown_handler(
            [&machine] { machine.request_shutdown(); });

        machine.pause();
        machine.wait_if_paused();  // Returns only once shutdown is requested.

        _exit(0);
    }

    // Parent: give child time to start, then send SIGTERM
    usleep(100000);  // 100ms
    kill(child, SIGTERM);

    // Wait for child to exit (timeout 2 seconds)
    int status = 0;
    bool exited = false;
    for (int i = 0; i < 40; ++i) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) {
            exited = true;
            break;
        }
        usleep(50000);  // 50ms
    }

    if (!exited) {
        kill(child, SIGKILL);
        waitpid(child, &status, 0);
    }

    REQUIRE(exited);
    REQUIRE(WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) == 0);
}
#endif

// ============================================================================
// One machine assembly, one run mechanism (release-blocking regression: the
// capture-screenshot subcommand used to build its own extension-less machine,
// so a Tube preset rendered the host banner). assemble_machine is the single
// assembly and step_emulation the single stepper that every subcommand uses.
// ============================================================================

TEST_CASE("assemble_machine boots a host with no coprocessor when none is configured",
          "[server_main][assemble]") {
    // Mirror the subcommand: point ROM resolution at the test ROM dir before
    // assembling (assemble_machine loads ROMs but does not set the directory).
    RomPaths::set_rom_directory(BEEBIUM_ROM_DIR);

    ServerConfig<MachineType> config;  // no extension instances

    auto outcome = assemble_machine<MachineType>(config, /*with_audio=*/false);
    REQUIRE(outcome.assembled);
    auto& am = *outcome.assembled;

    // No --tube-* extension was requested, so no coprocessor is installed.
    CHECK(am.coprocessor == nullptr);

    // The assembled machine boots the host banner when driven through the SAME
    // stepper the serving and screenshot loops use. Read MODE 7 the way the
    // server's GetScreenText does, via the teletext grid.
    beebium::TeletextGrid grid;
    am.machine.state().memory.saa5050.set_teletext_grid(&grid);

    // ~4 emulated seconds (2 MHz), well past the boot banner.
    for (int i = 0; i < 200; ++i) {
        step_emulation(am.machine, /*speed_multiplier=*/1.0, /*on_parked=*/[] {},
                       []() -> uint64_t { return 40000; });
    }

    const std::string banner = beebium::teletext_text(grid);
    INFO("banner:\n" << banner);
    CHECK(banner.find("BBC") != std::string::npos);    // host boot banner
    CHECK(banner.find("TUBE") == std::string::npos);   // no coprocessor banner

    am.extension_registry.shutdown();
}

TEST_CASE("The server constructs a MachineType in exactly one place",
          "[server_main][assemble][guard]") {
    // The whole point of assemble_machine is that a MachineType is built for
    // running in ONE place -- its AssembledMachine member -- so a subcommand
    // cannot acquire a divergent assembly. Guard that by construction count:
    // across every server header, the only `MachineType machine;` is that
    // struct member, in MachineAssembly.hpp.
    std::map<std::string, size_t> counts;
    size_t count = 0;
    for (const auto& entry :
         std::filesystem::directory_iterator(BEEBIUM_SERVER_HEADERS_DIRPATH)) {
        if (entry.path().extension() != ".hpp") continue;
        std::ifstream f(entry.path());
        REQUIRE(f);
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string src = ss.str();
        for (size_t pos = 0; (pos = src.find("MachineType machine;", pos)) != std::string::npos;
             pos += 1) {
            ++counts[entry.path().filename().string()];
            ++count;
        }
    }
    INFO("occurrences of 'MachineType machine;' in the server headers: " << count);
    CHECK(count == 1);
    CHECK(counts["MachineAssembly.hpp"] == 1);
}

// ============================================================================
// File references: a launch's container, floppies and ROMs by the one rule
// ============================================================================

TEST_CASE("a launch's references are written in its preset's directory, else the cwd",
          "[server_main][resource_paths]") {
    beebium::test::ScopedTempDir root("beebium_container_");
    std::filesystem::create_directories(root / "presets" / "as-dir");
    std::ofstream(root / "presets" / "x.preset.beebium") << "{}";
    std::ofstream(root / "presets" / "as-dir" / "preset.json") << "{}";
    std::string error;

    LaunchSettings launch;
    CHECK(launch.reference_container().dirpath() == std::filesystem::current_path());
    launch.preset = PresetSource::open(root / "presets" / "x.preset.beebium", error);
    REQUIRE(launch.preset.has_value());
    CHECK(launch.reference_container().dirpath() == root / "presets");
    // A directory preset's references are written in the directory itself.
    launch.preset = PresetSource::open(root / "presets" / "as-dir", error);
    REQUIRE(launch.preset.has_value());
    CHECK(launch.reference_container().dirpath() == root / "presets" / "as-dir");
}

namespace {

// A container, a per-user directory and a system ROM directory (the explicit
// ROM directory), all empty.
struct ReferenceTree {
    beebium::test::ScopedTempDir root{"beebium_references_"};
    std::filesystem::path container = root / "container";
    std::filesystem::path user = root / "user";
    std::filesystem::path system = root / "system";
    beebium::test::ScopedEnv user_env{"BEEBIUM_USER_DIRPATH", user.string()};

    ReferenceTree() {
        for (const auto& d : {container / "sub", user / "discs", user / "roms", system}) {
            std::filesystem::create_directories(d);
        }
        RomPaths::set_rom_directory(system);
    }
    ~ReferenceTree() { RomPaths::clear_rom_directory(); }

    // An empty single-sided 80-track DFS image.
    static void put_floppy(const std::filesystem::path& filepath) {
        std::ofstream image(filepath, std::ios::binary);
        image << std::string(80 * 10 * 256, '\0');
    }
    static void put_rom(const std::filesystem::path& filepath) {
        std::ofstream(filepath, std::ios::binary) << std::string(16384, '\xff');
    }
};

// The file a floppy reference loads, copying into `machine` what the launch
// copies (launched from `template_dirpath` when given), or nullopt when the
// load fails.
std::optional<std::filesystem::path> floppy_loaded(
    const std::string& reference, const std::filesystem::path& container,
    const std::filesystem::path& machine,
    std::optional<std::filesystem::path> template_dirpath = std::nullopt) {
    beebium::DiscDrive drive;
    if (load_single_disc(drive, 0, reference, container,
                         DiscPaths::CopyDestination{machine, std::move(template_dirpath)})) {
        return std::nullopt;
    }
    return beebium::DiscUrl::parse(drive.source_url())->to_filepath();
}

}  // namespace

TEST_CASE("a floppy found by search is loaded from the machine's own copy",
          "[server_main][disc][resource_paths]") {
    ReferenceTree t;
    const auto machine = t.root / "machine";
    ReferenceTree::put_floppy(t.user / "discs" / "game.ssd");
    CHECK(floppy_loaded("game.ssd", t.container, machine) == machine / "game.ssd");
    CHECK_FALSE(floppy_loaded("nope.ssd", t.container, machine).has_value());
}

TEST_CASE("a floppy's path is the template's copy within it, the user's file outside it",
          "[server_main][disc][resource_paths]") {
    ReferenceTree t;
    const auto machine = t.root / "machine";
    const auto game = t.container / "sub" / "game.ssd";
    ReferenceTree::put_floppy(game);
    CHECK(floppy_loaded("sub/game.ssd", t.container, machine, t.container) ==
          machine / "sub" / "game.ssd");
    // Outside the template, or with none (the command line): in place.
    CHECK(floppy_loaded(game.string(), t.root.path(), machine, t.root / "other") == game);
    CHECK(floppy_loaded("sub/game.ssd", t.container, machine) == game);
    beebium::test::ScopedEnv home("HOME", t.container.string());
    CHECK(floppy_loaded("~/sub/game.ssd", t.root.path(), machine, t.root / "other") == game);
}

TEST_CASE("a preset's MOS and sideways ROMs are found beside the preset",
          "[server_main][load_roms][resource_paths]") {
    ReferenceTree t;
    ReferenceTree::put_rom(t.container / "my-mos.rom");
    ReferenceTree::put_rom(t.container / "my-dfs.rom");
    std::filesystem::copy_file(std::filesystem::path(BEEBIUM_ROM_DIR) / "bbc-basic_2.rom",
                               t.system / "bbc-basic_2.rom");

    MachineType machine;
    ServerConfig<MachineType> config;
    std::ofstream(t.container / "p.preset.beebium") << "{}";
    std::string error;
    config.launch.preset = PresetSource::open(t.container / "p.preset.beebium", error);
    REQUIRE(config.launch.preset.has_value());
    config.machine.mos_filepath = "my-mos.rom";
    config.machine.rom_slots[14] = "my-dfs.rom";
    std::ostringstream said;
    auto* previous = std::cout.rdbuf(said.rdbuf());
    load_roms(machine, config);
    std::cout.rdbuf(previous);

    // load_roms prints each path as a path streams: quoted, and on Windows
    // with each backslash doubled.
    auto as_printed = [](const std::filesystem::path& path) {
        std::ostringstream printed;
        printed << path;
        return printed.str();
    };
    CHECK(said.str().find(as_printed(t.container / "my-mos.rom")) != std::string::npos);
    CHECK(said.str().find(as_printed(t.container / "my-dfs.rom")) != std::string::npos);
}

// ============================================================================
// load_single_disc: the URL a drive records for a disc loaded by path
// ============================================================================

TEST_CASE("load_single_disc records a path as the file URL DiscUrl spells",
          "[server_main][disc]") {
    beebium::test::ScopedTempDir temp_dir("beebium_load_disc_");
    // A space in the name shows the URL is DiscUrl's (percent-encoded), not
    // "file://" pasted onto the path.
    const auto image_filepath = temp_dir / "my game.ssd";
    {
        std::ofstream image(image_filepath, std::ios::binary);
        image << std::string(80 * 10 * 256, '\0');
    }

    beebium::DiscDrive drive;
    REQUIRE_FALSE(load_single_disc(drive, 0, image_filepath.string(), temp_dir.path(),
                                   DiscPaths::CopyDestination{temp_dir / "machine", std::nullopt})
                      .has_value());

    const auto& url = drive.source_url();
    CHECK(url == beebium::DiscUrl::from_filepath(image_filepath).url());
    // file:///path on Unix, file:///C:/path on Windows: never file://C:\path.
    CHECK(url.rfind("file:///", 0) == 0);
    CHECK(url.find('\\') == std::string::npos);
    CHECK(url.find(' ') == std::string::npos);
    const auto parsed = beebium::DiscUrl::parse(url);
    REQUIRE(parsed.has_value());
    CHECK(parsed->to_filepath() == image_filepath);
}

TEST_CASE("load_single_disc records a URL as given", "[server_main][disc]") {
    beebium::test::ScopedTempDir temp_dir("beebium_load_disc_");
    const auto image_filepath = temp_dir / "game.ssd";
    {
        std::ofstream image(image_filepath, std::ios::binary);
        image << std::string(80 * 10 * 256, '\0');
    }
    const auto url = beebium::DiscUrl::from_filepath(image_filepath).url();

    beebium::DiscDrive drive;
    REQUIRE_FALSE(load_single_disc(drive, 0, url, temp_dir.path(),
                                   DiscPaths::CopyDestination{temp_dir / "machine", std::nullopt})
                      .has_value());
    CHECK(drive.source_url() == url);
}
