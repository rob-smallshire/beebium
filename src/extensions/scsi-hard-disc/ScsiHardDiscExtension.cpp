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

#include "ScsiHardDiscExtension.hpp"

#include <AcornScsiHostAdapter.hpp>
#include <HardDiskImage.hpp>
#include <ScsiHardDisc.hpp>

#include <beebium/extension/ExtensionContext.hpp>
#include <beebium/extension/ExtensionManifest.hpp>

#include <stdexcept>

namespace beebium {

ScsiHardDiscExtension::ScsiHardDiscExtension() = default;
ScsiHardDiscExtension::~ScsiHardDiscExtension() = default;

std::unique_ptr<ScsiHardDiscExtension> ScsiHardDiscExtension::create() {
    auto ext = std::unique_ptr<ScsiHardDiscExtension>(new ScsiHardDiscExtension());
    ext->set_manifest(ExtensionManifest{
        .name = "scsi-hard-disc",
        .display_name = "SCSI Hard Disc",
        .description = "SCSI hard disc target (DAT+DSC image)",
        .library_stem = "scsi-hard-disc",
    });
    return ext;
}

namespace {

// The drive as ADFS names it: its logical unit is the drive number (*MOUNT 1
// is logical unit 1 of target 0). A target other than 0 is added, since ADFS
// itself only reaches target 0.
std::string drive_number(std::string_view scsi_id, std::string_view lun) {
    std::string name(lun);
    if (scsi_id != "0") name += " (SCSI ID " + std::string(scsi_id) + ")";
    return name;
}

std::string indicator_name_for(std::string_view scsi_id, std::string_view lun) {
    std::string name = "hdd-" + std::string(lun);
    if (scsi_id != "0") name += "-id-" + std::string(scsi_id);
    return name + "-activity-led";
}

std::string indicator_label_for(std::string_view scsi_id, std::string_view lun) {
    std::string label = "HDD " + std::string(lun);
    if (scsi_id != "0") label += " (ID " + std::string(scsi_id) + ")";
    return label;
}

}  // namespace

std::string ScsiHardDiscExtension::default_label() const {
    // The Peripherals tree shows the bus address; the logical unit is added
    // when it is not 0.
    if (auto scsi_id = config_value("scsi-id")) {
        std::string label = "Hard Disc (SCSI ID " + std::string(*scsi_id);
        if (auto lun = config_value("lun"); lun && *lun != "0") label += ", LUN " + std::string(*lun);
        return label + ")";
    }
    return Extension::default_label();
}

std::vector<StorageDeviceInfo> ScsiHardDiscExtension::devices() const {
    StorageDeviceInfo dev;
    dev.id = std::string(id());
    dev.kind = StorageDeviceInfo::Kind::Fixed;
    dev.media_type = "hard-disc";

    // The image as the server resolved it: an absolute path (the server
    // resolves every file reference before configuring an extension), so
    // the macOS sidebar's Copy Path gives something the user can paste
    // into a terminal, symlinks as the user wrote them.
    if (auto image_str = config_value("image")) {
        dev.backing_path = std::string(*image_str);
    } else if (!image_filepath_.empty()) {
        dev.backing_path = image_filepath_.string();
    }

    if (auto scsi_id = config_value("scsi-id")) {
        // Storage-context name: "Hard Disc Drive N", with N the drive
        // number ADFS uses, the logical unit, and the SCSI ID added when
        // it is not 0. The same number appears in the status bar ("HDD N")
        // and in the activity indicator's name, which init() registers, so
        // the clients subscribe to the same IndicatorService entry.
        const auto lun = config_value("lun").value_or("0");
        dev.name = "Hard Disc Drive " + drive_number(*scsi_id, lun);
        dev.activity_indicator_name = indicator_name_for(*scsi_id, lun);
    } else {
        // No SCSI ID configured: still publish the device, fall back
        // to the extension's general label rather than fabricate a
        // drive number we can't justify.
        dev.name = label();
    }

    return {std::move(dev)};
}

void ScsiHardDiscExtension::init(ExtensionContext& ctx) {
    // Discover the SCSI adapter via the "scsi" extension point.
    // If adapter-id is specified, look up a specific adapter; otherwise use the default.
    auto adapter_id = config_value("adapter-id");
    if (adapter_id) {
        adapter_ = ctx.provider("scsi", std::string(*adapter_id));
    } else {
        adapter_ = ctx.provider("scsi");
    }
    if (!adapter_) {
        throw std::runtime_error(
            "ScsiHardDiscExtension: no SCSI adapter found (missing 'scsi' provider)");
    }

    // The "scsi" extension point contract guarantees the provider is an
    // AcornScsiHostAdapter. We use static_cast rather than dynamic_cast to
    // avoid requiring the adapter's RTTI (typeinfo) in the plugin binary,
    // which would force linking the adapter's static library and cause
    // duplicate protobuf descriptor registration at dlopen time.
    auto* scsi_adapter = static_cast<AcornScsiHostAdapter*>(adapter_);

    // Read SCSI target ID from config (default 0)
    uint8_t target_id = 0;
    auto scsi_id_str = config_value("scsi-id");
    if (scsi_id_str) {
        target_id = static_cast<uint8_t>(std::stoi(std::string(*scsi_id_str)));
    } else if (scsi_id_ != 0) {
        // Legacy: use programmatic setter value
        target_id = scsi_id_;
    }

    // Read the logical unit from config (default 0)
    uint8_t lun = 0;
    if (auto lun_str = config_value("lun")) {
        lun = static_cast<uint8_t>(std::stoi(std::string(*lun_str)));
    }

    // Read image filepath from config
    std::filesystem::path image_path;
    auto image_str = config_value("image");
    if (image_str) {
        image_path = std::string(*image_str);
    } else if (!image_filepath_.empty()) {
        // Legacy: use programmatic setter value
        image_path = image_filepath_;
    }

    // If an image filepath was configured, load it and install as a target
    if (!image_path.empty()) {
        auto image = HardDiskImage::open(image_path);
        // Capture geometry + write-protect for the ExtensionUi panel
        // before moving ownership into the target. ScsiHardDisc holds
        // the image privately and doesn't re-expose any of this, so
        // this is our only chance to record it for display.
        total_sectors_ = image->total_sectors();
        cylinders_ = image->cylinders();
        heads_ = image->heads();
        write_protected_ = image->is_write_protected();
        disc_ = std::make_unique<ScsiHardDisc>(std::move(image));
        target_ = disc_.get();
        scsi_adapter->target_registry().install(target_id, std::move(disc_), lun);
        scsi_adapter->target_registry().wire_to_bus(scsi_adapter->bus());

        // Register this unit's activity indicator with the adapter, which
        // owns the filter policy. The indicator is named for the drive
        // number, matching the floppy convention (floppy-N-activity-led ->
        // hdd-N-activity-led), with the SCSI ID added when it is not 0.
        // Skipped silently when the machine has no Indicators registry, so
        // tests that don't care about LEDs work unchanged.
        if (ctx.has_indicators()) {
            const std::string id_text = std::to_string(target_id);
            const std::string lun_text = std::to_string(lun);
            std::string indicator_name = indicator_name_for(id_text, lun_text);
            std::string label = indicator_label_for(id_text, lun_text);
            scsi_adapter->register_target_indicator(
                target_id,
                lun,
                std::move(indicator_name),
                {{"label", std::move(label)},
                 {"color", "600nm"},        // orange HDD activity LED
                 {"shape", "rectangular"}});
        }
    }
}

void ScsiHardDiscExtension::shutdown() {
    // Target is owned by the registry, not by us, so nothing to clean up
    // (the registry's unique_ptr was moved in init)
    disc_ = nullptr;
    target_ = nullptr;
    adapter_ = nullptr;
}

bool ScsiHardDiscExtension::reopen(std::string_view device_id,
                                   const std::filesystem::path& filepath, std::string& error) {
    if (device_id != id()) {
        error = "no storage device '" + std::string(device_id) + "' in " + std::string(id());
        return false;
    }
    if (!target_) {
        error = std::string(id()) + " has no image open";
        return false;
    }
    // Writes are flushed as they are made, so the copy already holds them.
    std::unique_ptr<HardDiskImage> image;
    try {
        image = HardDiskImage::open(filepath);
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    write_protected_ = image->is_write_protected();
    target_->replace_image(std::move(image));
    set_config_value("image", filepath.string());
    return true;
}

}  // namespace beebium
