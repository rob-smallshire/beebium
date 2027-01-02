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

// The configuration editor's Configuration section (client specification
// 5.11), over the Master 128's and the Integra-B's schemas as a server
// describes them.

#include "app/configuration/KeyboardSection.hpp"
#include "app/configuration/NvramSection.hpp"

#include "ConfigurationFixture.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;
using nlohmann::ordered_json;

namespace {

std::string schema_text_of(const std::string& model) {
    std::ifstream file(std::filesystem::path(BEEBIUM_PRESET_SCHEMA_FIXTURES_DIRPATH) / (model + ".json"));
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// The schema with the filing system and language options marked as naming
// a sideways slot, or with no option so marked.
std::string slot_marked(const std::string& text, bool marked) {
    ordered_json document = ordered_json::parse(text);
    for (auto& section : document["sections"]) {
        if (section["type"] != "nvram") {
            continue;
        }
        for (auto& item : section["options"]) {
            item.erase("refers_to");
            if (marked && (item["key"] == "file" || item["key"] == "lang")) {
                item["refers_to"] = "sideways_slot";
            }
        }
    }
    return document.dump();
}

// What resolve-preset writes for the Master's nvram: every option, the
// seed's values filled in.
ordered_json master_seed() {
    return ordered_json::parse(R"({"fs": [0, 254], "ps": [0, 235], "file": 13, "lang": 12, "unplug": [], "mode": 7, "tv_position": 0,
        "tv_interlace": false,
        "fdrive": 3, "caps": "lock", "dir": false, "drive": "floppy", "delay": 50, "repeat": 10,
        "ignore": 10, "tube": true, "baud": 4, "print": 1, "loud": true, "tube_location": "internal",
        "scroll": true, "boot": false, "data": 4})");
}

ordered_json document(const std::string& model, const ordered_json& configure) {
    ordered_json d = ordered_json::parse(R"({
      "name": "Test", "speed": 1.0,
      "storage": {"fdc_socket": null,
                  "floppy_drives": [{"drive": 0, "image_uri": null}, {"drive": 1, "image_uri": null}]},
      "sideways_bank": {"slots": []},
      "econet": null, "extensions": []})");
    d["model"] = model;
    d["nvram"] = {{"configure", configure}, {"bytes", ordered_json::object()}};
    return d;
}

// A fake server's resolution: the draft with every option filled in from a
// seed that follows the draft's extensions, as the Integra-B's tube does.
ordered_json resolve_over(const ordered_json& sent, ordered_json seed, const std::string& follows_tube) {
    if (!follows_tube.empty()) {
        seed[follows_tube] = sent.contains("extensions") && !sent["extensions"].empty();
    }
    ordered_json resolved = sent;
    ordered_json configure = seed;
    if (sent.contains("nvram") && sent["nvram"].contains("configure")) {
        for (const auto& [key, value] : sent["nvram"]["configure"].items()) {
            configure[key] = value;
        }
    }
    ordered_json bytes = sent.contains("nvram") && sent["nvram"].contains("bytes") ? sent["nvram"]["bytes"]
                                                                                  : ordered_json::object();
    resolved["nvram"] = {{"configure", configure}, {"bytes", bytes}};
    return resolved;
}

// The caption drawn beside one of a numbers option's fields.
QString caption_of(ConfigurationFixture& f, QWidget* field) {
    for (QLabel* label : f.dialog->findChildren<QLabel*>()) {
        if (label->buddy() == field) {
            return label->text();
        }
    }
    return {};
}

void master(ConfigurationFixture& f) {
    f.schema_text = slot_marked(schema_text_of("master-128"), false);
    f.resolver = [](const ordered_json& sent) { return resolve_over(sent, master_seed(), {}); };
}

