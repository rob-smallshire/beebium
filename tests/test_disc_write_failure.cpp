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

// A disc whose image file cannot be written (#375). The guest's changes must
// stay in memory, the disc must say why, and a later write-back must save them.

#include <beebium/disc/DiscDrive.hpp>
#include <beebium/disc/DiscLoader.hpp>
#include <beebium/disc/DiscWriteBack.hpp>

#include "test_temp_paths.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

using namespace beebium;

namespace {

constexpr uint32_t kTrack = 1;

std::vector<uint8_t> read_file(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write_file(const std::filesystem::path& filepath, const std::vector<uint8_t>& bytes) {
    std::ofstream out(filepath, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// A two-track, one-sided HFE v3 image, every byte of whose tracks is `fill`.
std::vector<uint8_t> hfe_image(uint8_t fill) {
    constexpr size_t kTrackBytes = 49 * 512;  // 3125 pulse words a side, and to spare
    std::vector<uint8_t> image(2 * 512 + 2 * kTrackBytes, 0);
    const auto put_le16 = [&](size_t at, size_t value) {
        image[at] = static_cast<uint8_t>(value & 0xFF);
        image[at + 1] = static_cast<uint8_t>(value >> 8);
    };
    std::memcpy(image.data(), "HXCHFEV3", 8);
    image[9] = 2;       // tracks
    image[10] = 1;      // sides
    put_le16(18, 1);    // the track list is block 1
    for (size_t t = 0; t < 2; ++t) {
        put_le16(512 + t * 4, 2 + t * 49);
        put_le16(512 + t * 4 + 2, kTrackBytes);
    }
    std::fill(image.begin() + 1024, image.end(), fill);
    return image;
}

std::vector<uint8_t> image_filled(const std::string& extension, uint8_t fill) {
    if (extension == ".hfe") return hfe_image(fill);
    return std::vector<uint8_t>(extension == ".adl" ? 655360 : extension == ".dsd" ? 409600 : 204800, fill);
}

// A disc in a drive, and another holding what the guest will write to it.
struct MountedDisc {
    explicit MountedDisc(const std::string& extension)
        : image_filepath(dir.path() / ("mounted" + extension)),
          away_filepath(dir.path() / ("away" + extension)),
          donor_filepath(dir.path() / ("donor" + extension)) {
        write_file(image_filepath, image_filled(extension, 0x11));
        write_file(donor_filepath, image_filled(extension, 0x22));
        original = read_file(image_filepath);
        auto loaded = load_disc_from_url_or_filepath(image_filepath.string());
        REQUIRE(loaded);
        drive.insert(std::move(loaded.disc), "file://mounted");
        drive.set_observer([this](const DiscDriveEvent& event) { events.push_back(event); });
        auto donor_loaded = load_disc_from_url_or_filepath(donor_filepath.string());
        REQUIRE(donor_loaded);
        donor = std::move(donor_loaded.disc);
    }

    // What the guest leaves on `track`: the donor's whole track.
    void write_track(uint32_t track) {
        const DiscTrack& from = donor->track(false, track);
        for (uint32_t i = 0; i < from.length(); ++i) {
            disc().write_pulses(false, track, i, from.read_pulses(i));
        }
    }

    // Whether the image's file now holds the donor's `track`.
    bool image_has_track(uint32_t track) const {
        auto reloaded = load_disc_from_url_or_filepath(image_filepath.string());
        REQUIRE(reloaded);
        const DiscTrack& expected = donor->track(false, track);
        for (uint32_t i = 0; i < ibm_disc_format::k_ibm_disc_bytes_per_track; ++i) {
            if (reloaded.disc->track(false, track).read_pulses(i) != expected.read_pulses(i)) return false;
        }
        return true;
    }

    void take_image_away() { std::filesystem::rename(image_filepath, away_filepath); }
    void bring_image_back() { std::filesystem::rename(away_filepath, image_filepath); }
    Disc& disc() { return *drive.disc(); }

    std::vector<DiscDriveEventType> event_types() const {
        std::vector<DiscDriveEventType> types;
        for (const auto& event : events) types.push_back(event.type);
        return types;
    }

    beebium::test::ScopedTempDir dir{"beebium-disc-write-failure-"};
    std::filesystem::path image_filepath, away_filepath, donor_filepath;
    std::vector<uint8_t> original;
    std::unique_ptr<Disc> donor;
    std::vector<DiscDriveEvent> events;
    DiscDrive drive;
};

}  // namespace

TEST_CASE("A track its image will not take stays dirty until it is written", "[disc][writeback]") {
    const std::string extension = GENERATE(".ssd", ".dsd", ".adl", ".hfe");
    CAPTURE(extension);
    MountedDisc mounted(extension);
    mounted.take_image_away();
    mounted.write_track(kTrack);

    mounted.drive.flush_if_dirty(true);
    mounted.drive.flush_if_dirty(true);  // and at every retry

    CHECK(mounted.disc().track(false, kTrack).is_dirty());
    CHECK_FALSE(mounted.disc().write_failure().empty());
    CHECK_FALSE(std::filesystem::exists(mounted.image_filepath));
    CHECK(read_file(mounted.away_filepath) == mounted.original);
    REQUIRE(mounted.events.size() == 1);
    CHECK(mounted.events[0].type == DiscDriveEventType::WriteFailureChanged);
    CHECK(mounted.events[0].write_failure == mounted.disc().write_failure());
    CHECK(mounted.events[0].disc_name == "mounted" + extension);

    mounted.bring_image_back();
    mounted.drive.flush_if_dirty(true);

    CHECK_FALSE(mounted.disc().has_dirty_tracks());
    CHECK(mounted.disc().write_failure().empty());
    CHECK(mounted.image_has_track(kTrack));
    REQUIRE(mounted.events.size() == 2);
    CHECK(mounted.events[1].type == DiscDriveEventType::WriteFailureChanged);
    CHECK(mounted.events[1].write_failure.empty());
}

TEST_CASE("A disc's write failure lasts until every track is written", "[disc][writeback]") {
    MountedDisc mounted(".ssd");
    mounted.take_image_away();
    mounted.write_track(0);
    mounted.write_track(1);
    mounted.drive.flush_if_dirty();
    mounted.bring_image_back();

    mounted.disc().flush_track(false, 0);
    CHECK_FALSE(mounted.disc().write_failure().empty());  // track 1 is still held

    mounted.disc().flush_track(false, 1);
    CHECK(mounted.disc().write_failure().empty());
    CHECK(mounted.image_has_track(0));
    CHECK(mounted.image_has_track(1));
}

TEST_CASE("A track with no sector its image can hold is a write failure", "[disc][writeback]") {
    const std::string extension = GENERATE(".ssd", ".dsd", ".adl");
    CAPTURE(extension);
    MountedDisc mounted(extension);
    for (uint32_t i = 0; i < ibm_disc_format::k_ibm_disc_bytes_per_track; ++i) {
        mounted.disc().write_pulses(false, kTrack, i, 0x44444444);
    }
    mounted.drive.flush_if_dirty();

    CHECK(mounted.disc().write_failure() ==
          (extension == ".ssd" ? "the contents of track 1 cannot be stored in this image format"
                               : "the contents of track 1 on side 0 cannot be stored in this image format"));
    CHECK(mounted.disc().track(false, kTrack).is_dirty());
    CHECK(read_file(mounted.image_filepath) == mounted.original);

    // Another track is written all the same, and the failure stays.
    mounted.write_track(0);
    mounted.drive.flush_if_dirty();
    CHECK(mounted.image_has_track(0));
    CHECK_FALSE(mounted.disc().write_failure().empty());

    // The guest formats the track as the image has it.
    mounted.write_track(kTrack);
    mounted.drive.flush_if_dirty();
    CHECK(mounted.disc().write_failure().empty());
    CHECK_FALSE(mounted.disc().has_dirty_tracks());
    CHECK(mounted.image_has_track(kTrack));
}

TEST_CASE("A track with one sector its image can hold is not a write failure", "[disc][writeback]") {
    const std::string extension = GENERATE(".ssd", ".dsd", ".adl");
    CAPTURE(extension);
    MountedDisc mounted(extension);
    // Only the first sector, some 300 bytes in FM or MFM, is left whole.
    mounted.write_track(kTrack);
    for (uint32_t i = 400; i < ibm_disc_format::k_ibm_disc_bytes_per_track; ++i) {
        mounted.disc().write_pulses(false, kTrack, i, 0x44444444);
    }
    mounted.drive.flush_if_dirty();

    CHECK(mounted.disc().write_failure().empty());
    CHECK_FALSE(mounted.disc().has_dirty_tracks());
    const auto written = read_file(mounted.image_filepath);
    CHECK(std::count(written.begin(), written.end(), 0x22) >= 256);
    CHECK(std::count(written.begin(), written.end(), 0x22) < 1024);
}

TEST_CASE("An HFE image with no room for a track says so", "[disc][hfe][writeback]") {
    MountedDisc mounted(".hfe");
    mounted.disc().write_pulses(false, 40, 0, 0x12345678);
    mounted.drive.flush_if_dirty();
    CHECK(mounted.disc().write_failure() == "the image has no room for track 40");
    CHECK(mounted.disc().has_dirty_tracks());
}

TEST_CASE("The controller's write-back tries again until the image takes the changes",
          "[disc][writeback]") {
    MountedDisc mounted(".ssd");
    std::array<DiscDrive*, 2> drives{&mounted.drive, nullptr};
    DiscWriteBack write_back;
    mounted.take_image_away();
    mounted.write_track(kTrack);
    write_back.note_write();
    for (int i = 0; i < DiscWriteBack::FLUSH_IDLE_TICKS; ++i) write_back.tick(drives);
    REQUIRE_FALSE(mounted.disc().write_failure().empty());

    // The guest does nothing more to the disc.
    mounted.bring_image_back();
    for (int i = 1; i < DiscWriteBack::RETRY_TICKS; ++i) write_back.tick(drives);
    CHECK(mounted.disc().has_dirty_tracks());
    write_back.tick(drives);
    CHECK_FALSE(mounted.disc().has_dirty_tracks());
    CHECK(mounted.image_has_track(kTrack));
}

TEST_CASE("A safe eject keeps a disc whose changes cannot be written", "[disc][writeback][eject]") {
    MountedDisc mounted(".ssd");
    mounted.take_image_away();
    mounted.write_track(kTrack);
    REQUIRE(mounted.drive.request_eject(EjectOptions{std::chrono::milliseconds{0}}));

    CHECK(mounted.drive.tick_eject() == nullptr);

    CHECK(mounted.drive.state() == DriveState::Loaded);
    CHECK(mounted.disc().has_dirty_tracks());
    CHECK(mounted.event_types() ==
          std::vector{DiscDriveEventType::EjectRequested, DiscDriveEventType::WriteFailureChanged,
                      DiscDriveEventType::EjectCancelled});
    CHECK_FALSE(mounted.events.back().write_failure.empty());

    mounted.bring_image_back();
    REQUIRE(mounted.drive.request_eject(EjectOptions{std::chrono::milliseconds{0}}));
    CHECK(mounted.drive.tick_eject() != nullptr);
    CHECK(mounted.image_has_track(kTrack));
}

TEST_CASE("An immediate eject takes a disc whose changes cannot be written", "[disc][writeback][eject]") {
    MountedDisc mounted(".ssd");
    mounted.take_image_away();
    mounted.write_track(kTrack);
    const auto disc = mounted.drive.eject_immediate();
    REQUIRE(disc);
    CHECK(mounted.drive.state() == DriveState::Empty);
    CHECK_FALSE(disc->write_failure().empty());
}

TEST_CASE("DiscDrive reopen_at writes to the new image what the old one would not take",
          "[disc][writeback]") {
    MountedDisc mounted(".ssd");
    mounted.take_image_away();
    mounted.write_track(kTrack);
    mounted.drive.flush_if_dirty();
    REQUIRE_FALSE(mounted.disc().write_failure().empty());

    // The machine's directory moved, and its media with it.
    REQUIRE(mounted.drive.reopen_at(mounted.away_filepath, "file://away"));
    CHECK(mounted.disc().write_failure().empty());
    mounted.bring_image_back();
    CHECK(mounted.image_has_track(kTrack));
}
