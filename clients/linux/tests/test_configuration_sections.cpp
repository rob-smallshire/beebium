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

// The configuration editor's sections (client specification 5.2), each an
// editor over its part of the draft, as the macOS client's.

#include "app/configuration/AttachmentChooser.hpp"
#include "app/configuration/AttachmentPointGroup.hpp"
#include "app/configuration/KeyboardSection.hpp"
#include "app/configuration/MemorySection.hpp"
#include "app/configuration/NetworkSection.hpp"
#include "app/configuration/PeripheralsSection.hpp"
#include "app/configuration/ProcessorSection.hpp"
#include "app/configuration/StorageSection.hpp"
#include "app/configuration/WithheldRomsDialog.hpp"

#include "ConfigurationFixture.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QToolButton>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;
using nlohmann::ordered_json;

namespace {

ordered_json model_b_with_disc() {
    return ordered_json::parse(R"({
      "model": "model-b", "name": "BBC Model B with disc", "speed": 1.0,
      "storage": {"fdc_socket": {"id": "acorn-1770"},
                  "floppy_drives": [{"drive": 0, "image_uri": null}, {"drive": 1, "image_uri": null}]},
      "sideways_bank": {"slots": [{"slot": 15, "type": "rom", "image_uri": "bbc-basic_2.rom"}]},
      "econet": null, "extensions": []})");
}

}  // namespace

TEST_CASE("Storage offers the socket's controllers and each drive's disc", "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_disc());
    auto* storage = f.section<StorageSection>();
    QStringList controllers;
    for (int i = 0; i < storage->controller()->count(); ++i) {
        controllers << storage->controller()->itemText(i);
    }
    CHECK(controllers == QStringList({QStringLiteral("Empty"), QStringLiteral("Acorn 1770"),
                                      QStringLiteral("Acorn 8271")}));
    CHECK(storage->controller()->currentText() == QStringLiteral("Acorn 1770"));
    REQUIRE(storage->drive_count() == 2);
    CHECK(storage->drive_field(0)->text().isEmpty());
    bool labelled = false;
    for (QLabel* label : storage->findChildren<QLabel*>()) {
        labelled = labelled || label->text() == QStringLiteral("Floppy drive 1");
    }
    CHECK(labelled);
    CHECK(f.section_names().first() == QStringLiteral("Storage"));
}

TEST_CASE("A disc chosen for a drive is written as a file URI, and an emptied drive as null",
          "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_disc());
    auto* storage = f.section<StorageSection>();
    const int before = f.resolutions;
    f.answer = QStringLiteral("/home/me/discs/Elite Disc.ssd");
    storage->drive_browse(0)->click();
    CHECK(f.dialog->draft().get("/storage/floppy_drives/0/image_uri") ==
          ordered_json("file:///home/me/discs/Elite%20Disc.ssd"));
    CHECK(storage->drive_field(0)->text() == QStringLiteral("/home/me/discs/Elite Disc.ssd"));
    // Judged again, and marked changed.
    REQUIRE(wait_until([&] { return f.resolutions > before; }));
    CHECK(f.section_names().first() == QStringLiteral("Storage •"));
    storage->drive_field(0)->clear();
    Q_EMIT storage->drive_field(0)->editingFinished();
    CHECK(f.dialog->draft().json()["storage"]["floppy_drives"][0]["image_uri"].is_null());
    CHECK(f.section_names().first() == QStringLiteral("Storage"));
}

TEST_CASE("No controller in the socket, no drives", "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_disc());
    auto* storage = f.section<StorageSection>();
    Q_EMIT storage->controller()->activated(0);  // Empty
    CHECK(f.dialog->draft().get("/storage/fdc_socket") == ordered_json{{"id", "none"}});
    CHECK(storage->drive_count() == 0);
}

TEST_CASE("A model with its controller built in has no socket to choose", "[configuration][storage]") {
    auto document = model_b_with_disc();
    document["storage"]["fdc_socket"] = nullptr;
    ConfigurationFixture f(document);
    auto* storage = f.section<StorageSection>();
    CHECK_FALSE(storage->controller()->isVisibleTo(storage));
    CHECK(storage->drive_count() == 2);
}

namespace {

// A model-b schema as a server with the cassette deck describes it: the
// recorded one, with the storage section's cassette added.
std::string schema_with_cassette() {
    auto schema = ordered_json::parse(model_b_schema_text());
    for (auto& section : schema["sections"]) {
        if (section.value("type", std::string()) == "storage") {
            section["cassette"] = ordered_json::parse(
                R"({"has_cassette": true, "label": "Cassette", "image_types": ["uef", "csw", "wav"]})");
        }
    }
    return schema.dump();
}

ordered_json model_b_with_deck() {
    auto document = model_b_with_disc();
    document["storage"]["cassette"] = ordered_json::parse(R"({"image_uri": null})");
    return document;
}

}  // namespace

TEST_CASE("A tape chosen for the cassette is written as a file URI, and an emptied deck as null",
          "[configuration][storage][cassette]") {
    ConfigurationFixture f(model_b_with_deck(),
                           [](ConfigurationFixture& f) { f.schema_text = schema_with_cassette(); });
    auto* storage = f.section<StorageSection>();
    REQUIRE(storage->cassette_row()->isVisibleTo(storage));
    CHECK(storage->cassette_label()->text() == QStringLiteral("Cassette"));
    std::optional<FormBrowse> asked;
    f.dialog->set_chooser([&](const FormBrowse& browse) {
        asked = browse;
        return std::optional<QString>(QStringLiteral("/home/me/tapes/Elite Side A.uef"));
    });
    const int before = f.resolutions;
    storage->tape_browse()->click();
    REQUIRE(asked);
    // The schema's label and image types, not the client's.
    CHECK(asked->label == "Cassette");
    CHECK(asked->extensions == std::vector<std::string>{"uef", "csw", "wav"});
    CHECK(f.dialog->draft().get("/storage/cassette/image_uri") ==
          ordered_json("file:///home/me/tapes/Elite%20Side%20A.uef"));
    CHECK(storage->tape_field()->text() == QStringLiteral("/home/me/tapes/Elite Side A.uef"));
    REQUIRE(wait_until([&] { return f.resolutions > before; }));
    CHECK(f.section_names().first() == QStringLiteral("Storage •"));
    storage->tape_clear()->click();
    CHECK(f.dialog->draft().json()["storage"]["cassette"]["image_uri"].is_null());
    CHECK(f.section_names().first() == QStringLiteral("Storage"));
}

TEST_CASE("The Cassette row sits above the drives", "[configuration][storage][cassette]") {
    ConfigurationFixture f(model_b_with_deck(),
                           [](ConfigurationFixture& f) { f.schema_text = schema_with_cassette(); });
    auto* storage = f.section<StorageSection>();
    f.dialog->show();
    REQUIRE(wait_until([&] { return storage->tape_field()->isVisible() && storage->drive_field(0)->isVisible(); }));
    CHECK(storage->tape_field()->mapTo(storage, QPoint(0, 0)).y() <
          storage->drive_field(0)->mapTo(storage, QPoint(0, 0)).y());
}

TEST_CASE("A tape dropped on the Cassette row is written as a browsed one is",
          "[configuration][storage][cassette]") {
    ConfigurationFixture f(model_b_with_deck(),
                           [](ConfigurationFixture& f) { f.schema_text = schema_with_cassette(); });
    auto* storage = f.section<StorageSection>();
    storage->drop_tape({QStringLiteral("/home/me/tapes/Repton.csw")});
    CHECK(f.dialog->draft().get("/storage/cassette/image_uri") ==
          ordered_json("file:///home/me/tapes/Repton.csw"));
    // One tape at a time: a drop of several changes nothing.
    storage->drop_tape({QStringLiteral("/a.uef"), QStringLiteral("/b.uef")});
    CHECK(f.dialog->draft().get("/storage/cassette/image_uri") ==
          ordered_json("file:///home/me/tapes/Repton.csw"));
}

TEST_CASE("A model whose schema has no cassette has no Cassette row",
          "[configuration][storage][cassette]") {
    ConfigurationFixture f(model_b_with_disc(), [](ConfigurationFixture& fixture) {
        auto schema = ordered_json::parse(fixture.schema_text);
        for (auto& section : schema["sections"]) {
            section.erase("cassette");
        }
        fixture.schema_text = schema.dump();
    });
    auto* storage = f.section<StorageSection>();
    CHECK_FALSE(storage->cassette_row()->isVisibleTo(storage));
}

TEST_CASE("A missing tape is the server's warning beneath the Cassette row",
          "[configuration][storage][cassette]") {
    ConfigurationFixture f(model_b_with_deck(),
                           [](ConfigurationFixture& f) { f.schema_text = schema_with_cassette(); });
    f.diagnostics = ordered_json::parse(R"([{"severity": "warning", "path": "/storage/cassette/image_uri",
        "location": "Cassette", "message": "tape image not found: /gone.uef"}])");
    f.answer = QStringLiteral("/gone.uef");
    auto* storage = f.section<StorageSection>();
    storage->tape_browse()->click();
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    bool shown = false;
    for (QLabel* label : storage->cassette_row()->findChildren<QLabel*>()) {
        shown = shown || (label->isVisibleTo(storage) &&
                          label->text() == QStringLiteral("tape image not found: /gone.uef"));
    }
    CHECK(shown);
    // A warning, not an error: the machine can still be made.
    CHECK(f.dialog->create_button()->isEnabled());
}

TEST_CASE("A drive's diagnostics show beneath it, verbatim", "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_disc());
    f.diagnostics = ordered_json::parse(R"([{"severity": "warning", "path": "/storage/floppy_drives/1",
        "location": "Floppy drive 1", "message": "disc image 'gone.ssd' not found"}])");
    f.answer = QStringLiteral("/gone.ssd");
    auto* storage = f.section<StorageSection>();
    storage->drive_browse(1)->click();
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    bool shown = false;
    for (QLabel* label : storage->findChildren<QLabel*>()) {
        shown = shown || label->text() == QStringLiteral("disc image 'gone.ssd' not found");
    }
    CHECK(shown);
}

namespace {

ordered_json model_b_with_dfs() {
    auto document = model_b_with_disc();
    document["sideways_bank"]["slots"] = ordered_json::parse(R"([
        {"slot": 14, "type": "rom", "image_uri": "acorn-dfs_2_26.rom"},
        {"slot": 15, "type": "rom", "image_uri": "bbc-basic_2.rom"}])");
    return document;
}

RomDescription described(const char* title, const char* version, QStringList kinds) {
    RomDescription rom;
    rom.recognised = true;
    rom.title = QString::fromUtf8(title);
    rom.version = QString::fromUtf8(version);
    rom.kinds = std::move(kinds);
    return rom;
}

QAction* action(QMenu* menu, const QString& text) {
    for (QAction* a : menu->actions()) {
        if (a->text() == text) {
            return a;
        }
    }
    return nullptr;
}

// The MOS row's menu item by its text, in the menu as its "..." opens it now.
void choose_mos(MemorySection* memory, const QString& text) {
    std::unique_ptr<QMenu> menu(memory->mos_menu());
    QAction* item = action(menu.get(), text);
    REQUIRE(item);
    REQUIRE(item->isEnabled());
    item->trigger();
}

bool mos_item_enabled(MemorySection* memory, const QString& text) {
    std::unique_ptr<QMenu> menu(memory->mos_menu());
    QAction* item = action(menu.get(), text);
    return item && item->isEnabled();
}

const QString MOS_BROWSE = QStringLiteral("Browse for ROM Image...");
const QString USE_DEFAULT = QStringLiteral("Use Default");

}  // namespace