// The Master with its slot options marked, and a draft whose slots hold a
// ROM the server describes, a library ROM, the firmware's own and RAM.
void master_with_slots(ConfigurationFixture& f) {
    master(f);
    f.schema_text = slot_marked(schema_text_of("master-128"), true);
    f.roms[QStringLiteral("/roms/adfs.rom")] = RomDescription{true, QStringLiteral("ADFS"), QStringLiteral("2.03"), {}};
    f.roms[QStringLiteral("/roms/basic4.rom")] = RomDescription{true, QStringLiteral("BASIC"), QStringLiteral("4"), {}};
    f.roms[QStringLiteral("/roms/dfs.rom")] = RomDescription{true, QStringLiteral("DFS"), QStringLiteral("2.24"), {}};
    RomLibraryItem view;
    view.id = QStringLiteral("acorn-view-3.0");
    view.title = QStringLiteral("View 3.0");
    f.library = {view};
}

ordered_json master_slots() {
    return ordered_json::parse(R"([
        {"slot": 4, "type": "ram", "image_uri": null, "write_protected": false},
        {"slot": 5, "type": "ram", "image_uri": null, "write_protected": false},
        {"slot": 6, "type": "ram", "image_uri": null, "write_protected": false},
        {"slot": 7, "type": "ram", "image_uri": null, "write_protected": false},
        {"slot": 8, "type": "rom", "image_uri": "/roms/adfs.rom"},
        {"slot": 9, "type": "rom", "image_uri": "/roms/dfs.rom", "source": "mos"},
        {"slot": 10, "type": "rom", "image_uri": "acorn-view-3.0", "source": "mos"},
        {"slot": 12, "type": "rom", "image_uri": "/roms/basic4.rom", "source": "mos"}])");
}

ordered_json master_document_with_slots() {
    ordered_json d = document("master-128", master_seed());
    d["sideways_bank"]["slots"] = master_slots();
    return d;
}

QStringList items_of(QComboBox* combo) {
    QStringList items;
    for (int i = 0; i < combo->count(); ++i) {
        items << combo->itemText(i);
    }
    return items;
}

template <typename Widget>
Widget* named(ConfigurationFixture& f, const QString& name) {
    auto* found = f.dialog->findChild<Widget*>(name);
    REQUIRE(found);
    return found;
}

void enter(QLineEdit* field, const QString& text) {
    field->setText(text);
    Q_EMIT field->editingFinished();
}

}  // namespace

TEST_CASE("The Master has a Configuration section, and no Keyboard links", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    CHECK(f.section_names().contains(QStringLiteral("Configuration")));
    CHECK_FALSE(f.section_names().contains(QStringLiteral("Keyboard")));
    CHECK_FALSE(f.dialog->findChild<KeyboardSection*>());
    REQUIRE(f.dialog->findChild<NvramSection*>());
}

TEST_CASE("A model with links has no Configuration section", "[configuration][nvram]") {
    ConfigurationFixture f(ordered_json::parse(R"({"model": "model-b", "name": "B", "speed": 1.0,
        "storage": {"fdc_socket": {"id": "acorn-1770"}, "floppy_drives": []},
        "sideways_bank": {"slots": []}, "econet": null, "extensions": [],
        "startup": {"screen_mode": 7, "auto_boot": false}})"));
    CHECK_FALSE(f.dialog->findChild<NvramSection*>());
    CHECK(f.dialog->findChild<KeyboardSection*>());
}

TEST_CASE("Every option is a row in the schema's order, the station left to Econet", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    auto* section = f.section<NvramSection>();
    QStringList labels;
    for (QLabel* label : section->findChildren<QLabel*>()) {
        if (label->objectName().endsWith(QStringLiteral(".label"))) {
            labels << label->text();
        }
    }
    REQUIRE(labels.size() >= 6);
    CHECK(labels.mid(0, 4) == QStringList({QStringLiteral("Filing system ROM"), QStringLiteral("Language ROM"),
                                           QStringLiteral("Unplugged ROMs"), QStringLiteral("Screen mode")}));
    // The file and printer servers come last, as *STATUS lists them.
    CHECK(labels.mid(labels.size() - 2) == QStringList({QStringLiteral("File server"), QStringLiteral("Printer server")}));
    CHECK_FALSE(labels.contains(QStringLiteral("Econet station")));
    CHECK_FALSE(section->findChild<QWidget*>(QStringLiteral("nvram.station")));
    // A description is shown under its row.
    CHECK(named<QLabel>(f, QStringLiteral("nvram.mode.description"))->text().contains(QStringLiteral("shadow")));
}

