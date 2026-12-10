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

// The library ROM pickers against a real server (client specification
// 5.10): the listing is the server's for the draft, a set chosen from a
// slot's menu is fitted by the server into that bank and the one below,
// and a MOS chosen from the library is carried by its id. Only the CLI
// runs, as before a launch; it runs when BEEBIUM_LIBRARY_INTEGRATION is
// set, as the other library checks do.

#include "app/configuration/MemorySection.hpp"

#include "ConfigurationFixture.hpp"
#include "RealServer.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>

#include <memory>
#include <optional>

using namespace beebium::linux_client;
using namespace beebium::linux_client::testing;
using nlohmann::ordered_json;

namespace {

const QString LOGO_ID = QStringLiteral("acornsoft-logo_1_0e");
const QString LOGO_TITLE = QStringLiteral("Logo 1.0e");

QString beside_server(const char* name) {
    const QString model_b = RealServer::executable_filepath();
    if (model_b.isEmpty()) {
        return {};
    }
    const QString filepath = QFileInfo(model_b).absoluteDir().filePath(QString::fromLatin1(name));
    const QFileInfo info(filepath);
    return info.isFile() && info.isExecutable() ? filepath : QString();
}

std::optional<ordered_json> run_json(const QString& executable_filepath, const QStringList& arguments) {
    QProcess process;
    process.start(executable_filepath, arguments);
    if (!process.waitForFinished(30000) || process.exitCode() != 0) {
        return std::nullopt;
    }
    const auto answer = ordered_json::parse(process.readAllStandardOutput().toStdString(), nullptr, false);
    if (answer.is_discarded()) {
        return std::nullopt;
    }
    // In place: a json converts to an optional two ways, which GCC 15 refuses.
    return std::optional<ordered_json>(std::in_place, answer);
}

// The dialog over a preset as the server resolves it, judged, described
// and listed by that server.
std::unique_ptr<ConfigurationFixture> configure(const QString& executable_filepath, const QString& preset) {
    const auto resolved =
        run_json(executable_filepath, {QStringLiteral("resolve-preset"), preset, QStringLiteral("--json")});
    REQUIRE(resolved);
    const auto schema = run_json(executable_filepath, {QStringLiteral("describe-preset-schema")});
    REQUIRE(schema);
    return std::make_unique<ConfigurationFixture>((*resolved)["preset"], [&](ConfigurationFixture& f) {
        f.schema_text = schema->dump();
        f.resolving_filepath = executable_filepath;
        f.listing_filepath = executable_filepath;
    });
}

QAction* find_action(QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

bool gated() {
    return QProcessEnvironment::systemEnvironment().value(QStringLiteral("BEEBIUM_LIBRARY_INTEGRATION")).isEmpty();
}

}  // namespace

TEST_CASE("A real server's ROM set chosen from a B+ slot's Library fills that bank and the one below",
          "[configuration][memory][library][real-server]") {
    if (gated()) {
        SKIP("Set BEEBIUM_LIBRARY_INTEGRATION to run the library against a real server.");
    }
    const QString executable_filepath = beside_server("beebium-model-b-plus");
    if (executable_filepath.isEmpty()) {
        SKIP("No beebium-model-b-plus beside BEEBIUM_TEST_SERVER_FILEPATH to run.");
    }
    auto f = configure(executable_filepath, QStringLiteral("model-b-plus"));
    auto* memory = f->section<MemorySection>();
    REQUIRE(wait_until([&] { return !f->dialog->rom_library().empty(); }, std::chrono::seconds(30)));
    const RomLibraryItem* logo = find_rom(f->dialog->rom_library(), LOGO_ID);
    REQUIRE(logo);
    CHECK(logo->socket == QStringLiteral("sideways"));
    CHECK(logo->parts == 2);
    CHECK(logo->usable);

    // Bank 9, whose neighbour 8 is empty on this preset; bank 2, with no
    // bank below it, is offered the set too, its part 2 going above.
    const int top = memory->row_at_slot(9);
    const int below = memory->row_at_slot(8);
    REQUIRE(top >= 0);
    REQUIRE(below >= 0);
    REQUIRE(memory->row_title(below)->text() == QStringLiteral("Empty"));
    {
        std::unique_ptr<QMenu> lowest(memory->row_menu(memory->row_at_slot(2)));
        QAction* library = find_action(lowest.get(), QStringLiteral("Library"));
        REQUIRE(library);
        CHECK(find_action(library->menu(), LOGO_TITLE));
    }
    {
        std::unique_ptr<QMenu> menu(memory->row_menu(top));
        QAction* library = find_action(menu.get(), QStringLiteral("Library"));
        REQUIRE(library);
        // Only sideways ROMs: no MOS among them.
        for (QAction* item : library->menu()->actions()) {
            const RomLibraryItem* offered = nullptr;
            for (const auto& rom : f->dialog->rom_library()) {
                offered = rom.title == item->text() ? &rom : offered;
            }
            REQUIRE(offered);
            CHECK(offered->socket == QStringLiteral("sideways"));
            CHECK(offered->usable);
        }
        QAction* chosen = find_action(library->menu(), LOGO_TITLE);
        REQUIRE(chosen);
        chosen->trigger();
    }
    CHECK(memory->row_title(top)->text() == LOGO_TITLE);
    CHECK(memory->row_title(below)->text() == LOGO_TITLE + QStringLiteral(" part 2"));
    REQUIRE(wait_until([&] { return f->dialog->create_button()->isEnabled(); }, std::chrono::seconds(30)));
    CHECK(f->dialog->diagnostics().empty());

    // Listed again for the draft: the set is now fitted.
    REQUIRE(wait_until(
        [&] {
            const RomLibraryItem* now = find_rom(f->dialog->rom_library(), LOGO_ID);
            return now && !now->usable;
        },
        std::chrono::seconds(30)));
    CHECK(find_rom(f->dialog->rom_library(), LOGO_ID)->reason == QStringLiteral("Already fitted."));

    // Each bank names its part, and the server fits them there.
    const QString draft_filepath = f->directory.filePath(QStringLiteral("draft.json"));
    {
        QFile file(draft_filepath);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(QByteArray::fromStdString(f->dialog->draft().serialise()));
    }
    const auto fitted =
        run_json(executable_filepath, {QStringLiteral("resolve-preset"), draft_filepath, QStringLiteral("--json")});
    REQUIRE(fitted);
    std::map<int, std::string> banks;
    for (const auto& entry : (*fitted)["preset"]["sideways_bank"]["slots"]) {
        if (entry["image_uri"].is_string()) {
            banks[entry["slot"].get<int>()] = entry["image_uri"].get<std::string>();
        }
    }
    CHECK(QString::fromStdString(banks[9]).endsWith(LOGO_ID + QStringLiteral(".1.rom")));
    CHECK(QString::fromStdString(banks[8]).endsWith(LOGO_ID + QStringLiteral(".2.rom")));
}

TEST_CASE("A real Master 128's MOS chosen from the library is carried by its id and titled by the server",
          "[configuration][memory][mos][library][real-server]") {
    if (gated()) {
        SKIP("Set BEEBIUM_LIBRARY_INTEGRATION to run the library against a real server.");
    }
    const QString executable_filepath = beside_server("beebium-master-128");
    if (executable_filepath.isEmpty()) {
        SKIP("No beebium-master-128 beside BEEBIUM_TEST_SERVER_FILEPATH to run.");
    }
    auto f = configure(executable_filepath, QStringLiteral("master-128"));
    auto* memory = f->section<MemorySection>();
    REQUIRE(wait_until([&] { return !f->dialog->rom_library().empty(); }, std::chrono::seconds(30)));
    std::unique_ptr<QMenu> mos(memory->mos_menu());
    QAction* library = find_action(mos.get(), QStringLiteral("Library"));
    REQUIRE(library);
    QMenu* menu = library->menu();
    QStringList titles;
    for (QAction* action : menu->actions()) {
        if (action->isSeparator() || !action->isEnabled() || action->text().endsWith(QStringLiteral("..."))) {
            continue;  // the withheld count, not a ROM
        }
        titles << action->text();
        const RomLibraryItem* offered = nullptr;
        for (const auto& rom : f->dialog->rom_library()) {
            offered = rom.title == action->text() ? &rom : offered;
        }
        REQUIRE(offered);
        CHECK(offered->socket == QStringLiteral("mos"));
    }
    REQUIRE(titles.contains(QStringLiteral("Acorn MOS 3.50")));
    find_action(menu, QStringLiteral("Acorn MOS 3.50"))->trigger();
    CHECK(f->dialog->draft().get("/mos_image_uri") == ordered_json("acorn-mos_3_50"));
    CHECK(memory->mos_title()->text() == QStringLiteral("Acorn MOS 3.50"));
    REQUIRE(wait_until([&] { return f->dialog->create_button()->isEnabled(); }, std::chrono::seconds(30)));
    CHECK(f->dialog->diagnostics().empty());
    // The fitted MOS is not offered; Use Default puts it back.
    CHECK_FALSE(titles.contains(QStringLiteral("Acorn MOS 3.20")));
    std::unique_ptr<QMenu> again(memory->mos_menu());
    find_action(again.get(), QStringLiteral("Use Default"))->trigger();
    CHECK_FALSE(f->dialog->draft().changed("/mos_image_uri"));
}