TEST_CASE("Memory lists the sockets highest priority first, each image by its title",
          "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.roms[QStringLiteral("bbc-basic_2.rom")] = described("BASIC", "", {QStringLiteral("language")});
        f.roms[QStringLiteral("acorn-dfs_2_26.rom")] =
            described("DFS", "2.26", {QStringLiteral("service")});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(memory->row_count() == 4);
    REQUIRE(wait_until([&] { return memory->row_title(0)->text() == QStringLiteral("BASIC"); }));
    CHECK(memory->row_label(0)->text() == QStringLiteral("IC101"));
    CHECK(memory->row_caption(0)->text() == QStringLiteral("Slots 3, 7, 11, 15 \u00b7 priority 15 \u00b7 language"));
    CHECK(memory->row_title(1)->text() == QStringLiteral("DFS 2.26"));
    CHECK(memory->row_title(3)->text() == QStringLiteral("Empty"));
    CHECK(memory->row_caption(3)->text() == QStringLiteral("Slots 0, 4, 8, 12 \u00b7 priority 12"));
    CHECK(memory->row_kind(0)->currentText() == QStringLiteral("ROM"));
    CHECK(memory->aliasing_note()->isVisibleTo(memory));
    CHECK_FALSE(memory->row_padlock(0)->isVisibleTo(memory));  // a Model B's RAM has none
    CHECK(f.section_names().at(1) == QStringLiteral("Memory"));
    // Each image is asked about once.
    CHECK(f.described.count(QStringLiteral("bbc-basic_2.rom")) == 1);
}

TEST_CASE("An unrecognised image shows its file name", "[configuration][memory]") {
    auto document = model_b_with_dfs();
    document["sideways_bank"]["slots"][0]["image_uri"] = "/home/me/roms/Mystery.rom";
    ConfigurationFixture f(document);
    auto* memory = f.section<MemorySection>();
    CHECK(memory->row_title(1)->text() == QStringLiteral("Mystery.rom"));
    CHECK(memory->row_caption(1)->text() == QStringLiteral("Slots 2, 6, 10, 14 \u00b7 priority 14"));
}

TEST_CASE("A ROM image browsed for is written as a plain path, as the server reads it",
          "[configuration][memory]") {
    QTemporaryDir roms_dirpath;
    REQUIRE(roms_dirpath.isValid());
    const QString rom_filepath = roms_dirpath.filePath(QStringLiteral("Commstar v1.40.rom"));
    {
        QFile rom(rom_filepath);
        REQUIRE(rom.open(QIODevice::WriteOnly));
        rom.write(QByteArray(16384, '\xff'));
    }
    ConfigurationFixture f(model_b_with_dfs());
    auto* memory = f.section<MemorySection>();
    f.answer = rom_filepath;
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(1));
        action(menu.get(), QStringLiteral("Browse for ROM Image..."))->trigger();
    }
    const auto slots = *f.dialog->draft().get("/sideways_bank/slots");
    bool written = false;
    for (const auto& entry : slots) {
        if (entry["slot"] == 14) {
            CHECK(entry["image_uri"] == ordered_json(rom_filepath.toStdString()));
            written = true;
        }
    }
    CHECK(written);
    CHECK(memory->row_title(1)->text() == QStringLiteral("Commstar v1.40.rom"));
    std::unique_ptr<QMenu> menu(memory->row_menu(1));
    QAction* copy = action(menu.get(), QStringLiteral("Copy Path"));
    REQUIRE(copy->isEnabled());
    copy->trigger();
    CHECK(QApplication::clipboard()->text() == rom_filepath);
    CHECK(action(menu.get(), QStringLiteral("Open Containing Folder"))->isEnabled());
}

TEST_CASE("Choosing ROM for an empty socket asks for its image first", "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs());
    auto* memory = f.section<MemorySection>();
    QComboBox* kind = memory->row_kind(3);
    const int rom = kind->findData(QStringLiteral("rom"));
    // Cancelled: nothing written, the kind as it was.
    f.answer.reset();
    kind->setCurrentIndex(rom);
    Q_EMIT kind->activated(rom);
    CHECK(kind->currentText() == QStringLiteral("Empty"));
    CHECK(f.dialog->draft().get("/sideways_bank/slots")->size() == 2);
    f.answer = QStringLiteral("/home/me/roms/View.rom");
    Q_EMIT kind->activated(rom);
    const auto slots = *f.dialog->draft().get("/sideways_bank/slots");
    REQUIRE(slots.size() == 3);
    CHECK(slots[2] == ordered_json::parse(R"({"slot": 12, "type": "rom", "image_uri": "/home/me/roms/View.rom"})"));
    CHECK(memory->row_title(3)->text() == QStringLiteral("View.rom"));
    CHECK(memory->row_label(3)->text() == QStringLiteral("IC52 \u2022"));
    CHECK(f.section_names().at(1) == QStringLiteral("Memory \u2022"));
}

TEST_CASE("A ROM's image stays as the RAM's preload, shown by its title", "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.roms[QStringLiteral("acorn-dfs_2_26.rom")] = described("DFS", "2.26", {QStringLiteral("service")});
    });
    auto* memory = f.section<MemorySection>();
    QComboBox* kind = memory->row_kind(1);
    Q_EMIT kind->activated(kind->findData(QStringLiteral("ram")));
    CHECK(memory->row_title(1)->text() == QStringLiteral("DFS 2.26"));
    Q_EMIT kind->activated(kind->findData(QStringLiteral("empty")));
    CHECK(memory->row_title(1)->text() == QStringLiteral("Empty"));
    Q_EMIT kind->activated(kind->findData(QStringLiteral("ram")));
    CHECK(memory->row_title(1)->text() == QStringLiteral("Sideways RAM"));
}

TEST_CASE("A preload with no title known shows by its file name", "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs());
    auto* memory = f.section<MemorySection>();
    QComboBox* kind = memory->row_kind(1);
    Q_EMIT kind->activated(kind->findData(QStringLiteral("ram")));
    CHECK(memory->row_title(1)->text() == QStringLiteral("acorn-dfs_2_26.rom"));
}

TEST_CASE("Contents move between sockets, and a changed socket can be reverted",
          "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs());
    auto* memory = f.section<MemorySection>();
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(0));
        CHECK_FALSE(action(menu.get(), QStringLiteral("Move Up"))->isEnabled());
        CHECK(action(menu.get(), QStringLiteral("Revert to Default")) == nullptr);
        action(menu.get(), QStringLiteral("Move Down"))->trigger();
    }
    CHECK(memory->row_title(0)->text() == QStringLiteral("acorn-dfs_2_26.rom"));
    CHECK(memory->row_title(1)->text() == QStringLiteral("bbc-basic_2.rom"));
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(0));
        CHECK_FALSE(action(menu.get(), QStringLiteral("Copy Path"))->isEnabled());  // a library name
        action(menu.get(), QStringLiteral("Revert to Default"))->trigger();
    }
    CHECK(memory->row_title(0)->text() == QStringLiteral("bbc-basic_2.rom"));
}

TEST_CASE("RAM that can be write-protected shows a padlock", "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        auto schema = ordered_json::parse(f.schema_text);
        for (auto& section : schema["sections"]) {
            if (section["type"] == "sideways_bank") {
                section["has_aliasing"] = false;
                section["sockets"] = ordered_json::parse(R"([
                    {"label": "Slot 15", "slots": [15], "capabilities": ["rom", "ram", "empty", "write_protect"]},
                    {"label": "Slot 14", "slots": [14], "capabilities": ["rom", "ram", "empty", "write_protect"]}])");
            }
        }
        f.schema_text = schema.dump();
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(memory->row_count() == 2);
    CHECK_FALSE(memory->aliasing_note()->isVisibleTo(memory));
    CHECK(memory->row_caption(0)->text() == QStringLiteral("Slot 15 \u00b7 priority 15"));
    Q_EMIT memory->row_kind(0)->activated(memory->row_kind(0)->findData(QStringLiteral("ram")));
    REQUIRE(memory->row_padlock(0)->isVisibleTo(memory));
    memory->row_padlock(0)->click();
    CHECK(f.dialog->draft().get("/sideways_bank/slots/1/write_protected") == ordered_json(true));
}

TEST_CASE("A socket's diagnostics show beneath it, verbatim", "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs());
    f.diagnostics = ordered_json::parse(R"([{"severity": "error", "path": "/sideways_bank/slots/1",
        "location": "Slot 15", "message": "ROM image 'gone.rom' not found"}])");
    auto* memory = f.section<MemorySection>();
    Q_EMIT memory->row_kind(2)->activated(memory->row_kind(2)->findData(QStringLiteral("ram")));
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    bool shown = false;
    for (QLabel* label : memory->findChildren<QLabel*>()) {
        shown = shown || (label->text() == QStringLiteral("ROM image 'gone.rom' not found") &&
                          label->isVisibleTo(memory));
    }
    CHECK(shown);
}

namespace {

ordered_json model_b_with_extensions(const char* extensions) {
    auto document = model_b_with_disc();
    document["extensions"] = ordered_json::parse(extensions);
    return document;
}

bool shows(QWidget* widget, const QString& text) {
    for (QLabel* label : widget->findChildren<QLabel*>()) {
        if (label->text() == text && label->isVisibleTo(widget)) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("Peripherals has a group for each of the model's points but the Tube",
          "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-rtc"}])"));
    auto* peripherals = f.section<PeripheralsSection>();
    CHECK(peripherals->group("1mhz-bus"));
    CHECK(peripherals->group("printer-port"));
    CHECK_FALSE(peripherals->group("tube"));
    CHECK_FALSE(peripherals->group("scsi"));  // beneath its adapter
    AttachmentPointGroup* user = peripherals->group("user-port");
    CHECK(user->occupancy()->text() == QStringLiteral("1 of 1"));
    CHECK_FALSE(user->add_button());  // full
    CHECK(user->card("acorn-rtc"));
    CHECK(shows(peripherals->group("1mhz-bus"), QStringLiteral("Nothing attached.")));
    CHECK(peripherals->group("1mhz-bus")->occupancy()->text() == QStringLiteral("0"));
    // Its parameters inline.
    CHECK(peripherals->group("user-port")->forms().size() == 1);
}

TEST_CASE("Add offers what the point takes and appends the name alone", "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions("[]"));
    auto* peripherals = f.section<PeripheralsSection>();
    const int before = f.resolutions;
    f.pick = "hybrid-music-5000";
    peripherals->group("1mhz-bus")->add_button()->click();
    REQUIRE(f.asked);
    CHECK(f.asked->title == QStringLiteral("Add to 1 MHz Bus"));
    CHECK(f.asked->commit == QStringLiteral("Add"));
    CHECK(f.asked->entries.size() == 3);
    CHECK(*f.dialog->draft().get("/extensions") == ordered_json::parse(R"([{"name": "hybrid-music-5000"}])"));
    REQUIRE(wait_until([&] { return peripherals->group("1mhz-bus")->card("hybrid-music-5000"); }));
    REQUIRE(wait_until([&] { return f.resolutions > before; }));
    CHECK(f.section_names().contains(QStringLiteral("Peripherals \u2022")));
}

TEST_CASE("A cancelled Add writes nothing", "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions("[]"));
    auto* peripherals = f.section<PeripheralsSection>();
    f.pick.reset();
    peripherals->group("serial-port")->add_button()->click();
    CHECK(f.dialog->draft().get("/extensions")->empty());
}

TEST_CASE("A single-occupancy point's instance changes, and any can be removed",
          "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "file-printer"}])"));
    auto* peripherals = f.section<PeripheralsSection>();
    f.pick = "tcp-printer";
    peripherals->group("printer-port")->change_button("file-printer")->click();
    REQUIRE(f.asked);
    CHECK(f.asked->title == QStringLiteral("Change Printer Port"));
    CHECK(f.asked->commit == QStringLiteral("Change"));
    CHECK(*f.dialog->draft().get("/extensions") == ordered_json::parse(R"([{"name": "tcp-printer"}])"));
    REQUIRE(wait_until([&] { return peripherals->group("printer-port")->card("tcp-printer"); }));
    peripherals->group("printer-port")->remove_button("tcp-printer")->click();
    CHECK(f.dialog->draft().get("/extensions")->empty());
    REQUIRE(wait_until([&] { return peripherals->group("printer-port")->add_button(); }));
}

