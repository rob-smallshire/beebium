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

// Tests for ScsiHardDiscExtension's label() composition. Multiple SCSI
// HDDs configured on the same adapter need to render distinguishably
// in the macOS Peripherals sidebar, so the extension folds the
// scsi-id into its default_label() rather than relying on the
// manifest display_name alone.

#include <catch2/catch_test_macros.hpp>

#include <ScsiHardDiscExtension.hpp>

#include <filesystem>

using namespace beebium;

TEST_CASE("ScsiHardDiscExtension default_label includes the SCSI ID",
          "[scsi][hard-disc][extension]") {
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hdd-0"},
                     {"scsi-id", "0"},
                     {"image", "/tmp/example.dat"}});
    // "Hard Disc (SCSI ID 0)" rather than "SCSI Hard Disc (ID 0)"
    // to avoid saying SCSI twice and to be explicit about what kind
    // of ID this number is. The row always renders under the parent
    // SCSI Bus section in the tree, so the leading "SCSI" is implied
    // by context.
    REQUIRE(ext->default_label() == "Hard Disc (SCSI ID 0)");
    REQUIRE(ext->label() == "Hard Disc (SCSI ID 0)");
}

TEST_CASE("ScsiHardDiscExtension default_label falls back to display_name "
          "when scsi-id absent",
          "[scsi][hard-disc][extension]") {
    // Defensive: the create() factory and the manifest both default
    // scsi-id to "0", so config should always carry the key. If it
    // ever doesn't, the row still renders something usable.
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hdd-orphan"}});
    REQUIRE(ext->label() == "SCSI Hard Disc");
}

TEST_CASE("ScsiHardDiscExtension explicit per-instance label wins",
          "[scsi][hard-disc][extension]") {
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hdd-0"},
                     {"scsi-id", "0"},
                     {"image", "/tmp/example.dat"},
                     {"label", "Boot disc"}});
    REQUIRE(ext->label() == "Boot disc");
}

TEST_CASE("ScsiHardDiscExtension distinguishes multiple instances",
          "[scsi][hard-disc][extension]") {
    // The motivating case: three drives at IDs 0/1/2 must each have
    // a distinct label so the sidebar shows them as separate rows.
    auto a = ScsiHardDiscExtension::create();
    a->set_config({{"id", "a"}, {"scsi-id", "0"}});

    auto b = ScsiHardDiscExtension::create();
    b->set_config({{"id", "b"}, {"scsi-id", "1"}});

    auto c = ScsiHardDiscExtension::create();
    c->set_config({{"id", "c"}, {"scsi-id", "2"}});

    REQUIRE(a->label() != b->label());
    REQUIRE(b->label() != c->label());
    REQUIRE(a->label() != c->label());
}

// MARK: - ExtensionStorage

TEST_CASE("ScsiHardDiscExtension::storage() returns a non-null capability",
          "[scsi][hard-disc][extension][storage]") {
    auto ext = ScsiHardDiscExtension::create();
    REQUIRE(ext->storage() != nullptr);
}

TEST_CASE("ScsiHardDiscExtension publishes exactly one FIXED hard-disc device",
          "[scsi][hard-disc][extension][storage]") {
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hard-disc"},
                     {"scsi-id", "0"},
                     {"image", "/tmp/example.dat"}});

    auto devices = ext->storage()->devices();
    REQUIRE(devices.size() == 1);

    const auto& dev = devices[0];
    REQUIRE(dev.kind == beebium::StorageDeviceInfo::Kind::Fixed);
    REQUIRE(dev.media_type == "hard-disc");
    // The backing_path is the image as the server resolved it and gave it.
    REQUIRE(dev.backing_path == "/tmp/example.dat");
    // The id matches the extension's id so the frontend can associate
    // the row back to the Peripherals tree node.
    REQUIRE(dev.id == "scsi-hard-disc");
    // Storage-context name uses the "Hard Disc Drive N" convention --
    // device-class naming for the Storage sidebar -- with N the drive
    // number ADFS uses, the logical unit. Distinct from the extension's own label "Hard Disc (SCSI
    // ID 0)", which the Peripherals sidebar shows.
    REQUIRE(dev.name == "Hard Disc Drive 0");
    // Activity LED name matches the existing IndicatorService convention
    // (the extension registers hdd-{N}-activity-led for its unit).
    REQUIRE(dev.activity_indicator_name == "hdd-0-activity-led");
}