TEST_CASE("The seed is shown, and the preset's draft says nothing of it", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    CHECK_FALSE(named<QCheckBox>(f, QStringLiteral("nvram.boot"))->isChecked());
    CHECK(named<QLineEdit>(f, QStringLiteral("nvram.mode"))->text() == QStringLiteral("7"));
    CHECK(named<QComboBox>(f, QStringLiteral("nvram.drive"))->currentText() == QStringLiteral("Floppy disc"));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));
    CHECK_FALSE(f.section_names().contains(QStringLiteral("Configuration \u2022")));
    // The seed was asked of the preset without its nvram.
    REQUIRE_FALSE(f.sent.empty());
    CHECK_FALSE(f.sent.front().contains("nvram"));
}

TEST_CASE("Only what differs from the seed is written, and set back it goes", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    named<QCheckBox>(f, QStringLiteral("nvram.boot"))->click();
    auto* drive = named<QComboBox>(f, QStringLiteral("nvram.drive"));
    Q_EMIT drive->activated(drive->findText(QStringLiteral("Hard disc")));
    CHECK(*f.dialog->draft().get("/nvram") ==
          ordered_json::parse(R"({"configure": {"boot": true, "drive": "hard"}})"));
    CHECK(f.section_names().contains(QStringLiteral("Configuration \u2022")));

    named<QCheckBox>(f, QStringLiteral("nvram.boot"))->click();
    Q_EMIT drive->activated(drive->findText(QStringLiteral("Floppy disc")));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));
}

TEST_CASE("A number outside its ranges goes back with a sentence naming them", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    auto* mode = named<QLineEdit>(f, QStringLiteral("nvram.mode"));
    auto* refusal = named<QLabel>(f, QStringLiteral("nvram.mode.refusal"));
    enter(mode, QStringLiteral("9"));
    CHECK(mode->text() == QStringLiteral("7"));
    CHECK_FALSE(refusal->isHidden());
    CHECK(refusal->text().contains(QStringLiteral("from 0 to 7, or from 128 to 135")));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));

    enter(mode, QStringLiteral("129"));
    CHECK(refusal->isHidden());
    CHECK(*f.dialog->draft().get("/nvram/configure/mode") == 129);

    // A blank entry goes back silently.
    enter(mode, QString());
    CHECK(mode->text() == QStringLiteral("129"));
    CHECK(refusal->isHidden());
}

TEST_CASE("An option's none box hides its field", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    auto* none = named<QCheckBox>(f, QStringLiteral("nvram.ignore.none"));
    auto* field = named<QLineEdit>(f, QStringLiteral("nvram.ignore"));
    CHECK(none->text() == QStringLiteral("None"));
    CHECK_FALSE(field->isHidden());
    none->click();
    CHECK(field->isHidden());
    CHECK(*f.dialog->draft().get("/nvram/configure/ignore") == "none");
    none->click();
    CHECK_FALSE(field->isHidden());
    CHECK(field->text() == QStringLiteral("10"));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));
}

TEST_CASE("A number with named values is a pop-up of them that writes the number", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    auto* baud = named<QComboBox>(f, QStringLiteral("nvram.baud"));
    CHECK(baud->currentText() == QStringLiteral("1200 baud"));
    CHECK(baud->count() == 8);
    Q_EMIT baud->activated(baud->findText(QStringLiteral("9600 baud")));
    CHECK(*f.dialog->draft().get("/nvram") == ordered_json::parse(R"({"configure": {"baud": 7}})"));
    CHECK(baud->currentText() == QStringLiteral("9600 baud"));
    Q_EMIT baud->activated(baud->findText(QStringLiteral("1200 baud")));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));

    auto* position = named<QComboBox>(f, QStringLiteral("nvram.tv_position"));
    Q_EMIT position->activated(position->findText(QStringLiteral("1 line down")));
    CHECK(*f.dialog->draft().get("/nvram/configure/tv_position") == -1);
    auto* interlace = named<QCheckBox>(f, QStringLiteral("nvram.tv_interlace"));
    CHECK_FALSE(interlace->isChecked());
    interlace->click();
    CHECK(*f.dialog->draft().get("/nvram/configure/tv_interlace") == true);
    // A number with no names keeps its field.
    CHECK(named<QLineEdit>(f, QStringLiteral("nvram.mode"))->text() == QStringLiteral("7"));
}