TEST_CASE("Discs sit beneath their adapter, with its own occupancy", "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-scsi"},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 0}}])"));
    auto* peripherals = f.section<PeripheralsSection>();
    AttachmentPointGroup* scsi = peripherals->group("1mhz-bus")->nested("acorn-scsi", "scsi");
    REQUIRE(scsi);
    CHECK(scsi->occupancy()->text() == QStringLiteral("1 of 7"));
    CHECK(scsi->card("scsi-hard-disc"));
    f.pick = "scsi-hard-disc";
    scsi->add_button()->click();
    CHECK((*f.dialog->draft().get("/extensions"))[2] ==
          ordered_json::parse(R"({"name": "scsi-hard-disc", "config": {"id": "scsi-hard-disc-1"}})"));
}

TEST_CASE("A disc naming no adapter is shown unattached, with its diagnostic and Remove",
          "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-scsi"},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "adapter-id": "gone"}}])"));
    f.diagnostics = ordered_json::parse(R"([{"severity": "error", "path": "/extensions/1",
        "location": "SCSI hard disc", "message": "no instance 'gone' provides scsi"}])");
    auto* peripherals = f.section<PeripheralsSection>();
    // Never under the adapter that is there.
    CHECK_FALSE(peripherals->group("1mhz-bus")->nested("acorn-scsi", "scsi")->card("scsi-hard-disc"));
    REQUIRE(peripherals->unattached());
    REQUIRE(peripherals->unattached()->card("scsi-hard-disc"));
    // Judged once anything is edited.
    f.dialog->draft_edited();
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    REQUIRE(wait_until([&] {
        return peripherals->unattached() &&
               shows(peripherals->unattached(), QStringLiteral("no instance 'gone' provides scsi"));
    }));
    peripherals->unattached()->remove_button("scsi-hard-disc")->click();
    CHECK(f.dialog->draft().get("/extensions")->size() == 1);
    REQUIRE(wait_until([&] { return !peripherals->unattached(); }));
}

TEST_CASE("An instance's own diagnostics show in its card, an orphan's at the foot",
          "[configuration][peripherals]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-rtc"},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 0}}])"));
    f.diagnostics = ordered_json::parse(R"([
        {"severity": "error", "path": "/extensions/0", "location": "x", "message": "the user port is taken"},
        {"severity": "error", "path": "/extensions/1", "location": "y", "message": "no SCSI adapter provides scsi"}])");
    auto* peripherals = f.section<PeripheralsSection>();
    f.pick = "acorn-scsi";
    peripherals->group("1mhz-bus")->add_button()->click();
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    REQUIRE(wait_until([&] { return shows(peripherals, QStringLiteral("the user port is taken")); }));
    CHECK(shows(peripherals->group("user-port"), QStringLiteral("the user port is taken")));
}

TEST_CASE("The chooser shows the selected entry's needs and provides", "[configuration][peripherals]") {
    AttachmentChoice choice;
    choice.title = QStringLiteral("Add to 1 MHz Bus");
    choice.commit = QStringLiteral("Add");
    choice.entries.push_back(ChooserEntry{"acorn-scsi", "Acorn SCSI", "An adapter.", {}, {"SCSI Bus"}});
    choice.entries.push_back(ChooserEntry{"x", "X", "", {"Unit", "Port"}, {}});
    AttachmentChooser chooser(choice);
    CHECK_FALSE(chooser.commit()->isEnabled());
    chooser.list()->setCurrentRow(0);
    CHECK(chooser.commit()->isEnabled());
    CHECK(chooser.detail()->text() == QStringLiteral("An adapter.\n\nProvides: SCSI Bus"));
    chooser.list()->setCurrentRow(1);
    CHECK(chooser.detail()->text() == QStringLiteral("Needs: Unit, Port"));
    CHECK(chooser.chosen() == "x");
}

namespace {

ordered_json model_b_with_startup() {
    auto document = model_b_with_disc();
    document["startup"] = ordered_json::parse(R"({"screen_mode": 7, "auto_boot": false})");
    return document;
}

}  // namespace

TEST_CASE("Keyboard shows the startup byte four ways", "[configuration][keyboard]") {
    ConfigurationFixture f(model_b_with_startup());
    auto* keyboard = f.section<KeyboardSection>();
    CHECK(keyboard->screen_mode()->count() == 8);
    CHECK(keyboard->screen_mode()->currentText() == QStringLiteral("7"));
    CHECK_FALSE(keyboard->auto_boot()->isChecked());
    REQUIRE(keyboard->link(7));
    CHECK(keyboard->link(7)->text() == QStringLiteral("Link 1: Filing system"));
    CHECK(keyboard->hex()->text() == QStringLiteral("FF"));
    CHECK(keyboard->decimal()->text() == QStringLiteral("255"));
    CHECK(f.section_names().contains(QStringLiteral("Keyboard")));
}

TEST_CASE("A screen mode or auto-boot writes the friendly pair", "[configuration][keyboard]") {
    ConfigurationFixture f(model_b_with_startup());
    auto* keyboard = f.section<KeyboardSection>();
    Q_EMIT keyboard->screen_mode()->activated(keyboard->screen_mode()->findData(3));
    keyboard->auto_boot()->click();
    CHECK(*f.dialog->draft().get("/startup") == ordered_json::parse(R"({"screen_mode": 3, "auto_boot": true})"));
    CHECK(keyboard->hex()->text() != QStringLiteral("FF"));
    CHECK(f.section_names().contains(QStringLiteral("Keyboard \u2022")));
}

TEST_CASE("A link away from its default writes the whole byte", "[configuration][keyboard]") {
    ConfigurationFixture f(model_b_with_startup());
    auto* keyboard = f.section<KeyboardSection>();
    keyboard->link(7)->click();
    const auto startup = *f.dialog->draft().get("/startup");
    REQUIRE(startup.contains("links"));
    CHECK_FALSE(startup.contains("screen_mode"));
    CHECK(keyboard->decimal()->text() == QString::number(startup["links"].get<int>()));
    // And back by the byte.
    keyboard->hex()->setText(QStringLiteral("&FF"));
    Q_EMIT keyboard->hex()->editingFinished();
    CHECK(*f.dialog->draft().get("/startup") == ordered_json::parse(R"({"screen_mode": 7, "auto_boot": false})"));
    CHECK(keyboard->hex()->text() == QStringLiteral("FF"));
}

TEST_CASE("A refused byte shows the byte as it is", "[configuration][keyboard]") {
    ConfigurationFixture f(model_b_with_startup());
    auto* keyboard = f.section<KeyboardSection>();
    keyboard->decimal()->setText(QStringLiteral("256"));
    Q_EMIT keyboard->decimal()->editingFinished();
    CHECK(keyboard->decimal()->text() == QStringLiteral("255"));
    CHECK_FALSE(f.dialog->draft().changed("/startup"));
}

TEST_CASE("Keyboard scrolls, each link's note whole and smaller than its link, at the dialog's default size",
          "[configuration][keyboard]") {
    ConfigurationFixture f(model_b_with_startup());
    f.dialog->show();
    f.dialog->reveal(SidebarMode::keyboard, std::string());
    QCoreApplication::processEvents();
    auto* keyboard = f.section<KeyboardSection>();
    auto* scroll = keyboard->findChild<QScrollArea*>();
    REQUIRE(scroll);
    // Scrolled down only: the content fits across what shows of it.
    CHECK(scroll->widget()->width() <= scroll->viewport()->width());
    int notes = 0;
    for (QLabel* label : keyboard->findChildren<QLabel*>()) {
        if (!label->isVisibleTo(keyboard) || !label->wordWrap() || label->text().isEmpty()) {
            continue;
        }
        INFO(label->text().toStdString());
        // Never squeezed to fit the dialog: every line of it shows.
        CHECK(label->height() >= label->heightForWidth(label->width()));
    }
    for (int bit = 0; bit < 8; ++bit) {
        QCheckBox* box = keyboard->link(bit);
        REQUIRE(box);
        auto* note = keyboard->findChild<QLabel*>(QStringLiteral("startupLinkNote%1").arg(bit));
        if (!note) {
            continue;
        }
        ++notes;
        INFO(box->text().toStdString());
        // A note on the link, not a label: the smaller secondary text.
        CHECK(note->font().pointSizeF() < box->font().pointSizeF());
        CHECK(note->foregroundRole() == QPalette::PlaceholderText);
    }
    CHECK(notes == 8);
}

TEST_CASE("Auto-boot says what it does in the client's words, not a link's", "[configuration][keyboard]") {
    ConfigurationFixture f(model_b_with_startup());
    auto* keyboard = f.section<KeyboardSection>();
    const QString own = QStringLiteral("reset or BREAK boots; SHIFT+reset or SHIFT+BREAK does not");
    CHECK(keyboard->auto_boot()->toolTip() == own);
    CHECK(shows(keyboard, own));
    // The link's own description stays under the link.
    REQUIRE(keyboard->link(3));
    auto* note = keyboard->findChild<QLabel*>(QStringLiteral("startupLinkNote3"));
    REQUIRE(note);
    CHECK(note->text().startsWith(QStringLiteral("When this link is made")));
}

TEST_CASE("Storage scrolls rather than squeezing its drives and discs to the dialog", "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_disc());
    f.dialog->show();
    f.dialog->reveal(SidebarMode::storage, std::string());
    QCoreApplication::processEvents();
    auto* storage = f.section<StorageSection>();
    auto* scroll = storage->findChild<QScrollArea*>();
    REQUIRE(scroll);
    CHECK(scroll->widget()->width() <= scroll->viewport()->width());
}

TEST_CASE("Processor holds the Tube's coprocessor and the speed", "[configuration][processor]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-65c02-coprocessor"}])"));
    auto* processor = f.section<ProcessorSection>();
    REQUIRE(processor->tube());
    CHECK(processor->tube()->card("acorn-65c02-coprocessor"));
    QStringList speeds;
    for (int i = 0; i < processor->speed()->count(); ++i) {
        speeds << processor->speed()->itemText(i);
    }
    CHECK(speeds == QStringList({QStringLiteral("1/4"), QStringLiteral("1/2"), QStringLiteral("1\u00d7"),
                                 QStringLiteral("2\u00d7"), QStringLiteral("4\u00d7"),
                                 QStringLiteral("8\u00d7"), QStringLiteral("Unlimited")}));
    CHECK(processor->speed()->currentText() == QStringLiteral("1\u00d7"));
    f.pick = "acorn-65c102-coprocessor";
    processor->tube()->change_button("acorn-65c02-coprocessor")->click();
    REQUIRE(f.asked);
    CHECK(f.asked->commit == QStringLiteral("Change"));
    CHECK(*f.dialog->draft().get("/extensions") == ordered_json::parse(R"([{"name": "acorn-65c102-coprocessor"}])"));
    REQUIRE(wait_until([&] { return processor->tube()->card("acorn-65c102-coprocessor"); }));
}

