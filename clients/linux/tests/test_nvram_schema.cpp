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

// The nvram schema section and the configuration over the seed (client
// specification 5.11; docs/preset-schema.md, nvram), read from schemas
// captured from a server.

#include "preset/NvramSchema.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace beebium::linux_client;
using nlohmann::ordered_json;

namespace {

NvramSchema schema_of(const std::string& model) {
    std::ifstream file(std::filesystem::path(BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH) / (model + ".json"));
    std::stringstream text;
    text << file.rdbuf();
    const auto schema = PresetSchema::parse(text.str());
    REQUIRE(schema);
    const auto nvram = NvramSchema::from_schema(*schema);
    REQUIRE(nvram);
    return *nvram;
}

const NvramOption& option(const NvramSchema& schema, const std::string& key) {
    for (const auto& o : schema.options) {
        if (o.key == key) {
            return o;
        }
    }
    FAIL("no option " << key);
    static const NvramOption missing;
    return missing;
}

}  // namespace

TEST_CASE("A model with links has no nvram section", "[nvram]") {
    std::ifstream file(std::filesystem::path(BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH) / "model-b.json");
    std::stringstream text;
    text << file.rdbuf();
    const auto schema = PresetSchema::parse(text.str());
    REQUIRE(schema);
    CHECK_FALSE(NvramSchema::from_schema(*schema));
}

TEST_CASE("The Master's options are read in the schema's order, each by its kind", "[nvram]") {
    const NvramSchema schema = schema_of("master-128");
    CHECK(schema.label == "Configuration");
    // By key, not position: the vocabulary gains options.
    const auto position = [&](const std::string& key) {
        for (std::size_t i = 0; i < schema.options.size(); ++i) {
            if (schema.options[i].key == key) {
                return static_cast<int>(i);
            }
        }
        FAIL("no option " << key);
        return -1;
    };
    CHECK(position("station") < position("file"));
    CHECK(position("file") < position("lang"));
    CHECK(position("lang") < position("mode"));

    const auto& mode = option(schema, "mode");
    CHECK(mode.kind == NvramOption::Kind::number);
    CHECK(mode.label == "Screen mode");
    CHECK(mode.default_value == 7);
    CHECK_FALSE(mode.description.empty());
    CHECK(ranges_phrase(mode.ranges) == "from 0 to 7, or from 128 to 135");

    CHECK(option(schema, "boot").kind == NvramOption::Kind::flag);
    const auto& drive = option(schema, "drive");
    CHECK(drive.kind == NvramOption::Kind::choice);
    REQUIRE(drive.choices.size() == 2);
    CHECK(drive.choices[0].display_name() == "Hard disc");
    CHECK(drive.choices[0].value == "hard");

    const auto& tv_position = option(schema, "tv_position");
    CHECK(tv_position.kind == NvramOption::Kind::number);
    CHECK(ranges_accept(tv_position.ranges, -4));
    CHECK(option(schema, "tv_interlace").kind == NvramOption::Kind::flag);
    CHECK(option(schema, "mode").values.empty());

    const auto& baud = option(schema, "baud");
    CHECK(baud.kind == NvramOption::Kind::number);
    REQUIRE(baud.values.size() == 8);
    CHECK(baud.values[0].value == 1);
    CHECK(baud.values[0].display_name() == "75 baud");
    CHECK(baud.values[6].value == 7);
    CHECK(baud.values[6].display_name() == "9600 baud");

    const auto& unplug = option(schema, "unplug");
    CHECK(unplug.kind == NvramOption::Kind::banks);
    CHECK(unplug.all_banks().size() == 16);

    const auto& ignore = option(schema, "ignore");
    REQUIRE(ignore.none);
    CHECK(ignore.none->value == "none");
    CHECK(ignore.none->display_name() == "None");
}

TEST_CASE("An option that names a sideways slot is marked so, and others are not", "[nvram]") {
    std::ifstream file(std::filesystem::path(BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH) / "model-b-integra-b.json");
    std::stringstream text;
    text << file.rdbuf();
    ordered_json document = ordered_json::parse(text.str());
    for (auto& section : document["sections"]) {
        if (section["type"] == "nvram") {
            for (auto& item : section["options"]) {
                if (item["key"] == "file" || item["key"] == "lang") {
                    item["refers_to"] = "sideways_slot";
                }
            }
        }
    }
    const auto schema = PresetSchema::parse(document.dump());
    REQUIRE(schema);
    const auto nvram = NvramSchema::from_schema(*schema);
    REQUIRE(nvram);
    CHECK(option(*nvram, "file").names_slot());
    CHECK(option(*nvram, "lang").names_slot());
    CHECK(option(*nvram, "lang").kind == NvramOption::Kind::numbers);
    CHECK_FALSE(option(*nvram, "mode").names_slot());
    CHECK_FALSE(option(*nvram, "unplug").names_slot());
}

TEST_CASE("The station belongs to Econet and is not edited here", "[nvram]") {
    const NvramSchema schema = schema_of("master-128");
    CHECK(option(schema, "station").preset_key == "econet.station");
    for (const NvramOption* editable : schema.editable_options()) {
        CHECK(editable->key != "station");
    }
    CHECK(schema.editable_options().size() == schema.options.size() - 1);
}