TEST_CASE("A preset's number the names do not cover is shown as the number", "[configuration][nvram]") {
    ordered_json configure = master_seed();
    configure["tv_position"] = -1;
    configure["data"] = 9;
    ConfigurationFixture f(document("master-128", configure), master);
    CHECK(named<QComboBox>(f, QStringLiteral("nvram.tv_position"))->currentText() ==
          QStringLiteral("1 line down"));
    auto* data = named<QComboBox>(f, QStringLiteral("nvram.data"));
    CHECK(data->currentText() == QStringLiteral("9"));
    CHECK(data->count() == 9);
    // Chosen from the names, the number goes from the list.
    Q_EMIT data->activated(data->findText(QStringLiteral("8 bits, no parity, 1 stop bit")));
    CHECK(*f.dialog->draft().get("/nvram/configure/data") == 5);
    CHECK(data->count() == 8);
}

TEST_CASE("A slot option is a pop-up of the sixteen slots by what the draft puts in each",
          "[configuration][nvram][slots]") {
    ConfigurationFixture f(master_document_with_slots(), master_with_slots);
    auto* file = named<QComboBox>(f, QStringLiteral("nvram.file"));
    REQUIRE(wait_until([&] { return file->itemText(8) == QStringLiteral("8: ADFS 2.03"); }));
    CHECK(items_of(file) == QStringList({
                                QStringLiteral("0: Cartridge"), QStringLiteral("1: Cartridge"),
                                QStringLiteral("2: Cartridge"), QStringLiteral("3: Cartridge"),
                                QStringLiteral("4: Sideways RAM"), QStringLiteral("5: Sideways RAM"),
                                QStringLiteral("6: Sideways RAM"), QStringLiteral("7: Sideways RAM"),
                                QStringLiteral("8: ADFS 2.03"), QStringLiteral("9: DFS 2.24"),
                                QStringLiteral("10: View 3.0"), QStringLiteral("11: Empty"),
                                QStringLiteral("12: BASIC 4"), QStringLiteral("13: Empty"),
                                QStringLiteral("14: Empty"), QStringLiteral("15: Empty"),
                            }));
    // The seed's slot is chosen, and the number is what is written.
    CHECK(file->currentIndex() == 13);
    Q_EMIT file->activated(9);
    CHECK(*f.dialog->draft().get("/nvram") == ordered_json::parse(R"({"configure": {"file": 9}})"));
    CHECK(file->currentText() == QStringLiteral("9: DFS 2.24"));
    // An empty slot may be chosen too: the firmware decides what it means.
    Q_EMIT file->activated(14);
    CHECK(*f.dialog->draft().get("/nvram/configure/file") == 14);

    auto* lang = named<QComboBox>(f, QStringLiteral("nvram.lang"));
    CHECK(lang->currentText() == QStringLiteral("12: BASIC 4"));
    CHECK(lang->count() == 16);
    // The banks' boxes carry the same labels.
    CHECK(named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank8"))->text() == QStringLiteral("8: ADFS 2.03"));
    CHECK(named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank0"))->text() == QStringLiteral("0: Cartridge"));
    CHECK(named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank11"))->text() == QStringLiteral("11: Empty"));
    // A number with no mark keeps its field.
    CHECK(named<QLineEdit>(f, QStringLiteral("nvram.mode"))->text() == QStringLiteral("7"));
}

TEST_CASE("Preloaded RAM and a cartridge's bank show what they hold", "[configuration][nvram][slots]") {
    ordered_json preset = master_document_with_slots();
    preset["sideways_bank"]["slots"].push_back(
        ordered_json::parse(R"({"slot": 0, "type": "rom", "image_uri": "/roms/dfs.rom"})"));
    preset["sideways_bank"]["slots"][1]["image_uri"] = "/roms/basic4.rom";  // slot 5's RAM, preloaded
    ConfigurationFixture f(preset, master_with_slots);
    auto* file = named<QComboBox>(f, QStringLiteral("nvram.file"));
    REQUIRE(wait_until([&] { return file->itemText(0) == QStringLiteral("0: DFS 2.24"); }));
    CHECK(file->itemText(1) == QStringLiteral("1: Cartridge"));
    CHECK(file->itemText(4) == QStringLiteral("4: Sideways RAM"));
    CHECK(file->itemText(5) == QStringLiteral("5: BASIC 4"));
    CHECK(named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank0"))->text() == QStringLiteral("0: DFS 2.24"));
}

TEST_CASE("The slots' labels follow the Memory section", "[configuration][nvram][slots]") {
    ConfigurationFixture f(master_document_with_slots(), master_with_slots);
    auto* file = named<QComboBox>(f, QStringLiteral("nvram.file"));
    auto* bank8 = named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank8"));
    REQUIRE(wait_until([&] { return file->itemText(8) == QStringLiteral("8: ADFS 2.03"); }));
    // IC27's kind set to Empty under Memory.
    QComboBox* kind = nullptr;
    for (QComboBox* combo : f.dialog->findChildren<QComboBox*>()) {
        if (!combo->objectName().startsWith(QStringLiteral("socketKind"))) {
            continue;
        }
        for (QLabel* label : combo->parentWidget()->findChildren<QLabel*>()) {
            if (label->text() == QStringLiteral("IC27")) {
                kind = combo;
            }
        }
    }
    REQUIRE(kind);
    Q_EMIT kind->activated(kind->findText(QStringLiteral("Empty")));
    CHECK(file->itemText(8) == QStringLiteral("8: Empty"));
    CHECK(bank8->text() == QStringLiteral("8: Empty"));
    CHECK(file->currentIndex() == 13);
}

TEST_CASE("The Integra-B's language slots are a pop-up each", "[configuration][nvram][slots]") {
    const ordered_json seed = ordered_json::parse(R"({"file": 15, "lang": 3, "tube": false, "mode": 7})");
    ordered_json preset = document("model-b-integra-b", seed);
    preset["sideways_bank"]["slots"] =
        ordered_json::parse(R"([{"slot": 3, "type": "rom", "image_uri": "/roms/basic2.rom"}])");
    ConfigurationFixture f(preset, [&](ConfigurationFixture& f) {
        f.schema_text = slot_marked(schema_text_of("model-b-integra-b"), true);
        f.resolver = [seed](const ordered_json& sent) { return resolve_over(sent, seed, "tube"); };
        f.roms[QStringLiteral("/roms/basic2.rom")] = RomDescription{true, QStringLiteral("BASIC"), QStringLiteral("2"), {}};
    });
    auto* alone = named<QComboBox>(f, QStringLiteral("nvram.lang.0"));
    auto* with_coprocessor = named<QComboBox>(f, QStringLiteral("nvram.lang.1"));
    REQUIRE(wait_until([&] { return alone->currentText() == QStringLiteral("3: BASIC 2"); }));
    CHECK(with_coprocessor->currentText() == QStringLiteral("3: BASIC 2"));
    CHECK(alone->itemText(4) == QStringLiteral("4: Empty"));
    CHECK(caption_of(f, alone) == QStringLiteral("Alone"));
    CHECK(caption_of(f, with_coprocessor) == QStringLiteral("With coprocessor"));
    Q_EMIT with_coprocessor->activated(4);
    CHECK(*f.dialog->draft().get("/nvram/configure/lang") == ordered_json::parse("[3, 4]"));
}

TEST_CASE("The file and printer servers are a network and a station each", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), master);
    auto* fs_network = named<QLineEdit>(f, QStringLiteral("nvram.fs.0"));
    auto* fs_station = named<QLineEdit>(f, QStringLiteral("nvram.fs.1"));
    CHECK(fs_network->text() == QStringLiteral("0"));
    CHECK(fs_station->text() == QStringLiteral("254"));
    CHECK(named<QLineEdit>(f, QStringLiteral("nvram.ps.0"))->text() == QStringLiteral("0"));
    CHECK(named<QLineEdit>(f, QStringLiteral("nvram.ps.1"))->text() == QStringLiteral("235"));
    // The visible caption starts with a capital; the sentences keep the name.
    CHECK(caption_of(f, fs_network) == QStringLiteral("Network"));
    CHECK(caption_of(f, fs_station) == QStringLiteral("Station"));

    enter(fs_network, QStringLiteral("1"));
    CHECK(*f.dialog->draft().get("/nvram") == ordered_json::parse(R"({"configure": {"fs": [1, 254]}})"));

    enter(fs_station, QStringLiteral("255"));
    CHECK(fs_station->text() == QStringLiteral("254"));
    const QString refusal = named<QLabel>(f, QStringLiteral("nvram.fs.refusal"))->text();
    CHECK(refusal.contains(QStringLiteral("File server (station)")));
    CHECK(refusal.contains(QStringLiteral("from 0 to 254")));

    enter(fs_network, QStringLiteral("0"));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));
}