namespace {

std::string master_128_schema_text() {
    std::ifstream file(std::filesystem::path(BEEBIUM_LINUX_FIXTURES_DIRPATH) /
                       "describe-preset-schema-master-128.json");
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

ordered_json master_128_with_extensions(const char* extensions) {
    auto document = model_b_with_extensions(extensions);
    document["model"] = "master-128";
    return document;
}

}  // namespace

TEST_CASE("A Master 128's Processor holds a coprocessor on either Tube, placed with at",
          "[configuration][processor][at]") {
    ConfigurationFixture f(
        master_128_with_extensions(
            R"([{"name": "acorn-65c02-coprocessor", "config": {"at": "internal-tube"}}])"),
        [](ConfigurationFixture& fixture) { fixture.schema_text = master_128_schema_text(); });
    auto* processor = f.section<ProcessorSection>();
    REQUIRE(processor->tube());
    REQUIRE(processor->tube("internal-tube"));
    // Placed by its at: on the internal Tube, not the external one.
    CHECK(processor->tube("internal-tube")->card("acorn-65c02-coprocessor"));
    CHECK_FALSE(processor->tube()->card("acorn-65c02-coprocessor"));
    // Neither Tube is a peripheral.
    auto* peripherals = f.section<PeripheralsSection>();
    CHECK_FALSE(peripherals->group("tube"));
    CHECK_FALSE(peripherals->group("internal-tube"));
    // Changed for the other, it stays on its Tube.
    f.pick = "acorn-65c102-coprocessor";
    processor->tube("internal-tube")->change_button("acorn-65c02-coprocessor")->click();
    CHECK(*f.dialog->draft().get("/extensions") == ordered_json::parse(
              R"([{"name": "acorn-65c102-coprocessor", "config": {"at": "internal-tube"}}])"));
    REQUIRE(wait_until([&] {
        return processor->tube("internal-tube") &&
               processor->tube("internal-tube")->card("acorn-65c102-coprocessor");
    }));
    CHECK(f.section_names().contains(QStringLiteral("Processor \u2022")));
}

TEST_CASE("Speed writes a multiplier or unlimited, and keeps a preset's own", "[configuration][processor]") {
    auto document = model_b_with_disc();
    document["speed"] = 3.0;
    ConfigurationFixture f(document);
    auto* processor = f.section<ProcessorSection>();
    CHECK(processor->speed()->currentText() == QStringLiteral("3\u00d7"));
    Q_EMIT processor->speed()->activated(processor->speed()->count() - 1);
    CHECK(f.dialog->draft().get("/speed") == ordered_json("unlimited"));
    Q_EMIT processor->speed()->activated(processor->speed()->findText(QStringLiteral("1/2")));
    CHECK(f.dialog->draft().get("/speed") == ordered_json(0.5));
    CHECK(f.section_names().contains(QStringLiteral("Processor \u2022")));
}

TEST_CASE("Memory shows the MOS ROM first, above the sideways banks, by name from the ROM search path",
          "[configuration][memory][mos]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document);
    auto* memory = f.section<MemorySection>();
    f.dialog->show();
    f.dialog->reveal(SidebarMode::memory, std::string());
    QCoreApplication::processEvents();
    REQUIRE(memory->row_count() > 0);
    CHECK(memory->mos_title()->mapTo(memory, QPoint()).y() < memory->row_title(0)->mapTo(memory, QPoint()).y());
    // Not the processor's: Processor has no MOS ROM.
    for (QLabel* label : f.section<ProcessorSection>()->findChildren<QLabel*>()) {
        CHECK(label->text() != QStringLiteral("MOS ROM"));
    }
    REQUIRE(memory->mos_title());
    CHECK(memory->mos_title()->isVisibleTo(memory));
    CHECK(memory->mos_title()->text() == QStringLiteral("acorn-mos_1_20.rom"));
    // Unrecognised: the file name alone.
    CHECK_FALSE(memory->mos_caption()->isVisibleTo(memory));
    // As the preset has it: nothing to go back to.
    CHECK_FALSE(mos_item_enabled(memory, USE_DEFAULT));
    bool headed = false;
    for (QLabel* label : memory->findChildren<QLabel*>()) {
        headed = headed || label->text() == QStringLiteral("MOS ROM");
    }
    CHECK(headed);
    CHECK_FALSE(f.section_names().contains(QStringLiteral("Memory •")));
}

TEST_CASE("The MOS row has the sideways rows' one action control: Browse, Library, Use Default",
          "[configuration][memory][mos]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document);
    auto* memory = f.section<MemorySection>();
    REQUIRE(memory->row_count() > 0);
    // The same control as a sideways row's, and no buttons beside it.
    REQUIRE(memory->mos_actions());
    CHECK(memory->mos_actions()->isVisibleTo(memory));
    CHECK(memory->mos_actions()->text() == memory->row_actions(0)->text());
    CHECK(memory->mos_actions()->accessibleName() == memory->row_actions(0)->accessibleName());
    CHECK(memory->mos_actions()->parentWidget()->findChildren<QPushButton*>().isEmpty());
    std::unique_ptr<QMenu> menu(memory->mos_menu());
    QStringList texts;
    for (QAction* a : menu->actions()) {
        texts << (a->isSeparator() ? QStringLiteral("-") : a->text());
    }
    // Use Default where a sideways row has Clear; no Clear, no Copy Path.
    CHECK(texts == QStringList({MOS_BROWSE, QStringLiteral("Library"), USE_DEFAULT}));
    CHECK(action(menu.get(), QStringLiteral("Library"))->menu());
    // As the preset has it: nothing to go back to, and the tooltip names it.
    CHECK_FALSE(action(menu.get(), USE_DEFAULT)->isEnabled());
    CHECK(action(menu.get(), USE_DEFAULT)->toolTip() == QStringLiteral("acorn-mos_1_20.rom"));
}

TEST_CASE("A MOS ROM chosen from a file is written as its path; Use Default puts the preset's back",
          "[configuration][memory][mos]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document);
    auto* memory = f.section<MemorySection>();
    const int before = f.resolutions;
    f.answer = QStringLiteral("/home/me/roms/My MOS.rom");
    choose_mos(memory, MOS_BROWSE);
    CHECK(f.dialog->draft().get("/mos_image_uri") == ordered_json("/home/me/roms/My MOS.rom"));
    CHECK(memory->mos_title()->text() == QStringLiteral("My MOS.rom"));
    CHECK_FALSE(memory->mos_caption()->isVisibleTo(memory));
    CHECK(memory->mos_title()->toolTip() == QStringLiteral("/home/me/roms/My MOS.rom"));
    REQUIRE(wait_until([&] { return f.resolutions > before; }));
    CHECK(f.section_names().contains(QStringLiteral("Memory •")));
    choose_mos(memory, USE_DEFAULT);
    CHECK(f.dialog->draft().get("/mos_image_uri") == ordered_json("acorn-mos_1_20.rom"));
    CHECK_FALSE(mos_item_enabled(memory, USE_DEFAULT));
    CHECK_FALSE(f.section_names().contains(QStringLiteral("Memory •")));
}

TEST_CASE("A MOS ROM the server recognises shows its title over its file name",
          "[configuration][memory][mos]") {
    auto document = master_128_with_extensions("[]");
    document["mos_image_uri"] = "acorn-mos_3_20.rom";
    ConfigurationFixture f(document, [](ConfigurationFixture& fixture) {
        fixture.schema_text = master_128_schema_text();
        fixture.roms[QStringLiteral("acorn-mos_3_20.rom")] = described("Acorn MOS 3.20", "", {QStringLiteral("os")});
        fixture.roms[QStringLiteral("/home/me/roms/mos350.rom")] =
            described("Acorn MOS 3.50", "", {QStringLiteral("os")});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return memory->mos_title()->text() == QStringLiteral("Acorn MOS 3.20"); }));
    CHECK(memory->mos_caption()->isVisibleTo(memory));
    CHECK(memory->mos_caption()->text() == QStringLiteral("acorn-mos_3_20.rom"));
    // A file chosen: its title over its own name, its path the tooltip.
    f.answer = QStringLiteral("/home/me/roms/mos350.rom");
    choose_mos(memory, MOS_BROWSE);
    REQUIRE(wait_until([&] { return memory->mos_title()->text() == QStringLiteral("Acorn MOS 3.50"); }));
    CHECK(memory->mos_caption()->text() == QStringLiteral("mos350.rom"));
    CHECK(memory->mos_title()->toolTip() == QStringLiteral("/home/me/roms/mos350.rom"));
}

TEST_CASE("A cancelled MOS ROM Browse leaves the draft as it was", "[configuration][memory][mos]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document);
    auto* memory = f.section<MemorySection>();
    choose_mos(memory, MOS_BROWSE);  // no answer: cancelled
    CHECK(f.dialog->draft().get("/mos_image_uri") == ordered_json("acorn-mos_1_20.rom"));
}

TEST_CASE("A preset's own MOS ROM is its default, though not the model's", "[configuration][memory][mos]") {
    auto document = master_128_with_extensions("[]");
    document["mos_image_uri"] = "acorn-mos_3_50.rom";
    ConfigurationFixture f(document,
                           [](ConfigurationFixture& fixture) { fixture.schema_text = master_128_schema_text(); });
    auto* memory = f.section<MemorySection>();
    CHECK(memory->mos_title()->text() == QStringLiteral("acorn-mos_3_50.rom"));
    // The preset's own MOS is its default, not the model's.
    CHECK_FALSE(mos_item_enabled(memory, USE_DEFAULT));
    f.answer = QStringLiteral("/home/me/roms/My MOS.rom");
    choose_mos(memory, MOS_BROWSE);
    choose_mos(memory, USE_DEFAULT);
    CHECK(f.dialog->draft().get("/mos_image_uri") == ordered_json("acorn-mos_3_50.rom"));
    CHECK_FALSE(f.dialog->draft().changed("/mos_image_uri"));
}

TEST_CASE("The MOS ROM's diagnostics show beneath it, verbatim", "[configuration][memory][mos]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document);
    f.diagnostics = ordered_json::parse(R"([{"severity": "error", "path": "/mos_image_uri",
        "location": "MOS ROM", "message": "MOS ROM 'gone.rom' not found"}])");
    auto* memory = f.section<MemorySection>();
    f.answer = QStringLiteral("/home/me/roms/gone.rom");
    choose_mos(memory, MOS_BROWSE);
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    bool shown = false;
    for (QLabel* label : memory->findChildren<QLabel*>()) {
        shown = shown || (label->text() == QStringLiteral("MOS ROM 'gone.rom' not found") &&
                          label->isVisibleTo(memory));
    }
    CHECK(shown);
}

TEST_CASE("A model whose schema has no MOS ROM shows none", "[configuration][memory][mos]") {
    ConfigurationFixture f(model_b_with_disc(), [](ConfigurationFixture& fixture) {
        auto schema = ordered_json::parse(fixture.schema_text);
        auto& sections = schema["sections"];
        for (auto it = sections.begin(); it != sections.end(); ++it) {
            if (it->value("type", std::string()) == "mos_image_uri") {
                sections.erase(it);
                break;
            }
        }
        fixture.schema_text = schema.dump();
    });
    auto* memory = f.section<MemorySection>();
    CHECK_FALSE(memory->mos_title()->isVisibleTo(memory));
    CHECK_FALSE(memory->mos_actions()->isVisibleTo(memory));
}

namespace {

// A Master 128 as resolve-preset gives it: banks 14 and 15 from its MOS.
ordered_json master_128_with_mos(const char* mos, const char* dfs, const char* terminal) {
    auto document = master_128_with_extensions("[]");
    document["mos_image_uri"] = mos;
    document["sideways_bank"] = {{"slots", ordered_json::array({
        {{"slot", 14}, {"type", "rom"}, {"image_uri", dfs}, {"source", "mos"}},
        {{"slot", 15}, {"type", "rom"}, {"image_uri", terminal}, {"source", "mos"}}})}};
    return document;
}

}  // namespace

