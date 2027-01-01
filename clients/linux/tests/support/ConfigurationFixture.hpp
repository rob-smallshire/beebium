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

#ifndef BEEBIUM_LINUX_TESTS_CONFIGURATION_FIXTURE_HPP
#define BEEBIUM_LINUX_TESTS_CONFIGURATION_FIXTURE_HPP

#include "app/ClientSettings.hpp"
#include "app/NewMachineDialog.hpp"

#include "WaitUntil.hpp"

#include <QFile>
#include <QFileInfo>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

namespace beebium::linux_client::testing {

// The model-b schema recorded from a 0.16.1 server.
inline std::string model_b_schema_text() {
    std::ifstream file(std::filesystem::path(BEEBIUM_LINUX_FIXTURES_DIRPATH) /
                       "describe-preset-schema-model-b.json");
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// A New Machine dialog on one preset whose resolved document is given,
// the server scripted: each resolution answers with the given diagnostics.
struct ConfigurationFixture {
    QTemporaryDir directory;
    ClientSettings settings{directory.filePath(QStringLiteral("Beebium.conf"))};
    nlohmann::ordered_json resolved;
    std::string schema_text = model_b_schema_text();
    nlohmann::ordered_json diagnostics = nlohmann::ordered_json::array();
    int resolutions = 0;
    std::optional<QString> answer;  // the next Browse's path
    std::optional<FormBrowse> browsed;  // what the last Browse asked for
    // list-blank-hard-discs' answer, and how often it was asked.
    std::vector<BlankHardDisc> blank_hard_discs;
    int blank_listings = 0;
    // create-hard-disc's requests, and its answer to each: by default it
    // makes the disc, the destination gaining .dat if it has no extension.
    struct HardDiscCreation {
        QString label;
        QString destination;
        bool overwrite = false;
    };
    std::vector<HardDiscCreation> creations;
    std::function<CliResult(const HardDiscCreation&)> creator;
    std::map<QString, RomDescription> roms;  // describe-rom's answers, by name or path
    QStringList described;                   // what describe-rom was asked
    std::optional<std::string> pick;         // the attachment chooser's answer
    std::optional<AttachmentChoice> asked;   // what it was last asked
    // list-library rom's answer, and each draft it was asked for.
    std::vector<RomLibraryItem> library;
    std::vector<nlohmann::ordered_json> listed;
    // When set, list-library rom's answer for the draft asked about.
    std::function<std::vector<RomLibraryItem>(const nlohmann::ordered_json& draft)> librarian;
    // A real server to judge the draft's edits; the preset's own
    // resolution stays the one given.
    QString resolving_filepath;
    // When set, the resolution of each draft the dialog sends, as a fake
    // server makes it from the draft; the preset's own stays the one given.
    std::function<nlohmann::ordered_json(const nlohmann::ordered_json& sent)> resolver;
    std::vector<nlohmann::ordered_json> sent;  // each draft the resolver was given
    // A real server to list the ROM library for the draft.
    QString listing_filepath;
    CoreCli cli;
    std::unique_ptr<NewMachineDialog> dialog;

    // Before: the server's answers are set before the dialog first asks,
    // since it asks once per model and per image.
    explicit ConfigurationFixture(nlohmann::ordered_json document,
                                  const std::function<void(ConfigurationFixture&)>& before = {})
        : resolved(std::move(document)) {
        if (before) {
            before(*this);
        }
        NewMachineHost host;
        host.list_presets = [](NewMachineHost::Presets done) {
            PresetListing preset;
            preset.id = QStringLiteral("test");
            preset.name = QStringLiteral("Test");
            preset.source = QStringLiteral("system");
            preset.model = QStringLiteral("model-b");
            done({preset}, {});
        };
        host.executable = [](const QString&) { return QStringLiteral("beebium-model-b"); };
        host.describe_schema = [this](const QString&, NewMachineHost::Schema done) {
            done(PresetSchema::parse(schema_text));
        };
        host.describe_rom = [this](const QString&, const QString& rom,
                                   NewMachineHost::RomDescribed done) {
            described << rom;
            const auto found = roms.find(rom);
            done(found == roms.end() ? std::nullopt : std::optional<RomDescription>(found->second));
        };
        host.list_rom_library = [this](const QString&, const QByteArray& draft,
                                       NewMachineHost::RomLibrary done) {
            listed.push_back(nlohmann::ordered_json::parse(draft.toStdString()));
            if (librarian) {
                done(librarian(listed.back()));
                return;
            }
            if (listing_filepath.isEmpty()) {
                done(library);
                return;
            }
            // The real server's listing, as the application asks for it.
            const QString draft_filepath =
                directory.filePath(QStringLiteral("listed-%1.json").arg(listed.size()));
            QFile file(draft_filepath);
            if (!file.open(QIODevice::WriteOnly)) {
                done({});
                return;
            }
            file.write(draft);
            file.close();
            cli.run(listing_filepath, rom_library_arguments(draft_filepath, {}),
                    [done = std::move(done)](const CliResult& result) {
                        done(result.ok() ? parse_rom_library(result.standard_output)
                                         : std::vector<RomLibraryItem>{});
                    });
        };
        host.resolve_runner = [this](const QString&, const QStringList& arguments, CoreCli::Done done) {
            ++resolutions;
            if (!resolving_filepath.isEmpty() && !arguments.contains(QStringLiteral("test"))) {
                cli.run(resolving_filepath, arguments, std::move(done));
                return;
            }
            if (resolver && arguments.size() > 1 && arguments[1] != QStringLiteral("test")) {
                QFile draft(arguments[1]);
                REQUIRE(draft.open(QIODevice::ReadOnly));
                sent.push_back(nlohmann::ordered_json::parse(draft.readAll().toStdString()));
                const nlohmann::ordered_json answer{{"preset", resolver(sent.back())},
                                                    {"diagnostics", diagnostics}};
                done(CliResult{true, 0, QByteArray::fromStdString(answer.dump()), {}});
                return;
            }
            const nlohmann::ordered_json answer{{"preset", resolved}, {"diagnostics", diagnostics}};
            done(CliResult{true, 0, QByteArray::fromStdString(answer.dump()), {}});
        };
        host.list_blank_hard_discs = [this](NewMachineHost::BlankHardDiscs done) {
            ++blank_listings;
            done(blank_hard_discs);
        };
        host.create_hard_disc = [this](const QString& label, const QString& destination, bool overwrite,
                                       CoreCli::Done done) {
            creations.push_back({label, destination, overwrite});
            if (creator) {
                done(creator(creations.back()));
                return;
            }
            const QString created =
                QFileInfo(destination).suffix().isEmpty() ? destination + QStringLiteral(".dat") : destination;
            done(CliResult{true, 0, (created + QStringLiteral("\n")).toUtf8(), {}});
        };
        dialog = std::make_unique<NewMachineDialog>(host, &settings);
        dialog->set_chooser([this](const FormBrowse& browse) {
            browsed = browse;
            return answer;
        });
        dialog->set_picker([this](const AttachmentChoice& choice) {
            asked = choice;
            return pick;
        });
        REQUIRE(wait_until([&] { return dialog->create_button()->isEnabled(); }));
    }

    template <typename Section>
    Section* section() {
        Section* found = dialog->findChild<Section*>();
        REQUIRE(found);
        return found;
    }
    QStringList section_names() const {
        QStringList names;
        for (int i = 0; i < dialog->section_list()->count(); ++i) {
            names << dialog->section_list()->item(i)->text();
        }
        return names;
    }
    // An edit has been judged again.
    void settle() {
        REQUIRE(wait_until([&] { return dialog->create_button()->isEnabled() ||
                                        !dialog->diagnostics().empty(); }));
    }
};

}  // namespace beebium::linux_client::testing

#endif  // BEEBIUM_LINUX_TESTS_CONFIGURATION_FIXTURE_HPP