TEST_CASE("Several numbers are a field each, and banks a box each", "[configuration][nvram]") {
    const ordered_json seed = ordered_json::parse(R"({"file": 15, "lang": 3, "tube": false, "mode": 7})");
    ConfigurationFixture f(document("model-b-integra-b", seed), [&](ConfigurationFixture& f) {
        f.schema_text = slot_marked(schema_text_of("model-b-integra-b"), false);
        f.resolver = [seed](const ordered_json& sent) { return resolve_over(sent, seed, "tube"); };
    });
    auto* alone = named<QLineEdit>(f, QStringLiteral("nvram.lang.0"));
    auto* with_coprocessor = named<QLineEdit>(f, QStringLiteral("nvram.lang.1"));
    CHECK(alone->text() == QStringLiteral("3"));
    CHECK(with_coprocessor->text() == QStringLiteral("3"));
    CHECK(caption_of(f, with_coprocessor) == QStringLiteral("With coprocessor"));
    enter(alone, QStringLiteral("12"));
    CHECK(*f.dialog->draft().get("/nvram/configure/lang") == ordered_json::parse("[12, 3]"));
    enter(with_coprocessor, QStringLiteral("16"));
    CHECK(named<QLabel>(f, QStringLiteral("nvram.lang.refusal"))->text().contains(QStringLiteral("(with coprocessor)")));

    // Two columns of eight: 0 to 7 down the left, 8 to 15 down the right.
    auto* grid = qobject_cast<QGridLayout*>(named<QWidget>(f, QStringLiteral("nvram.unplug"))->layout());
    REQUIRE(grid);
    for (int bank = 0; bank < 16; ++bank) {
        auto* box = named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank%1").arg(bank));
        CHECK_FALSE(box->isChecked());
        int grid_row = -1, grid_column = -1, row_span = 0, column_span = 0;
        grid->getItemPosition(grid->indexOf(box), &grid_row, &grid_column, &row_span, &column_span);
        CHECK(grid_row == bank % 8);
        CHECK(grid_column == bank / 8);
    }
    named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank3"))->click();
    named<QCheckBox>(f, QStringLiteral("nvram.unplug.bank1"))->click();
    CHECK(*f.dialog->draft().get("/nvram/configure/unplug") == ordered_json::parse("[1, 3]"));
}