TEST_CASE("A Master's banks from its MOS follow a new MOS, their captions not claiming them from it",
          "[configuration][memory][mos]") {
    ConfigurationFixture f(
        master_128_with_mos("acorn-mos_3_20.rom", "acorn-dfs_2_24.rom", "acorn-terminal_1_20_mos_3_20.rom"),
        [](ConfigurationFixture& fixture) { fixture.schema_text = master_128_schema_text(); });
    auto* memory = f.section<MemorySection>();
    REQUIRE(memory->row_count() > 2);
    // Bank 15 first, the highest priority.
    CHECK(memory->row_title(0)->text() == QStringLiteral("acorn-terminal_1_20_mos_3_20.rom"));
    // They share a device with the MOS; the label and the title say which.
    CHECK_FALSE(memory->row_caption(0)->text().contains(QStringLiteral("MOS")));
    CHECK_FALSE(memory->row_caption(1)->text().contains(QStringLiteral("MOS")));

    // The server re-derives the banks for MOS 3.50; the draft takes them.
    f.resolved = master_128_with_mos("acorn-mos_3_50.rom", "acorn-dfs_2_45.rom", "acorn-terminal_1_20_mos_3_50.rom");
    f.answer = QStringLiteral("/home/me/roms/acorn-mos_3_50.rom");
    const int before = f.resolutions;
    choose_mos(memory, MOS_BROWSE);
    REQUIRE(wait_until([&] { return f.resolutions > before; }));
    REQUIRE(wait_until([&] {
        return memory->row_title(0)->text() == QStringLiteral("acorn-terminal_1_20_mos_3_50.rom");
    }));
    CHECK(f.dialog->draft().get("/sideways_bank/slots/0") == ordered_json::parse(
              R"({"slot": 14, "type": "rom", "image_uri": "acorn-dfs_2_45.rom", "source": "mos"})"));
    // The MOS as the user chose it, not as the scripted answer has it.
    CHECK(f.dialog->draft().get("/mos_image_uri") == ordered_json("/home/me/roms/acorn-mos_3_50.rom"));
}

TEST_CASE("An image chosen for a MOS bank is the user's, and its diagnostic shows at it",
          "[configuration][memory][mos]") {
    ConfigurationFixture f(
        master_128_with_mos("acorn-mos_3_20.rom", "acorn-dfs_2_24.rom", "acorn-terminal_1_20_mos_3_20.rom"),
        [](ConfigurationFixture& fixture) { fixture.schema_text = master_128_schema_text(); });
    f.diagnostics = ordered_json::parse(R"x([{"severity": "error", "path": "/sideways_bank/slots/1",
        "location": "MOS ROM (bank 15)", "message": "Bank 15 holds the MOS 3.50 set's Terminal ROM."}])x");
    auto* memory = f.section<MemorySection>();
    f.answer = QStringLiteral("/home/me/roms/acorn-terminal_1_20_mos_3_50.rom");
    std::unique_ptr<QMenu> menu(memory->row_menu(0));
    QAction* browse = nullptr;
    for (QAction* action : menu->actions()) {
        if (action->text() == QStringLiteral("Browse for ROM Image...")) {
            browse = action;
        }
    }
    REQUIRE(browse);
    browse->trigger();
    CHECK(f.dialog->draft().get("/sideways_bank/slots/1") == ordered_json::parse(
              R"({"slot": 15, "type": "rom", "image_uri": "/home/me/roms/acorn-terminal_1_20_mos_3_50.rom"})"));
    REQUIRE(wait_until([&] { return !f.dialog->diagnostics().empty(); }));
    bool shown = false;
    for (QLabel* label : memory->findChildren<QLabel*>()) {
        shown = shown || (label->text() == QStringLiteral("Bank 15 holds the MOS 3.50 set's Terminal ROM.") &&
                          label->isVisibleTo(memory));
    }
    CHECK(shown);
}

TEST_CASE("Econet off leaves the rest disabled; on seeds a station and transport",
          "[configuration][network]") {
    ConfigurationFixture f(model_b_with_disc());  // "econet": null
    auto* network = f.section<NetworkSection>();
    CHECK_FALSE(network->econet()->isChecked());
    CHECK_FALSE(network->station_number()->isEnabledTo(network));
    CHECK_FALSE(network->change_transport()->isEnabledTo(network));
    network->econet()->click();
    CHECK(*f.dialog->draft().get("/econet") ==
          ordered_json::parse(R"({"station": "auto", "transport": {"name": "aun", "parameters": {}}})"));
    CHECK(network->station_mode(EconetStation::Mode::automatic)->isChecked());
    CHECK(network->transport_name()->text() != QStringLiteral("None"));
    CHECK(network->transport_form());
    CHECK(f.section_names().contains(QStringLiteral("Network \u2022")));
    network->econet()->click();
    CHECK_FALSE(f.dialog->draft().get("/econet").has_value());  // absent, as null
    CHECK_FALSE(network->transport_form());
}

TEST_CASE("The station is a number held in range, auto, or auto in a range", "[configuration][network]") {
    auto document = model_b_with_disc();
    document["econet"] = ordered_json::parse(R"({"station": 80, "transport": null})");
    ConfigurationFixture f(document);
    auto* network = f.section<NetworkSection>();
    CHECK(network->station_mode(EconetStation::Mode::number)->isChecked());
    CHECK(network->station_number()->text() == QStringLiteral("80"));
    CHECK(network->transport_name()->text() == QStringLiteral("None"));
    network->station_number()->setText(QStringLiteral("300"));
    Q_EMIT network->station_number()->editingFinished();
    CHECK(f.dialog->draft().get("/econet/station") == ordered_json(254));
    CHECK(network->station_number()->text() == QStringLiteral("254"));
    network->station_mode(EconetStation::Mode::range)->click();
    CHECK(f.dialog->draft().get("/econet/station") == ordered_json("auto:1-253"));
    network->station_low()->setText(QStringLiteral("10"));
    Q_EMIT network->station_low()->editingFinished();
    CHECK(f.dialog->draft().get("/econet/station") == ordered_json("auto:10-253"));
}

TEST_CASE("Change Transport offers None first, and a transport starts afresh", "[configuration][network]") {
    auto document = model_b_with_disc();
    document["econet"] = ordered_json::parse(
        R"({"station": 80, "transport": {"name": "aun", "parameters": {"port": 32768}}})");
    ConfigurationFixture f(document);
    auto* network = f.section<NetworkSection>();
    f.pick = "piconet";
    network->change_transport()->click();
    REQUIRE(f.asked);
    CHECK(f.asked->title == QStringLiteral("Change Transport"));
    CHECK(f.asked->commit == QStringLiteral("Change"));
    CHECK(f.asked->selected == "aun");
    REQUIRE(f.asked->entries.size() == 3);
    CHECK(f.asked->entries[0].name.empty());
    CHECK(f.asked->entries[0].display_name == "None");
    CHECK(f.dialog->draft().get("/econet/transport") ==
          ordered_json::parse(R"({"name": "piconet", "parameters": {}})"));
    f.pick = "";
    network->change_transport()->click();
    CHECK_FALSE(f.dialog->draft().get("/econet/transport").has_value());  // absent, as null
    CHECK(network->transport_name()->text() == QStringLiteral("None"));
    CHECK_FALSE(network->transport_form());
}

TEST_CASE("Hard discs: the first disc fits an adapter, the last takes it out", "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_extensions("[]"));
    auto* storage = f.section<StorageSection>();
    REQUIRE(storage->hard_discs()->isVisibleTo(storage));
    CHECK(shows(storage->hard_discs(), QStringLiteral("No hard discs.")));
    storage->add_disc()->click();
    CHECK(*f.dialog->draft().get("/extensions") == ordered_json::parse(R"([{"name": "acorn-scsi"},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 0}}])"));
    REQUIRE(wait_until([&] { return storage->disc_count() == 1; }));
    f.answer = QStringLiteral("/home/me/discs/scsi0.dat");
    storage->disc_browse(0)->click();
    CHECK(f.dialog->draft().get("/extensions/1/config/image") == ordered_json("/home/me/discs/scsi0.dat"));
    REQUIRE(wait_until([&] { return storage->disc_field(0)->text() == QStringLiteral("/home/me/discs/scsi0.dat"); }));
    storage->disc_clear(0)->click();
    CHECK_FALSE(f.dialog->draft().get("/extensions/1/config/image").has_value());
    REQUIRE(wait_until([&] { return storage->disc_field(0)->text().isEmpty(); }));
    storage->disc_remove(0)->click();
    CHECK(f.dialog->draft().get("/extensions")->empty());
    REQUIRE(wait_until([&] { return storage->disc_count() == 0; }));
}

TEST_CASE("Hard discs: a duplicate address is marked, and a bare name is a working copy",
          "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-scsi"},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "image": "l3fs-v1_26b.dat"}},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 1}}])"));
    auto* storage = f.section<StorageSection>();
    REQUIRE(storage->disc_count() == 2);
    CHECK_FALSE(storage->disc_duplicate(1)->isVisibleTo(storage));
    CHECK(shows(storage->hard_discs(), QStringLiteral("A per-machine working copy is used")));
    CHECK_FALSE(storage->disc_adapter(0));  // one adapter
    Q_EMIT storage->disc_id(1)->activated(storage->disc_id(1)->findData(0));
    CHECK(f.dialog->draft().get("/extensions/2/config/scsi-id") == ordered_json(0));
    REQUIRE(wait_until([&] { return storage->disc_count() == 2 && storage->disc_duplicate(1)->isVisibleTo(storage); }));
    CHECK(storage->disc_duplicate(1)->toolTip() == QStringLiteral("Another disc uses SCSI ID 0, logical unit 0"));
    // Another unit at the same ID is another disc.
    Q_EMIT storage->disc_unit(1)->activated(storage->disc_unit(1)->findData(1));
    CHECK(f.dialog->draft().get("/extensions/2/config/lun") == ordered_json(1));
    REQUIRE(wait_until([&] { return storage->disc_count() == 2 && storage->disc_unit(1)->currentData() == 1; }));
    CHECK_FALSE(storage->disc_duplicate(1)->isVisibleTo(storage));
}

TEST_CASE("Hard discs: a row offers the SCSI ID and the logical unit, labelled as the schema labels them",
          "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-scsi"},
        {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 3}}])"));
    auto* storage = f.section<StorageSection>();
    REQUIRE(storage->disc_count() == 1);
    QComboBox* unit = storage->disc_unit(0);
    REQUIRE(unit);
    CHECK(unit->count() == 8);
    CHECK(unit->currentData() == 3);
    CHECK(shows(storage->hard_discs(), QStringLiteral("SCSI ID")));
    CHECK(shows(storage->hard_discs(), QStringLiteral("Logical unit")));
    CHECK(unit->toolTip() == QStringLiteral("ADFS sees logical units 0-3 of SCSI ID 0 as drives 0-3"));
    storage->add_disc()->click();
    CHECK((*f.dialog->draft().get("/extensions"))[2] ==
          ordered_json::parse(R"({"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 0}})"));
}

TEST_CASE("Hard discs: with several adapters, Add asks which and each disc names one",
          "[configuration][storage]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-scsi", "config": {"id": "a"}},
        {"name": "acorn-scsi", "config": {"id": "b"}}])"));
    auto* storage = f.section<StorageSection>();
    REQUIRE(storage->add_disc()->menu());
    QStringList items;
    for (QAction* a : storage->add_disc()->menu()->actions()) {
        items << a->text();
    }
    CHECK(items == QStringList({QStringLiteral("On a"), QStringLiteral("On b")}));
    storage->add_disc()->menu()->actions()[0]->trigger();
    CHECK((*f.dialog->draft().get("/extensions"))[2] ==
          ordered_json::parse(R"({"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 0, "adapter-id": "a"}})"));
    REQUIRE(wait_until([&] { return storage->disc_count() == 1; }));
    REQUIRE(storage->disc_adapter(0));
    CHECK(storage->disc_adapter(0)->currentText() == QStringLiteral("a"));
    Q_EMIT storage->disc_adapter(0)->activated(0);  // Last adapter
    CHECK_FALSE(f.dialog->draft().get("/extensions/2/config/adapter-id").has_value());
}