TEST_CASE("ScsiHardDiscExtension storage device id matches the SCSI ID suffix",
          "[scsi][hard-disc][extension][storage]") {
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hard-disc-1"},
                     {"scsi-id", "0"},
                     {"lun", "1"},
                     {"image", "/tmp/two.dat"}});

    auto devices = ext->storage()->devices();
    REQUIRE(devices.size() == 1);
    REQUIRE(devices[0].id == "scsi-hard-disc-1");
    REQUIRE(devices[0].activity_indicator_name == "hdd-1-activity-led");
    REQUIRE(devices[0].name == "Hard Disc Drive 1");
}

TEST_CASE("ScsiHardDiscExtension drive number is the logical unit, as ADFS numbers it",
          "[scsi][hard-disc][extension][storage]") {
    // ADFS's drive 1 is logical unit 1 of target 0 (*MOUNT 1, #366).
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hard-disc"},
                     {"scsi-id", "0"},
                     {"lun", "1"},
                     {"image", "/tmp/two.dat"}});
    auto devices = ext->storage()->devices();
    REQUIRE(devices[0].name == "Hard Disc Drive 1");
    REQUIRE(devices[0].activity_indicator_name == "hdd-1-activity-led");
    REQUIRE(ext->default_label() == "Hard Disc (SCSI ID 0, LUN 1)");
}

TEST_CASE("ScsiHardDiscExtension names a target other than 0 beside the drive number",
          "[scsi][hard-disc][extension][storage]") {
    // A disc at SCSI ID 2 is not one of ADFS's drives; its name says where
    // it is, and its indicator id differs from that of logical unit 2 of
    // target 0.
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hard-disc"},
                     {"scsi-id", "2"},
                     {"image", "/tmp/two.dat"}});
    auto devices = ext->storage()->devices();
    REQUIRE(devices[0].name == "Hard Disc Drive 0 (SCSI ID 2)");
    REQUIRE(devices[0].activity_indicator_name == "hdd-0-id-2-activity-led");
    REQUIRE(ext->default_label() == "Hard Disc (SCSI ID 2)");
}

TEST_CASE("ScsiHardDiscExtension publishes empty path when no image configured",
          "[scsi][hard-disc][extension][storage]") {
    // A drive declared without an image is still a physical drive in
    // the bay; surface it with an empty backing_path rather than
    // suppressing the entry entirely.
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "scsi-hard-disc"},
                     {"scsi-id", "0"}});

    auto devices = ext->storage()->devices();
    REQUIRE(devices.size() == 1);
    REQUIRE(devices[0].backing_path.empty());
}

TEST_CASE("ScsiHardDiscExtension reopen refuses another device or a drive with no image",
          "[scsi][hard-disc][extension]") {
    auto ext = ScsiHardDiscExtension::create();
    ext->set_config({{"id", "boot"}, {"scsi-id", "0"}});
    std::string error;
    CHECK_FALSE(ext->reopen("other", "/tmp/copy.dat", error));
    CHECK(error == "no storage device 'other' in boot");
    CHECK_FALSE(ext->reopen("boot", "/tmp/copy.dat", error));
    CHECK(error == "boot has no image open");
}

TEST_CASE("ExtensionStorage cannot move a device unless the extension says how",
          "[scsi][hard-disc][extension]") {
    struct FixedStorage : ExtensionStorage {
        std::vector<StorageDeviceInfo> devices() const override { return {}; }
    } storage;
    std::string error;
    CHECK_FALSE(storage.reopen("rom-disc", "/tmp/copy.img", error));
    CHECK(error == "storage device 'rom-disc' cannot be moved to another image");
}