TEST_CASE("A kind this version does not know is kept, by label", "[nvram]") {
    auto text = R"({"sections": [{"type": "nvram", "label": "Configuration", "options": [
        {"key": "colour", "label": "Palette", "kind": "palette", "default": 3}]}]})";
    const auto schema = PresetSchema::parse(text);
    REQUIRE(schema);
    const auto nvram = NvramSchema::from_schema(*schema);
    REQUIRE(nvram);
    REQUIRE(nvram->options.size() == 1);
    CHECK(nvram->options[0].kind == NvramOption::Kind::unknown);
    CHECK(nvram->options[0].kind_name == "palette");
    CHECK(nvram->options[0].label == "Palette");
}

TEST_CASE("A number is accepted only within its ranges, and a refusal names them", "[nvram]") {
    const std::vector<NvramRange> ranges{{0, 7}, {128, 135}};
    CHECK(parse_in_ranges(ranges, " 129 ") == 129);
    CHECK_FALSE(parse_in_ranges(ranges, "9"));
    CHECK_FALSE(parse_in_ranges(ranges, "7x"));
    CHECK_FALSE(parse_in_ranges(ranges, ""));
    CHECK(ranges_refusal(ranges, "9", "Screen mode") ==
          "Screen mode must be a whole number from 0 to 7, or from 128 to 135, so \u201C9\u201D was not accepted.");
}

TEST_CASE("Several numbers are read from a list, or one number for all", "[nvram]") {
    const NvramSchema schema = schema_of("model-b-integra-b");
    const auto& lang = option(schema, "lang");
    CHECK(lang.integers(ordered_json::parse("[3, 12]")) == std::vector<int>{3, 12});
    CHECK(lang.integers(ordered_json(5)) == std::vector<int>{5, 5});
}

TEST_CASE("Banks are listed in bank order", "[nvram]") {
    ordered_json banks = ordered_json::array();
    banks = with_bank(banks, 9, true);
    banks = with_bank(banks, 2, true);
    CHECK(banks == ordered_json::parse("[2, 9]"));
    CHECK(with_bank(banks, 9, false) == ordered_json::parse("[2]"));
}

TEST_CASE("Only an option that differs from the seed is written, and set back it goes", "[nvram]") {
    const NvramSchema schema = schema_of("master-128");
    const NvramConfiguration configuration(ordered_json::parse(R"({"boot": false, "mode": 7, "drive": "floppy"})"));
    const auto& boot = option(schema, "boot");
    const auto& drive = option(schema, "drive");

    ordered_json nvram = configuration.setting(boot, true, ordered_json());
    nvram = configuration.setting(drive, "hard", nvram);
    CHECK(nvram == ordered_json::parse(R"({"configure": {"boot": true, "drive": "hard"}})"));
    CHECK(configuration.value(boot, nvram) == true);
    CHECK(configuration.value(option(schema, "mode"), nvram) == 7);

    nvram = configuration.setting(boot, false, nvram);
    CHECK(nvram == ordered_json::parse(R"({"configure": {"drive": "hard"}})"));
    nvram = configuration.setting(drive, "floppy", nvram);
    CHECK(nvram.is_null());
}

TEST_CASE("The bytes are carried through whatever is set", "[nvram]") {
    const NvramSchema schema = schema_of("master-128");
    const NvramConfiguration configuration(ordered_json::parse(R"({"boot": false})"));
    ordered_json nvram = ordered_json::parse(R"({"bytes": {"46": 255}})");
    nvram = configuration.setting(option(schema, "boot"), true, nvram);
    nvram = configuration.setting(option(schema, "boot"), false, nvram);
    CHECK(nvram == ordered_json::parse(R"({"bytes": {"46": 255}})"));
}

TEST_CASE("An option the seed lacks falls back to the schema's default", "[nvram]") {
    const NvramSchema schema = schema_of("model-b-integra-b");
    const NvramConfiguration configuration;
    CHECK(configuration.value(option(schema, "tube"), ordered_json()) == false);
}

TEST_CASE("A resolved nvram keeps only what differs from the seed", "[nvram]") {
    const NvramConfiguration configuration(
        ordered_json::parse(R"({"boot": false, "mode": 7, "drive": "floppy", "unplug": []})"));
    const auto resolved = ordered_json::parse(
        R"({"configure": {"boot": true, "mode": 7, "drive": "floppy", "unplug": []}, "bytes": {}})");
    CHECK(configuration.reducing(resolved) == ordered_json::parse(R"({"configure": {"boot": true}})"));
    CHECK(configuration.reducing(ordered_json::parse(R"({"configure": {"mode": 7}, "bytes": {}})")).is_null());
    CHECK(configuration.reducing(ordered_json::parse(R"({"configure": {}, "bytes": {"3": 1}})")) ==
          ordered_json::parse(R"({"bytes": {"3": 1}})"));
}

TEST_CASE("The seed is a resolution's nvram.configure, asked of the draft without its nvram", "[nvram]") {
    const auto resolved = ordered_json::parse(R"({"model": "master-128", "nvram": {"configure": {"boot": false}, "bytes": {}}})");
    const auto seed = nvram_seed_of(resolved);
    REQUIRE(seed);
    CHECK(*seed == ordered_json::parse(R"({"boot": false})"));
    CHECK_FALSE(nvram_seed_of(ordered_json::parse(R"({"model": "model-b", "nvram": null})")));
    CHECK(without_nvram(resolved) == ordered_json::parse(R"({"model": "master-128"})"));
}