TEST_CASE("Hard discs: a full adapter adds no more", "[configuration][storage]") {
    std::string discs = R"([{"name": "acorn-scsi"})";
    for (int i = 0; i < 7; ++i) {
        discs += R"(, {"name": "scsi-hard-disc", "config": {"scsi-id": )" + std::to_string(i) + "}}";
    }
    discs += "]";
    ConfigurationFixture f(model_b_with_extensions(discs.c_str()));
    auto* storage = f.section<StorageSection>();
    CHECK_FALSE(storage->add_disc()->isEnabled());
    CHECK(storage->add_disc()->toolTip() == QStringLiteral("This machine holds at most 7 hard discs"));
}

TEST_CASE("A floppy drive's Clear empties it", "[configuration][storage]") {
    auto document = model_b_with_disc();
    document["storage"]["floppy_drives"][0]["image_uri"] = "file:///home/me/discs/Elite.ssd";
    ConfigurationFixture f(document);
    auto* storage = f.section<StorageSection>();
    storage->drive_clear(0)->click();
    CHECK(f.dialog->draft().json()["storage"]["floppy_drives"][0]["image_uri"].is_null());
    CHECK(storage->drive_field(0)->text().isEmpty());
}

TEST_CASE("A Tube change marks Processor, not Peripherals; a disc marks Storage",
          "[configuration][markers]") {
    ConfigurationFixture f(model_b_with_extensions(R"([{"name": "acorn-65c02-coprocessor"}])"));
    auto* processor = f.section<ProcessorSection>();
    f.pick = "acorn-65c102-coprocessor";
    processor->tube()->change_button("acorn-65c02-coprocessor")->click();
    REQUIRE(wait_until([&] { return f.section_names().contains(QStringLiteral("Processor \u2022")); }));
    CHECK(f.section_names().contains(QStringLiteral("Peripherals")));
    CHECK(f.section_names().contains(QStringLiteral("Storage")));
    f.section<StorageSection>()->add_disc()->click();
    REQUIRE(wait_until([&] { return f.section_names().contains(QStringLiteral("Storage \u2022")); }));
    CHECK(f.section_names().contains(QStringLiteral("Peripherals \u2022")));  // an adapter and disc
}

TEST_CASE("The ROM library is listed for the draft being built, again when the machine changes, not its name",
          "[configuration][memory][library]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document);
    REQUIRE(wait_until([&] { return !f.listed.empty(); }));
    CHECK(f.listed.size() == 1);
    CHECK(f.listed.back()["sideways_bank"] == document["sideways_bank"]);
    CHECK(f.listed.back()["mos_image_uri"] == ordered_json("acorn-mos_1_20.rom"));
    // The description bears on no verdict.
    f.dialog->description_field()->setText(QStringLiteral("For the classroom"));
    Q_EMIT f.dialog->description_field()->editingFinished();
    f.settle();
    CHECK(f.listed.size() == 1);
    auto* memory = f.section<MemorySection>();
    f.answer = QStringLiteral("/home/me/roms/My MOS.rom");
    choose_mos(memory, MOS_BROWSE);
    REQUIRE(wait_until([&] { return f.listed.size() == 2; }));
    CHECK(f.listed.back()["mos_image_uri"] == ordered_json("/home/me/roms/My MOS.rom"));
    f.settle();
    CHECK(f.listed.size() == 2);  // the resolution changed nothing more
}

namespace {

RomLibraryItem library_rom(const char* id, const char* title, const char* socket, bool usable = true,
                           int parts = 1, const char* description = "") {
    RomLibraryItem item;
    item.id = QString::fromUtf8(id);
    item.title = QString::fromUtf8(title);
    item.socket = QString::fromUtf8(socket);
    item.usable = usable;
    item.parts = parts;
    item.description = QString::fromUtf8(description);
    if (!usable) {
        item.reason = QStringLiteral("Already fitted.");
    }
    return item;
}

std::vector<RomLibraryItem> rom_library() {
    return {library_rom("view_3_0", "View A3.0", "sideways", true, 1, "The word processor."),
            library_rom("acorn-dfs_2_26", "Acorn DFS 2.26", "sideways", false),
            library_rom("acorn-mos_1_20", "Acorn MOS 1.20", "mos"),
            library_rom("acornsoft-logo_1_0e", "Logo 1.0e", "sideways", true, 2),
            library_rom("ample-nucleus", "AMPLE Nucleus", "")};
}

QMenu* submenu(QMenu* menu, const QString& text) {
    for (QAction* a : menu->actions()) {
        if (a->text() == text && a->menu()) {
            return a->menu();
        }
    }
    return nullptr;
}

// An item this model could take with hardware the draft does not have yet.
RomLibraryItem withheld_rom(const char* id, const char* title, const char* socket, const char* reason) {
    RomLibraryItem item = library_rom(id, title, socket, false);
    item.reason = QString::fromUtf8(reason);
    item.could_fit = true;
    return item;
}

RomLibraryItem preset_rom(const char* id, const char* title, const char* socket) {
    RomLibraryItem item = library_rom(id, title, socket);
    item.from_preset = true;
    return item;
}

// A menu's items with a separator as "-".
QStringList menu_layout(QMenu* menu) {
    QStringList texts;
    for (QAction* a : menu->actions()) {
        texts << (a->isSeparator() ? QStringLiteral("-") : a->text());
    }
    return texts;
}

QStringList action_texts(QMenu* menu) {
    QStringList texts;
    for (QAction* a : menu->actions()) {
        if (!a->isSeparator()) {
            texts << a->text();
        }
    }
    return texts;
}

std::optional<ordered_json> entry_slot_in(const ordered_json& draft, int slot) {
    for (const auto& entry : draft["sideways_bank"]["slots"]) {
        if (entry["slot"] == slot) {
            return std::optional<ordered_json>(std::in_place, entry);
        }
    }
    return std::nullopt;
}

std::optional<ordered_json> entry_at(ConfigurationFixture& f, int slot) {
    const auto slots = f.dialog->draft().get("/sideways_bank/slots");
    for (const auto& entry : slots.value_or(ordered_json::array())) {
        if (entry["slot"] == slot) {
            return std::optional<ordered_json>(std::in_place, entry);
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("An empty slot's title is secondary text on an enabled row, never the disabled tone",
          "[configuration][memory]") {
    ConfigurationFixture f(model_b_with_dfs());
    auto* memory = f.section<MemorySection>();
    // Slot 13 is empty, slot 15 holds BASIC.
    CHECK(memory->row_title(2)->text() == QStringLiteral("Empty"));
    CHECK(memory->row_title(2)->isEnabled());
    CHECK(memory->row_title(2)->foregroundRole() == QPalette::PlaceholderText);
    CHECK(memory->row_title(0)->foregroundRole() == QPalette::WindowText);
}

TEST_CASE("A slot's Library offers the usable sideways ROMs by title, and fits the one chosen by its id",
          "[configuration][memory][library]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) { f.library = rom_library(); });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> menu(memory->row_menu(2));
    QMenu* library = submenu(menu.get(), QStringLiteral("Library"));
    REQUIRE(library);
    CHECK(action_texts(menu.get()).indexOf(QStringLiteral("Library")) ==
          action_texts(menu.get()).indexOf(QStringLiteral("Browse for ROM Image...")) + 1);
    // Not the DFS already fitted, nor a MOS, nor what has no socket.
    CHECK(action_texts(library) == QStringList({QStringLiteral("Logo 1.0e"), QStringLiteral("View A3.0")}));
    QAction* view = action(library, QStringLiteral("View A3.0"));
    CHECK(view->toolTip() == QStringLiteral("The word processor."));
    CHECK(library->toolTipsVisible());
    view->trigger();
    CHECK(entry_at(f, 13) == ordered_json::parse(R"({"slot": 13, "type": "rom", "image_uri": "view_3_0"})"));
    CHECK(memory->row_title(2)->text() == QStringLiteral("View A3.0"));
    CHECK(memory->row_label(2)->text() == QStringLiteral("IC88 \u2022"));
}

TEST_CASE("A slot's Library lists the machine's own ROMs, a separator, then the built-in ones",
          "[configuration][memory][library]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.library = rom_library();
        f.library.push_back(preset_rom("house-rom", "House ROM", "sideways"));
        f.library.push_back(preset_rom("house-mos", "House MOS", "mos"));
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> menu(memory->row_menu(2));
    QMenu* library = submenu(menu.get(), QStringLiteral("Library"));
    REQUIRE(library);
    CHECK(menu_layout(library) ==
          QStringList({QStringLiteral("House ROM"), QStringLiteral("-"), QStringLiteral("Logo 1.0e"),
                       QStringLiteral("View A3.0")}));
    std::unique_ptr<QMenu> mos(memory->mos_menu());
    CHECK(menu_layout(submenu(mos.get(), QStringLiteral("Library"))) ==
          QStringList({QStringLiteral("House MOS"), QStringLiteral("-"), QStringLiteral("Acorn MOS 1.20")}));
}

TEST_CASE("A slot's Library says so when it offers nothing", "[configuration][memory][library]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.library = {library_rom("acorn-dfs_2_26", "Acorn DFS 2.26", "sideways", false),
                     library_rom("acorn-mos_1_20", "Acorn MOS 1.20", "mos")};
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> menu(memory->row_menu(3));
    QMenu* library = submenu(menu.get(), QStringLiteral("Library"));
    REQUIRE(library);
    REQUIRE(library->actions().size() == 1);
    CHECK(library->actions().front()->text() == QStringLiteral("No library ROMs for this slot"));
    CHECK_FALSE(library->actions().front()->isEnabled());
}

TEST_CASE("A slot's Library ends with a count of the ROMs other hardware would make fit",
          "[configuration][memory][library][withheld]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.library = rom_library();
        f.library.push_back(withheld_rom("acorn-hibasic_3", "Hi-BASIC 3", "sideways",
                                         "Needs a 6502 second processor fitted."));
        f.library.push_back(withheld_rom("hybrid-ample_1_00", "Hybrid AMPLE 1.00", "sideways",
                                         "Needs the Hybrid Music 5000 fitted."));
        f.library.push_back(withheld_rom("odd-mos", "Odd MOS", "mos", "Needs the 8271 disc controller."));
        // Never on this model: not counted.
        f.library.push_back(library_rom("view_b3_0", "View B3.0", "sideways", false));
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> menu(memory->row_menu(2));
    QMenu* library = submenu(menu.get(), QStringLiteral("Library"));
    REQUIRE(library);
    CHECK(menu_layout(library) ==
          QStringList({QStringLiteral("Logo 1.0e"), QStringLiteral("View A3.0"), QStringLiteral("-"),
                       QStringLiteral("2 more need hardware not yet fitted...")}));
    CHECK(action(library, QStringLiteral("2 more need hardware not yet fitted..."))->isEnabled());

    // The MOS row's Library by the same rule, for its own socket.
    std::unique_ptr<QMenu> mos(memory->mos_menu());
    CHECK(menu_layout(submenu(mos.get(), QStringLiteral("Library"))) ==
          QStringList({QStringLiteral("Acorn MOS 1.20"), QStringLiteral("-"),
                       QStringLiteral("1 more needs hardware not yet fitted...")}));
}

TEST_CASE("A Library with nothing withheld has no count line", "[configuration][memory][library][withheld]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.library = rom_library();
        f.library.push_back(library_rom("view_b3_0", "View B3.0", "sideways", false));
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> menu(memory->row_menu(2));
    CHECK(menu_layout(submenu(menu.get(), QStringLiteral("Library"))) ==
          QStringList({QStringLiteral("Logo 1.0e"), QStringLiteral("View A3.0")}));
    std::unique_ptr<QMenu> mos(memory->mos_menu());
    CHECK(menu_layout(submenu(mos.get(), QStringLiteral("Library"))) == QStringList({QStringLiteral("Acorn MOS 1.20")}));
}

TEST_CASE("With no ROM to offer, the Library still counts what other hardware would make fit",
          "[configuration][memory][library][withheld]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.library = {withheld_rom("acorn-hibasic_3", "Hi-BASIC 3", "sideways",
                                  "Needs a 6502 second processor fitted.")};
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> menu(memory->row_menu(2));
    CHECK(menu_layout(submenu(menu.get(), QStringLiteral("Library"))) ==
          QStringList({QStringLiteral("No library ROMs for this slot"), QStringLiteral("-"),
                       QStringLiteral("1 more needs hardware not yet fitted...")}));
}

TEST_CASE("The count line opens a dialog of the withheld ROMs, each with the server's reason, that fits nothing",
          "[configuration][memory][library][withheld]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        f.library = rom_library();
        f.library.push_back(withheld_rom("hybrid-ample_1_00", "Hybrid AMPLE 1.00", "sideways",
                                         "Needs the Hybrid Music 5000 fitted."));
        f.library.push_back(withheld_rom("acorn-hibasic_3", "Hi-BASIC 3", "sideways",
                                         "Needs a 6502 second processor fitted."));
        f.library.push_back(library_rom("view_b3_0", "View B3.0", "sideways", false));
        f.library.push_back(withheld_rom("odd-mos", "Odd MOS", "mos", "Needs the 8271 disc controller."));
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    const auto before = f.dialog->draft().serialise();
    std::unique_ptr<QMenu> menu(memory->row_menu(2));
    action(submenu(menu.get(), QStringLiteral("Library")), QStringLiteral("2 more need hardware not yet fitted..."))
        ->trigger();
    auto* withheld = memory->findChild<WithheldRomsDialog*>();
    REQUIRE(withheld);
    CHECK(withheld->isVisible());
    // By title; the model's exclusions and the other socket's are not there.
    REQUIRE(withheld->row_count() == 2);
    CHECK(withheld->title_label(0)->text() == QStringLiteral("Hi-BASIC 3"));
    CHECK(withheld->reason_label(0)->text() == QStringLiteral("Needs a 6502 second processor fitted."));
    CHECK(withheld->title_label(1)->text() == QStringLiteral("Hybrid AMPLE 1.00"));
    CHECK(withheld->reason_label(1)->text() == QStringLiteral("Needs the Hybrid Music 5000 fitted."));
    // The reason in the secondary tone.
    CHECK(withheld->reason_label(0)->foregroundRole() == QPalette::PlaceholderText);
    // One control, Close, and closing fits nothing.
    REQUIRE(withheld->findChildren<QPushButton*>().size() == 1);
    QPushButton* close = withheld->findChildren<QPushButton*>().front();
    CHECK(withheld->buttons()->buttonRole(close) == QDialogButtonBox::RejectRole);
    close->click();
    CHECK_FALSE(withheld->isVisible());
    CHECK(f.dialog->draft().serialise() == before);
}

TEST_CASE("A ROM set fills its slot and the one below, each part by its own file, and clears as a pair",
          "[configuration][memory][library]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) { f.library = rom_library(); });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(2));
        action(submenu(menu.get(), QStringLiteral("Library")), QStringLiteral("Logo 1.0e"))->trigger();
    }
    // Each bank names its part, so the server fits them as any ROM.
    CHECK(entry_at(f, 13) ==
          ordered_json::parse(R"({"slot": 13, "type": "rom", "image_uri": "acornsoft-logo_1_0e.1.rom"})"));
    CHECK(entry_at(f, 12) ==
          ordered_json::parse(R"({"slot": 12, "type": "rom", "image_uri": "acornsoft-logo_1_0e.2.rom"})"));
    CHECK(memory->row_title(2)->text() == QStringLiteral("Logo 1.0e"));
    CHECK(memory->row_title(3)->text() == QStringLiteral("Logo 1.0e part 2"));
    CHECK(memory->row_title(3)->isEnabled());
    CHECK(memory->row_kind(3)->currentText() == QStringLiteral("ROM"));
    CHECK_FALSE(memory->row_kind(3)->isEnabled());
    {
        // A further part clears with its set and moves on its own.
        std::unique_ptr<QMenu> part(memory->row_menu(3));
        CHECK(action_texts(part.get()) ==
              QStringList({QStringLiteral("Clear"), QStringLiteral("Move Up"), QStringLiteral("Move Down")}));
        action(part.get(), QStringLiteral("Clear"))->trigger();
    }
    CHECK(memory->row_title(2)->text() == QStringLiteral("Empty"));
    CHECK(memory->row_title(3)->text() == QStringLiteral("Empty"));
    CHECK(entry_at(f, 13) == ordered_json::parse(R"({"slot": 13, "type": "empty"})"));
    CHECK(entry_at(f, 12) == ordered_json::parse(R"({"slot": 12, "type": "empty"})"));
    CHECK(memory->row_kind(3)->isEnabled());
}

