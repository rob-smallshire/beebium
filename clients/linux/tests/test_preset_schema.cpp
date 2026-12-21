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

// What a preset for a model may hold (client specification 5.2, 12.2), read
// from describe-preset-schema as the server wrote it.

#include "preset/PresetSchema.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace beebium::linux_client;

namespace {

PresetSchema schema_from(const std::filesystem::path& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    auto schema = PresetSchema::parse(text.str());
    REQUIRE(schema);
    return *schema;
}

PresetSchema model_b() {
    return schema_from(std::filesystem::path(BEEBIUM_LINUX_FIXTURES_DIRPATH) /
                       "describe-preset-schema-model-b.json");
}

// The Master 128's, as the server gives it with cartridges providing the
// sockets at banks 0 to 3 (client specification 5.9).
PresetSchema master_with_cartridges() {
    return schema_from(std::filesystem::path(BEEBIUM_LINUX_FIXTURES_DIRPATH) /
                       "describe-preset-schema-master-128.json");
}

}  // namespace

TEST_CASE("The schema names its model and its sections, in the server's words",
          "[preset][schema]") {
    const PresetSchema schema = model_b();
    CHECK(schema.model_id() == "model-b");
    CHECK(schema.model_name() == "BBC Model B");
    CHECK(schema.section("storage") != nullptr);
    CHECK(schema.section("nonsense") == nullptr);
    CHECK(schema.section_label("sideways_bank") == "Sideways ROM / RAM");
    CHECK(schema.section_label("startup") == "Keyboard links");
}

TEST_CASE("The disc controller options and the station bounds are the server's",
          "[preset][schema]") {
    const PresetSchema schema = model_b();
    const auto options = schema.fdc_options();
    REQUIRE(options.size() == 3);
    CHECK(options[0].id == "none");
    CHECK(options[0].label == "Empty");
    CHECK(options[1].id == "acorn-1770");
    const auto station = schema.station();
    REQUIRE(station);
    CHECK(station->min == 1u);
    CHECK(station->max == 254u);
    CHECK(station->automatic);
    CHECK(station->auto_high == 253u);
}

TEST_CASE("Attachment points keep the server's order, bounds and providers", "[preset][schema]") {
    const auto points = model_b().attachment_points();
    REQUIRE(points.size() >= 6);
    CHECK(points[0].id == "1mhz-bus");
    CHECK_FALSE(points[0].max_occupancy.has_value());  // unbounded
    CHECK_FALSE(points[0].provided_by.has_value());    // the model's own
    const auto scsi = std::find_if(points.begin(), points.end(),
                                   [](const auto& p) { return p.id == "scsi"; });
    REQUIRE(scsi != points.end());
    REQUIRE(scsi->provided_by.has_value());
    CHECK(*scsi->provided_by == std::vector<std::string>{"acorn-scsi"});
    CHECK(scsi->max_occupancy == 7);
}

TEST_CASE("The catalogue gives each extension's parameters, typed", "[preset][schema]") {
    const PresetSchema schema = model_b();
    CHECK(schema.catalogue().size() >= 10);
    const auto disc = schema.extension("scsi-hard-disc");
    REQUIRE(disc);
    CHECK(disc->display_name == "SCSI Hard Disc");
    CHECK(disc->attaches_to == std::vector<std::string>{"scsi"});
    CHECK(disc->attaches_to_one_of.empty());
    // A coprocessor goes on one Tube or the other: on the Tube when it
    // names none.
    const auto coprocessor = schema.extension("acorn-65c102-coprocessor");
    REQUIRE(coprocessor);
    CHECK(coprocessor->attaches_to == std::vector<std::string>{"tube"});
    CHECK(coprocessor->attaches_to_one_of == std::vector<std::string>{"tube", "internal-tube"});
    REQUIRE(disc->parameters.size() >= 3);
    CHECK(disc->parameters[0].key == "scsi-id");
    CHECK(disc->parameters[0].type == "integer");
    CHECK(disc->parameters[0].min == 0);
    CHECK(disc->parameters[0].max == 7);
    CHECK(disc->parameters[0].unique);
    // Unique together with the logical unit: the pair is the address.
    CHECK(disc->parameters[0].unique_with == std::vector<std::string>{"lun"});
    CHECK(disc->parameters[1].key == "lun");
    CHECK(disc->parameters[1].label == "Logical unit");
    CHECK_FALSE(disc->parameters[1].unique);
    CHECK(disc->parameters[1].unique_with.empty());
    CHECK(disc->parameters[2].type == "filepath");
    CHECK(disc->parameters[2].access == "read");
    CHECK(disc->parameters[2].required);

    const auto aun = schema.extension("aun");
    REQUIRE(aun);
    const auto map = std::find_if(aun->parameters.begin(), aun->parameters.end(),
                                  [](const auto& p) { return p.key == "map"; });
    REQUIRE(map != aun->parameters.end());
    CHECK(map->is_list);
    CHECK(map->item_format == "{net}.{station}@{host}@{port}");
    REQUIRE(map->fields.size() >= 4);
    CHECK(map->fields[0].key == "net");
    CHECK(map->fields[0].max == 255);
    CHECK_FALSE(schema.extension("nonesuch").has_value());

    const auto rtc = schema.extension("acorn-rtc");
    REQUIRE(rtc);
    REQUIRE(rtc->groups.size() == 1);
    CHECK(rtc->groups[0].label == "Clock start");
    CHECK(rtc->groups[0].parameters == std::vector<std::string>{"time", "offset"});
    CHECK(rtc->groups[0].none_label == "Host time");
}

TEST_CASE("A socket a cartridge provides names its point, and the cartridge what it provides",
          "[preset][schema][cartridge]") {
    const PresetSchema schema = master_with_cartridges();
    const auto sockets = schema.sockets();
    const auto at = [&](int slot) {
        const auto found = std::find_if(sockets.begin(), sockets.end(), [&](const SchemaSocket& s) {
            return std::find(s.slots.begin(), s.slots.end(), slot) != s.slots.end();
        });
        REQUIRE(found != sockets.end());
        return *found;
    };
    CHECK(at(0).provided_by_point == "cartridge-rear");
    CHECK(at(1).provided_by_point == "cartridge-rear");
    CHECK(at(3).provided_by_point == "cartridge-front");
    CHECK(at(0).capabilities == std::vector<std::string>{"empty"});
    CHECK(at(4).provided_by_point.empty());  // the model's own

    const auto cartridge = schema.extension("acorn-rom-cartridge");
    REQUIRE(cartridge);
    REQUIRE(cartridge->provides_sideways);
    CHECK(cartridge->provides_sideways->banks == 2);
    CHECK(cartridge->provides_sideways->bank_capabilities == std::vector<std::string>{"rom", "empty"});
    CHECK(cartridge->provides.empty());  // no attachment points
    const auto disc = model_b().extension("scsi-hard-disc");
    REQUIRE(disc);
    CHECK_FALSE(disc->provides_sideways);
}

TEST_CASE("The repository's recorded schemas all read", "[preset][schema]") {
    for (const char* name : {"model-b.json", "model-b-plus.json", "model-b-integra-b.json"}) {
        INFO(name);
        const PresetSchema schema =
            schema_from(std::filesystem::path(BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH) / name);
        CHECK_FALSE(schema.model_id().empty());
        CHECK(schema.section("speed") != nullptr);
    }
    CHECK_FALSE(PresetSchema::parse("{}").has_value());
    CHECK_FALSE(PresetSchema::parse("not json").has_value());
}
