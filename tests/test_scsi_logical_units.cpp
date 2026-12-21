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

// Logical units (#366). ADFS addresses its Winchester drives 0-3 as logical
// units of one SCSI target, in bits 5-7 of CDB byte 1. The bus sends each
// command to the unit it names, and answers for a unit that is not there as
// BeebSCSI does: CHECK CONDITION at once, with no data phase, and the sense
// "unit not ready".

#include <catch2/catch_test_macros.hpp>
#include <HardDiskImage.hpp>
#include <ScsiBus.hpp>
#include <ScsiConstants.hpp>
#include <ScsiHardDisc.hpp>
#include <ScsiTargetRegistry.hpp>
#include <ScsiTestDevice.hpp>
#include "test_temp_paths.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

using namespace beebium;
using namespace beebium::scsi;

namespace {

void select_target(ScsiBus& bus, uint8_t id = 0) {
    bus.write_register(REG_DATA, static_cast<uint8_t>(1 << id));
    bus.write_register(REG_SELECT, 0);
    REQUIRE(bus.phase() == ScsiBusPhase::Command);
}

void write_bytes(ScsiBus& bus, std::span<const uint8_t> bytes) {
    for (auto byte : bytes) bus.write_register(REG_DATA, byte);
}

std::vector<uint8_t> read_data_in(ScsiBus& bus) {
    std::vector<uint8_t> data;
    while (bus.phase() == ScsiBusPhase::DataIn) data.push_back(bus.read_register(REG_DATA));
    return data;
}

// Read the status and message bytes; returns the status byte.
uint8_t finish(ScsiBus& bus) {
    REQUIRE(bus.phase() == ScsiBusPhase::Status);
    const uint8_t status = bus.read_register(REG_DATA);
    REQUIRE(bus.phase() == ScsiBusPhase::MessageIn);
    bus.read_register(REG_DATA);
    REQUIRE(bus.phase() == ScsiBusPhase::BusFree);
    return status;
}

std::array<uint8_t, 6> write_6(uint8_t lun, uint32_t lba) {
    return {OP_WRITE_6, static_cast<uint8_t>((lun << 5) | ((lba >> 16) & 0x1F)),
            static_cast<uint8_t>(lba >> 8), static_cast<uint8_t>(lba), 1, 0};
}

std::array<uint8_t, 6> read_6(uint8_t lun, uint32_t lba) {
    return {OP_READ_6, static_cast<uint8_t>((lun << 5) | ((lba >> 16) & 0x1F)),
            static_cast<uint8_t>(lba >> 8), static_cast<uint8_t>(lba), 1, 0};
}

std::array<uint8_t, 6> request_sense(uint8_t lun, uint8_t length) {
    return {OP_REQUEST_SENSE, static_cast<uint8_t>(lun << 5), 0, 0, length, 0};
}

std::vector<uint8_t> file_bytes(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct TwoDiscs {
    beebium::test::ScopedTempDir dir{"beebium_test_lun_"};
    std::filesystem::path unit0_filepath = dir.path() / "unit0.dat";
    std::filesystem::path unit1_filepath = dir.path() / "unit1.dat";

    std::unique_ptr<ScsiHardDisc> disc(const std::filesystem::path& filepath, uint8_t fill) {
        auto image = HardDiskImage::create(filepath, 2, 1);
        std::array<uint8_t, ACORN_BLOCK_SIZE> sector;
        sector.fill(fill);
        for (uint32_t s = 0; s < 4; ++s) image->write_sector(sector.data(), s);
        return std::make_unique<ScsiHardDisc>(std::move(image));
    }
};

}  // namespace

TEST_CASE("A WRITE to a logical unit the target does not have is refused, collecting no data",
          "[scsi][lun]") {
    TwoDiscs f;
    auto unit0 = f.disc(f.unit0_filepath, 0x11);
    ScsiBus bus;
    bus.set_target(0, unit0.get());
    const auto before = file_bytes(f.unit0_filepath);

    select_target(bus);
    write_bytes(bus, write_6(1, 0));
    // Straight to STATUS: no DATA OUT for a unit that is not there.
    REQUIRE(bus.phase() == ScsiBusPhase::Status);
    CHECK(finish(bus) == ((1 << 5) | STATUS_CHECK_CONDITION));
    CHECK(file_bytes(f.unit0_filepath) == before);

    // REQUEST SENSE for that unit: GOOD, with class 0 code 2, unit not ready.
    select_target(bus);
    write_bytes(bus, request_sense(1, 0));
    CHECK(read_data_in(bus) == std::vector<uint8_t>{0x02, 0, 0, 0});
    CHECK(finish(bus) == STATUS_GOOD);

    // Reported once: the sense is cleared by reading it.
    select_target(bus);
    write_bytes(bus, request_sense(1, 0));
    CHECK(read_data_in(bus) == std::vector<uint8_t>{0, 0, 0, 0});
    CHECK(finish(bus) == STATUS_GOOD);
}

TEST_CASE("An absent logical unit's extended sense says NOT READY", "[scsi][lun]") {
    ScsiTestDevice unit0;
    unit0.set_present(true);
    ScsiBus bus;
    bus.set_target(0, &unit0);

    select_target(bus);
    write_bytes(bus, std::array<uint8_t, 6>{OP_TEST_UNIT_READY, 2 << 5, 0, 0, 0, 0});
    CHECK(finish(bus) == ((2 << 5) | STATUS_CHECK_CONDITION));

    select_target(bus);
    write_bytes(bus, request_sense(2, 18));
    const auto sense = read_data_in(bus);
    REQUIRE(sense.size() == 18);
    CHECK(sense[0] == 0x70);
    CHECK(sense[2] == SENSE_NOT_READY);
    CHECK(finish(bus) == STATUS_GOOD);
    // The target's own unit was never asked.
    CHECK(unit0.command_count() == 0);
}

TEST_CASE("Every command but REQUEST SENSE to an absent unit fails, INQUIRY too", "[scsi][lun]") {
    ScsiTestDevice unit0;
    unit0.set_present(true);
    ScsiBus bus;
    bus.set_target(0, &unit0);
    for (uint8_t opcode : {OP_TEST_UNIT_READY, OP_INQUIRY, OP_READ_6, OP_MODE_SENSE_6, OP_TRANSLATE}) {
        select_target(bus);
        write_bytes(bus, std::array<uint8_t, 6>{opcode, 3 << 5, 0, 0, 4, 0});
        INFO("opcode " << int(opcode));
        CHECK(bus.phase() == ScsiBusPhase::Status);
        CHECK(finish(bus) == ((3 << 5) | STATUS_CHECK_CONDITION));
    }
    CHECK(unit0.command_count() == 0);
}

TEST_CASE("Two logical units of one target each get their own commands", "[scsi][lun]") {
    TwoDiscs f;
    auto unit0 = f.disc(f.unit0_filepath, 0x11);
    auto unit1 = f.disc(f.unit1_filepath, 0x22);
    ScsiBus bus;
    bus.set_target(0, unit0.get(), 0);
    bus.set_target(0, unit1.get(), 1);
    const auto unit0_before = file_bytes(f.unit0_filepath);

    // WRITE with LUN 1 reaches unit 1 only.
    select_target(bus);
    write_bytes(bus, write_6(1, 2));
    REQUIRE(bus.phase() == ScsiBusPhase::DataOut);
    std::vector<uint8_t> sector(ACORN_BLOCK_SIZE, 0x5A);
    write_bytes(bus, sector);
    CHECK(finish(bus) == STATUS_GOOD);
    CHECK(file_bytes(f.unit0_filepath) == unit0_before);
    std::array<uint8_t, ACORN_BLOCK_SIZE> got{};
    unit1->image()->read_sector(got.data(), 2);
    CHECK(got[0] == 0x5A);

    // READ with LUN 0 reads unit 0.
    select_target(bus);
    write_bytes(bus, read_6(0, 2));
    const auto read = read_data_in(bus);
    REQUIRE(read.size() == ACORN_BLOCK_SIZE);
    CHECK(read[0] == 0x11);
    CHECK(finish(bus) == STATUS_GOOD);
}

TEST_CASE("A target is selected when any of its units is present", "[scsi][lun]") {
    ScsiTestDevice unit1;
    unit1.set_present(true);
    ScsiBus bus;
    bus.set_target(4, &unit1, 1);
    select_target(bus, 4);
    write_bytes(bus, std::array<uint8_t, 6>{OP_TEST_UNIT_READY, 1 << 5, 0, 0, 0, 0});
    CHECK(finish(bus) == STATUS_GOOD);
    CHECK(unit1.command_count() == 1);
}

TEST_CASE("Activity is reported for the unit a command addresses", "[scsi][lun][activity]") {
    ScsiTestDevice unit0, unit1;
    unit0.set_present(true);
    unit1.set_present(true);
    ScsiBus bus;
    bus.set_target(0, &unit0, 0);
    bus.set_target(0, &unit1, 1);
    std::vector<std::tuple<uint8_t, uint8_t, bool>> events;
    bus.set_activity_callback([&](uint8_t id, uint8_t lun, bool active) {
        events.emplace_back(id, lun, active);
    });

    select_target(bus);
    CHECK(events.empty());  // nothing until the command names its unit
    write_bytes(bus, std::array<uint8_t, 6>{OP_TEST_UNIT_READY, 1 << 5, 0, 0, 0, 0});
    finish(bus);
    CHECK(events == std::vector<std::tuple<uint8_t, uint8_t, bool>>{{0, 1, true}, {0, 1, false}});
}

TEST_CASE("The registry keeps units by target and logical unit", "[scsi][lun][registry]") {
    ScsiTargetRegistry registry;
    auto a = std::make_unique<ScsiTestDevice>();
    auto b = std::make_unique<ScsiTestDevice>();
    a->set_present(true);
    b->set_present(true);
    auto* a_ptr = a.get();
    auto* b_ptr = b.get();
    registry.install(0, std::move(a), 0);
    registry.install(0, std::move(b), 1);
    CHECK(registry.target(0, 0) == a_ptr);
    CHECK(registry.target(0, 1) == b_ptr);
    CHECK(registry.has_target(0, 1));
    CHECK_FALSE(registry.has_target(0, 2));
    const auto infos = registry.enumerate();
    REQUIRE(infos.size() == 2);
    CHECK((infos[0].id == 0 && infos[0].lun == 0));
    CHECK((infos[1].id == 0 && infos[1].lun == 1));
}