TEST_CASE("Clearing a set's own slot clears its part too", "[configuration][memory][library]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) { f.library = rom_library(); });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(2));
        action(submenu(menu.get(), QStringLiteral("Library")), QStringLiteral("Logo 1.0e"))->trigger();
    }
    Q_EMIT memory->row_kind(2)->activated(memory->row_kind(2)->findData(QStringLiteral("empty")));
    CHECK(memory->row_title(3)->text() == QStringLiteral("Empty"));
    CHECK(entry_at(f, 12) == ordered_json::parse(R"({"slot": 12, "type": "empty"})"));
}

namespace {

// A Model B draft on a board of one-slot sockets at these slots, highest
// first, with BASIC in 15 and these slots' banks holding View.
void single_slot_board(ConfigurationFixture& f, std::initializer_list<int> slots) {
    auto schema = ordered_json::parse(f.schema_text);
    for (auto& section : schema["sections"]) {
        if (section["type"] == "sideways_bank") {
            section["has_aliasing"] = false;
            section["sockets"] = ordered_json::array();
            for (int slot : slots) {
                section["sockets"].push_back(
                    {{"label", "Slot " + std::to_string(slot)}, {"slots", {slot}},
                     {"capabilities", {"rom", "ram", "empty"}}});
            }
        }
    }
    f.schema_text = schema.dump();
}

ordered_json board_draft(std::initializer_list<int> view_slots) {
    auto document = model_b_with_disc();
    for (int slot : view_slots) {
        document["sideways_bank"]["slots"].push_back(
            {{"slot", slot}, {"type", "rom"}, {"image_uri", "view_3_0"}});
    }
    return document;
}

int row_of_slot(MemorySection* memory, int slot) {
    for (int row = 0;; ++row) {
        // "Slot 1", or "Slot 1 *" once changed; never "Slot 15".
        if (memory->row_label(row)->text().section(QLatin1Char(' '), 0, 1) == QStringLiteral("Slot %1").arg(slot)) {
            return row;
        }
    }
}

void choose_logo(MemorySection* memory, int row) {
    std::unique_ptr<QMenu> menu(memory->row_menu(row));
    QAction* logo = action(submenu(menu.get(), QStringLiteral("Library")), QStringLiteral("Logo 1.0e"));
    REQUIRE(logo);
    logo->trigger();
}

}  // namespace