TEST_CASE("A preset's own options and bytes are kept, and nothing of the seed", "[configuration][nvram]") {
    ordered_json configure = master_seed();
    configure["boot"] = true;
    ordered_json preset = document("master-128", configure);
    preset["nvram"]["bytes"] = {{"46", 255}};
    ConfigurationFixture f(preset, master);
    CHECK(*f.dialog->draft().get("/nvram") ==
          ordered_json::parse(R"({"configure": {"boot": true}, "bytes": {"46": 255}})"));
    CHECK(named<QCheckBox>(f, QStringLiteral("nvram.boot"))->isChecked());
    CHECK_FALSE(f.section_names().contains(QStringLiteral("Configuration \u2022")));
}

TEST_CASE("The seed is learnt again when a coprocessor is fitted, with nothing written",
          "[configuration][nvram]") {
    const ordered_json seed = ordered_json::parse(R"({"file": 15, "tube": false, "boot": false, "mode": 7})");
    ConfigurationFixture f(document("model-b-integra-b", seed), [&](ConfigurationFixture& f) {
        f.schema_text = schema_text_of("model-b-integra-b");
        f.resolver = [seed](const ordered_json& sent) { return resolve_over(sent, seed, "tube"); };
    });
    auto* tube = named<QCheckBox>(f, QStringLiteral("nvram.tube"));
    CHECK_FALSE(tube->isChecked());

    f.dialog->draft().set("/extensions", ordered_json::parse(
                                             R"([{"name": "acorn-65c02-coprocessor", "attaches_to": "tube"}])"));
    f.dialog->draft_edited();
    REQUIRE(wait_until([&] { return tube->isChecked(); }));
    CHECK_FALSE(f.dialog->draft().get("/nvram"));
    CHECK(f.dialog->nvram_configuration().seed()["tube"] == true);
}