TEST_CASE("A set's part 2 goes to the next free slot below when its neighbour is taken",
          "[configuration][memory][library]") {
    ConfigurationFixture f(board_draft({12}), [](ConfigurationFixture& f) {
        f.library = rom_library();
        single_slot_board(f, {15, 14, 13, 12, 11, 10});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    choose_logo(memory, row_of_slot(memory, 13));
    CHECK(entry_at(f, 13) ==
          ordered_json::parse(R"({"slot": 13, "type": "rom", "image_uri": "acornsoft-logo_1_0e.1.rom"})"));
    CHECK(entry_at(f, 12) == ordered_json::parse(R"({"slot": 12, "type": "rom", "image_uri": "view_3_0"})"));
    CHECK(entry_at(f, 11) ==
          ordered_json::parse(R"({"slot": 11, "type": "rom", "image_uri": "acornsoft-logo_1_0e.2.rom"})"));
    CHECK(memory->row_title(row_of_slot(memory, 11))->text() == QStringLiteral("Logo 1.0e part 2"));
}

TEST_CASE("A set's part 2 goes above when nothing below is free", "[configuration][memory][library]") {
    ConfigurationFixture f(board_draft({12, 11}), [](ConfigurationFixture& f) {
        f.library = rom_library();
        single_slot_board(f, {15, 14, 13, 12, 11});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    choose_logo(memory, row_of_slot(memory, 13));
    CHECK(entry_at(f, 13) ==
          ordered_json::parse(R"({"slot": 13, "type": "rom", "image_uri": "acornsoft-logo_1_0e.1.rom"})"));
    CHECK(entry_at(f, 14) ==
          ordered_json::parse(R"({"slot": 14, "type": "rom", "image_uri": "acornsoft-logo_1_0e.2.rom"})"));
}

TEST_CASE("A set chosen for slot 0 puts its part 2 in slot 1", "[configuration][memory][library]") {
    ConfigurationFixture f(board_draft({}), [](ConfigurationFixture& f) {
        f.library = rom_library();
        single_slot_board(f, {15, 1, 0});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    choose_logo(memory, row_of_slot(memory, 0));
    CHECK(entry_at(f, 0) ==
          ordered_json::parse(R"({"slot": 0, "type": "rom", "image_uri": "acornsoft-logo_1_0e.1.rom"})"));
    CHECK(entry_at(f, 1) ==
          ordered_json::parse(R"({"slot": 1, "type": "rom", "image_uri": "acornsoft-logo_1_0e.2.rom"})"));
    CHECK(memory->row_title(row_of_slot(memory, 1))->text() == QStringLiteral("Logo 1.0e part 2"));
}

TEST_CASE("A set is offered on the lowest slot too, its part 2 going above",
          "[configuration][memory][library]") {
    ConfigurationFixture f(board_draft({}), [](ConfigurationFixture& f) {
        f.library = rom_library();
        single_slot_board(f, {15, 14});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> lowest(memory->row_menu(1));
    CHECK(action_texts(submenu(lowest.get(), QStringLiteral("Library"))).contains(QStringLiteral("Logo 1.0e")));
}

TEST_CASE("A set's parts move each on its own and still read as the set's",
          "[configuration][memory][library]") {
    ConfigurationFixture f(board_draft({}), [](ConfigurationFixture& f) {
        f.library = rom_library();
        single_slot_board(f, {15, 14, 13, 12});
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    choose_logo(memory, row_of_slot(memory, 14));  // part 2 into 13
    {
        std::unique_ptr<QMenu> part(memory->row_menu(row_of_slot(memory, 13)));
        QAction* down = action(part.get(), QStringLiteral("Move Down"));
        REQUIRE(down->isEnabled());
        down->trigger();
    }
    CHECK(memory->row_title(row_of_slot(memory, 12))->text() == QStringLiteral("Logo 1.0e part 2"));
    CHECK(memory->row_title(row_of_slot(memory, 13))->text() == QStringLiteral("Empty"));
    {
        std::unique_ptr<QMenu> whole(memory->row_menu(row_of_slot(memory, 14)));
        CHECK(action(whole.get(), QStringLiteral("Move Up"))->isEnabled());
        CHECK(action(whole.get(), QStringLiteral("Move Down"))->isEnabled());
    }
    // Apart, they still clear as a pair.
    std::unique_ptr<QMenu> part(memory->row_menu(row_of_slot(memory, 12)));
    action(part.get(), QStringLiteral("Clear"))->trigger();
    CHECK(memory->row_title(row_of_slot(memory, 14))->text() == QStringLiteral("Empty"));
}

TEST_CASE("The MOS field's Library offers the server's MOS ROMs by title, and carries the one chosen by its id",
          "[configuration][memory][mos][library]") {
    auto document = model_b_with_disc();
    document["mos_image_uri"] = "acorn-mos_1_20.rom";
    ConfigurationFixture f(document, [](ConfigurationFixture& f) {
        f.library = rom_library();
        f.library.push_back(library_rom("acorn-mos_2_0", "Acorn MOS 2.00", "mos", true, 1, "The American MOS."));
        f.library.push_back(library_rom("acorn-mos_3_50", "Acorn MOS 3.50", "mos", false));
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> mos(memory->mos_menu());
    QMenu* menu = submenu(mos.get(), QStringLiteral("Library"));
    REQUIRE(menu);
    CHECK(action_texts(menu) == QStringList({QStringLiteral("Acorn MOS 1.20"), QStringLiteral("Acorn MOS 2.00")}));
    QAction* chosen = action(menu, QStringLiteral("Acorn MOS 2.00"));
    CHECK(chosen->toolTip() == QStringLiteral("The American MOS."));
    chosen->trigger();
    CHECK(f.dialog->draft().get("/mos_image_uri") == ordered_json("acorn-mos_2_0"));
    CHECK(memory->mos_title()->text() == QStringLiteral("Acorn MOS 2.00"));
    CHECK_FALSE(memory->mos_caption()->isVisibleTo(memory));
    CHECK(mos_item_enabled(memory, USE_DEFAULT));
}

TEST_CASE("The MOS field's Library says so when it offers nothing", "[configuration][memory][mos][library]") {
    ConfigurationFixture f(model_b_with_disc(), [](ConfigurationFixture& f) {
        f.library = {library_rom("view_3_0", "View A3.0", "sideways")};
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    std::unique_ptr<QMenu> mos(memory->mos_menu());
    QMenu* menu = submenu(mos.get(), QStringLiteral("Library"));
    REQUIRE(menu);
    REQUIRE(menu->actions().size() == 1);
    CHECK(menu->actions().front()->text() == QStringLiteral("No library MOS ROMs for this machine"));
    CHECK_FALSE(menu->actions().front()->isEnabled());
}

TEST_CASE("An occupied slot's Library is listed with that slot emptied, to replace what is there",
          "[configuration][memory][library]") {
    ConfigurationFixture f(model_b_with_dfs(), [](ConfigurationFixture& f) {
        // A free socket only where the DFS was: View fits only in its place.
        f.librarian = [](const ordered_json& draft) {
            bool freed = false;
            for (const auto& entry : draft["sideways_bank"]["slots"]) {
                freed = freed || (entry["slot"] == 14 && entry["type"] == "empty");
            }
            auto view = library_rom("view_3_0", "View A3.0", "sideways", freed);
            if (!freed) {
                view.reason = QStringLiteral("Needs a free sideways socket; this machine has none.");
            }
            return std::vector<RomLibraryItem>{view};
        };
    });
    auto* memory = f.section<MemorySection>();
    REQUIRE(wait_until([&] { return !f.dialog->rom_library().empty(); }));
    const auto asked = f.listed.size();
    {
        // An empty slot has the draft's own verdict, asked for nothing more.
        std::unique_ptr<QMenu> menu(memory->row_menu(2));
        CHECK(action_texts(submenu(menu.get(), QStringLiteral("Library"))) ==
              QStringList{QStringLiteral("No library ROMs for this slot")});
        CHECK(f.listed.size() == asked);
    }
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(1));
        QMenu* library = submenu(menu.get(), QStringLiteral("Library"));
        REQUIRE(wait_until([&] { return action_texts(library) == QStringList{QStringLiteral("View A3.0")}; }));
    }
    REQUIRE(f.listed.size() == asked + 1);
    // The draft with slot 14 emptied, the rest as it is.
    CHECK(entry_slot_in(f.listed.back(), 14) == ordered_json::parse(R"({"slot": 14, "type": "empty"})"));
    CHECK(entry_slot_in(f.listed.back(), 15) == entry_at(f, 15));
    CHECK(entry_at(f, 14) == ordered_json::parse(R"({"slot": 14, "type": "rom", "image_uri": "acorn-dfs_2_26.rom"})"));
    {
        // Asked once while the draft stays as it is.
        std::unique_ptr<QMenu> menu(memory->row_menu(1));
        CHECK(action_texts(submenu(menu.get(), QStringLiteral("Library"))) == QStringList{QStringLiteral("View A3.0")});
        action(submenu(menu.get(), QStringLiteral("Library")), QStringLiteral("View A3.0"))->trigger();
    }
    CHECK(f.listed.size() == asked + 2);  // and the edited draft listed afresh
    CHECK(entry_at(f, 14) == ordered_json::parse(R"({"slot": 14, "type": "rom", "image_uri": "view_3_0"})"));
}

namespace {

std::vector<BlankHardDisc> adfs_blanks() {
    return {{QStringLiteral("Acorn ADFS 10 MB"), 10002432},
            {QStringLiteral("Acorn ADFS 20 MB"), 20004864},
            {QStringLiteral("Acorn ADFS 30 MB"), 30007296}};
}

const char* ONE_DISC = R"([{"name": "acorn-scsi"}, {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 0}}])";

}  // namespace

TEST_CASE("Hard discs: with no blank templates, a row's Browse... chooses a file at once",
          "[configuration][storage][blank-hard-disc]") {
    ConfigurationFixture f(model_b_with_extensions(ONE_DISC));
    auto* storage = f.section<StorageSection>();
    REQUIRE(storage->disc_count() == 1);
    CHECK(storage->disc_browse(0)->text() == QStringLiteral("Browse..."));
    CHECK_FALSE(storage->disc_browse(0)->menu());
}

TEST_CASE("Hard discs: a row's Browse menu holds Browse... and the server's blank hard discs, asked once",
          "[configuration][storage][blank-hard-disc]") {
    ConfigurationFixture f(model_b_with_extensions(ONE_DISC),
                           [](ConfigurationFixture& g) { g.blank_hard_discs = adfs_blanks(); });
    auto* storage = f.section<StorageSection>();
    REQUIRE(wait_until([&] { return storage->disc_count() == 1 && storage->disc_browse(0)->menu(); }));
    CHECK(storage->disc_browse(0)->text() == QStringLiteral("Browse"));
    QMenu* menu = storage->disc_browse(0)->menu();
    CHECK(action_texts(menu) == QStringList({QStringLiteral("Browse..."), QStringLiteral("New Blank Hard Disc")}));
    QMenu* blanks = submenu(menu, QStringLiteral("New Blank Hard Disc"));
    REQUIRE(blanks);
    CHECK(action_texts(blanks) == QStringList({QStringLiteral("Acorn ADFS 10 MB"), QStringLiteral("Acorn ADFS 20 MB"),
                                               QStringLiteral("Acorn ADFS 30 MB")}));
    // Browse... chooses a file, as the button did.
    f.answer = QStringLiteral("/home/me/discs/scsi0.dat");
    action(menu, QStringLiteral("Browse..."))->trigger();
    CHECK(f.dialog->draft().get("/extensions/1/config/image") == ordered_json("/home/me/discs/scsi0.dat"));
    REQUIRE(wait_until([&] { return storage->disc_field(0)->text() == QStringLiteral("/home/me/discs/scsi0.dat"); }));
    storage->add_disc()->click();
    REQUIRE(wait_until([&] { return storage->disc_count() == 2 && storage->disc_browse(1)->menu(); }));
    CHECK(f.blank_listings == 1);
}

TEST_CASE("Hard discs: New Blank Hard Disc asks where, creates the disc, and the row takes its path",
          "[configuration][storage][blank-hard-disc]") {
    ConfigurationFixture f(model_b_with_extensions(ONE_DISC),
                           [](ConfigurationFixture& g) { g.blank_hard_discs = adfs_blanks(); });
    auto* storage = f.section<StorageSection>();
    REQUIRE(wait_until([&] { return storage->disc_count() == 1 && storage->disc_browse(0)->menu(); }));
    f.answer = QStringLiteral("/home/me/discs/work");
    action(submenu(storage->disc_browse(0)->menu(), QStringLiteral("New Blank Hard Disc")),
           QStringLiteral("Acorn ADFS 20 MB"))
        ->trigger();
    REQUIRE(f.browsed);
    CHECK(f.browsed->chooser == FormBrowse::Chooser::save_file);
    CHECK(f.browsed->current == "Acorn ADFS 20 MB.dat");  // the label proposed as the name
    CHECK(f.browsed->extensions == std::vector<std::string>{"dat"});
    REQUIRE(f.creations.size() == 1);
    CHECK(f.creations[0].label == QStringLiteral("Acorn ADFS 20 MB"));
    CHECK(f.creations[0].destination == QStringLiteral("/home/me/discs/work.dat"));  // .dat kept
    CHECK_FALSE(f.creations[0].overwrite);
    REQUIRE(wait_until([&] { return storage->disc_field(0)->text() == QStringLiteral("/home/me/discs/work.dat"); }));
    CHECK(f.dialog->draft().get("/extensions/1/config/image") == ordered_json("/home/me/discs/work.dat"));
}

TEST_CASE("Hard discs: a blank hard disc replaces one only when the chooser confirmed it",
          "[configuration][storage][blank-hard-disc]") {
    QTemporaryDir directory;
    const QString existing_filepath = directory.filePath(QStringLiteral("old.dat"));
    QFile file(existing_filepath);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.close();
    ConfigurationFixture f(model_b_with_extensions(ONE_DISC),
                           [](ConfigurationFixture& g) { g.blank_hard_discs = adfs_blanks(); });
    auto* storage = f.section<StorageSection>();
    REQUIRE(wait_until([&] { return storage->disc_count() == 1 && storage->disc_browse(0)->menu(); }));
    f.answer = existing_filepath;
    action(submenu(storage->disc_browse(0)->menu(), QStringLiteral("New Blank Hard Disc")),
           QStringLiteral("Acorn ADFS 10 MB"))
        ->trigger();
    REQUIRE(f.creations.size() == 1);
    CHECK(f.creations[0].overwrite);
}

TEST_CASE("Hard discs: a blank hard disc that could not be made is told on its row, the image unchanged",
          "[configuration][storage][blank-hard-disc]") {
    ConfigurationFixture f(model_b_with_extensions(ONE_DISC), [](ConfigurationFixture& g) {
        g.blank_hard_discs = adfs_blanks();
        g.creator = [](const ConfigurationFixture::HardDiscCreation&) {
            return CliResult{true, 73, {}, QStringLiteral("Error: destination already exists: /home/me/discs/work.dsc\n")};
        };
    });
    auto* storage = f.section<StorageSection>();
    REQUIRE(wait_until([&] { return storage->disc_count() == 1 && storage->disc_browse(0)->menu(); }));
    f.answer = QStringLiteral("/home/me/discs/work.dat");
    action(submenu(storage->disc_browse(0)->menu(), QStringLiteral("New Blank Hard Disc")),
           QStringLiteral("Acorn ADFS 10 MB"))
        ->trigger();
    REQUIRE(wait_until([&] {
        return shows(storage->hard_discs(),
                     QStringLiteral("A file already exists there.\ndestination already exists: /home/me/discs/work.dsc"));
    }));
    CHECK_FALSE(f.dialog->draft().get("/extensions/1/config/image").has_value());
    // The next edit of the discs clears it.
    storage->add_disc()->click();
    REQUIRE(wait_until([&] { return storage->disc_count() == 2; }));
    CHECK_FALSE(shows(storage->hard_discs(),
                      QStringLiteral("A file already exists there.\ndestination already exists: /home/me/discs/work.dsc")));
}