TEST_CASE("An option the user set stays written when the seed comes round to it", "[configuration][nvram]") {
    const ordered_json seed = ordered_json::parse(R"({"file": 15, "tube": false, "boot": false, "mode": 7})");
    ConfigurationFixture f(document("model-b-integra-b", seed), [&](ConfigurationFixture& f) {
        f.schema_text = schema_text_of("model-b-integra-b");
        f.resolver = [seed](const ordered_json& sent) { return resolve_over(sent, seed, "tube"); };
    });
    named<QCheckBox>(f, QStringLiteral("nvram.tube"))->click();
    CHECK(*f.dialog->draft().get("/nvram") == ordered_json::parse(R"({"configure": {"tube": true}})"));

    f.dialog->draft().set("/extensions", ordered_json::parse(
                                             R"([{"name": "acorn-65c02-coprocessor", "attaches_to": "tube"}])"));
    f.dialog->draft_edited();
    REQUIRE(wait_until([&] { return f.dialog->nvram_configuration().seed()["tube"] == true; }));
    CHECK(*f.dialog->draft().get("/nvram") == ordered_json::parse(R"({"configure": {"tube": true}})"));

    // And it still holds with the coprocessor taken out again.
    f.dialog->draft().set("/extensions", ordered_json::array());
    f.dialog->draft_edited();
    REQUIRE(wait_until([&] { return f.dialog->nvram_configuration().seed()["tube"] == false; }));
    CHECK(named<QCheckBox>(f, QStringLiteral("nvram.tube"))->isChecked());
    CHECK(*f.dialog->draft().get("/nvram") == ordered_json::parse(R"({"configure": {"tube": true}})"));
}

TEST_CASE("An option of a kind this version does not know says so", "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", ordered_json::object()), [](ConfigurationFixture& f) {
        f.schema_text = R"({"sections": [{"type": "speed"}, {"type": "nvram", "label": "Configuration",
            "options": [{"key": "colour", "label": "Palette", "kind": "palette", "default": 3}]}]})";
        f.resolver = [](const ordered_json& sent) { return resolve_over(sent, {{"colour", 3}}, {}); };
    });
    CHECK(named<QLabel>(f, QStringLiteral("nvram.colour.label"))->text() == QStringLiteral("Palette"));
    CHECK(named<QLabel>(f, QStringLiteral("nvram.colour"))->text() ==
          QStringLiteral("This version of Beebium cannot edit this option."));
}

TEST_CASE("The server's sentences are shown under their row, the rest in the section",
          "[configuration][nvram]") {
    ConfigurationFixture f(document("master-128", master_seed()), [](ConfigurationFixture& f) {
        master(f);
        f.diagnostics = ordered_json::parse(R"([
            {"severity": "warning", "path": "/nvram/configure/mode", "location": "", "message": "Mode words."},
            {"severity": "warning", "path": "/nvram/bytes/10", "location": "", "message": "Byte 10 overlaps mode."}])");
    });
    auto* mode = named<QLabel>(f, QStringLiteral("nvram.mode.diagnostic"));
    CHECK_FALSE(mode->isHidden());
    CHECK(mode->text() == QStringLiteral("Mode words."));
    auto* section = named<QLabel>(f, QStringLiteral("nvramDiagnostic"));
    CHECK(section->text() == QStringLiteral("Byte 10 overlaps mode."));
}
