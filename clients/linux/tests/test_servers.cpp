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

// Finding, querying and launching servers (client specification 5.1, 5.3,
// 5.5), against stand-in server executables.

#include "servers/CoreCli.hpp"
#include "servers/ServerLauncher.hpp"
#include "servers/ServerLocator.hpp"
#include "servers/ServerVersion.hpp"

#include "FakeBeebiumServer.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <set>

using namespace beebium::linux_client;
using beebium::linux_client::testing::wait_until;
using namespace std::chrono_literals;

namespace {

// Write an executable shell script.
QString script(const QTemporaryDir& directory, const QString& name, const QByteArray& body) {
    const QString filepath = directory.filePath(name);
    QFile file(filepath);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("#!/bin/sh\n" + body);
    file.close();
    file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
    return filepath;
}

}  // namespace

TEST_CASE("Servers are found in settings, else on PATH, else in the default", "[servers]") {
    const std::set<QString> executables{QStringLiteral("/opt/beebium/bin/beebium-model-b"),
                                        QStringLiteral("/usr/bin/beebium-model-b"),
                                        QStringLiteral("/home/me/build/beebium-model-b")};
    const auto exists = [&](const QString& filepath) { return executables.count(filepath) != 0; };
    const QStringList path{QStringLiteral("/usr/local/bin"), QStringLiteral("/usr/bin")};
    const QStringList fallback{QStringLiteral("/opt/beebium/bin")};

    auto found = locate_servers({}, path, fallback, exists);
    REQUIRE(found);
    CHECK(found->servers_dirpath == "/usr/bin");
    CHECK(found->found_by == "PATH");
    CHECK(found->executable_filepath(QStringLiteral("model-b-plus")) ==
          "/usr/bin/beebium-model-b-plus");

    found = locate_servers(QStringLiteral("/home/me/build"), path, fallback, exists);
    REQUIRE(found);
    CHECK(found->found_by == "settings");

    found = locate_servers({}, {QStringLiteral("/usr/local/bin")}, fallback, exists);
    REQUIRE(found);
    CHECK(found->found_by == "default");
}

TEST_CASE("A configured directory without servers is reported, not passed over",
          "[servers]") {
    const auto exists = [](const QString& filepath) {
        return filepath == QStringLiteral("/usr/bin/beebium-model-b");
    };
    CHECK_FALSE(locate_servers(QStringLiteral("/nowhere"), {QStringLiteral("/usr/bin")}, {}, exists)
                    .has_value());
    CHECK_FALSE(locate_servers({}, {}, {}, exists).has_value());
}

TEST_CASE("The preset listing parses, built-in apart from the user's", "[servers][presets]") {
    const QByteArray jsonl =
        R"({"id":"model-b","name":"Model B","source":"system","model":"model-b","description":"32K Model B, no disc","release_date":"1981-12","filepath":"/p/model-b.beebium-preset","thumbnail":true})"
        "\n"
        R"({"id":"mine","name":"Mine","source":"user","model":"model-b-plus","description":"","filepath":"/u/mine.beebium-preset","thumbnail":false})"
        "\nnot json\n";
    const auto presets = parse_preset_listing(jsonl);
    REQUIRE(presets.size() == 2);
    CHECK(presets[0].id == "model-b");
    CHECK(presets[0].built_in());
    CHECK(presets[0].has_thumbnail);
    CHECK(presets[0].description == "32K Model B, no disc");
    CHECK_FALSE(presets[1].built_in());
    CHECK_FALSE(presets[1].has_thumbnail);
    CHECK(presets[1].model == "model-b-plus");
}

TEST_CASE("A listed preset is a base machine when its row says so, else not", "[servers][presets]") {
    const QByteArray jsonl =
        R"({"id":"model-b","name":"Model B","source":"system","model":"model-b","filepath":"/p/b","base":true})"
        "\n"
        R"({"id":"model-b-dfs","name":"Model B with DFS","source":"system","model":"model-b","filepath":"/p/d","base":false})"
        "\n"
        R"({"id":"old","name":"Old","source":"system","model":"model-b","filepath":"/p/o"})"
        "\n";
    const auto presets = parse_preset_listing(jsonl);
    REQUIRE(presets.size() == 3);
    CHECK(presets[0].base);
    CHECK_FALSE(presets[1].base);
    CHECK_FALSE(presets[2].base);
}

TEST_CASE("A listed preset's facets and keywords parse, a string facet as one value",
          "[servers][presets][search]") {
    const QByteArray jsonl =
        R"x({"id":"master-128-65c102-copro","name":"Master 128, internal 65C102 Copro (4 MHz)","source":"system","model":"master-128","description":"","filepath":"/p/m.beebium-preset","thumbnail":true,)x"
        R"("facets":{"model":"Master 128","coprocessor":"65C102","disc_controller":"1770","network":"None","storage":["Floppy","Cassette"],"peripherals":[]},)"
        R"("keywords":["BBC","6502"]})"
        "\n"
        R"({"id":"old","name":"Old","source":"user","model":"model-b","filepath":"/u/old.beebium-preset"})"
        "\n";
    const auto presets = parse_preset_listing(jsonl);
    REQUIRE(presets.size() == 2);
    REQUIRE(presets[0].facets.size() == 6);
    const auto facet = [&](const char* key) {
        for (const auto& [k, values] : presets[0].facets) {
            if (k == QLatin1String(key)) {
                return values;
            }
        }
        return QStringList{QStringLiteral("absent")};
    };
    CHECK(facet("coprocessor") == QStringList{QStringLiteral("65C102")});
    CHECK(facet("storage") == QStringList{QStringLiteral("Floppy"), QStringLiteral("Cassette")});
    CHECK(facet("peripherals").isEmpty());
    CHECK(presets[0].keywords == QStringList{QStringLiteral("BBC"), QStringLiteral("6502")});
    // A row without them indexes none.
    CHECK(presets[1].facets.empty());
    CHECK(presets[1].keywords.isEmpty());
}

TEST_CASE("A machine description parses, and a non-machine does not", "[servers][machines]") {
    const auto machine = parse_machine_description(
        R"({"machine_dirpath":"/m/Elite.beebium-machine","name":"Elite","uuid":"u-1","model":"model-b","created":"2026-11-01T10:00:00Z"})");
    REQUIRE(machine);
    CHECK(machine->name == "Elite");
    CHECK(machine->model == "model-b");
    CHECK(machine->model_name.isEmpty());  // a server from before #337 gives none
    CHECK_FALSE(machine->running());
    CHECK_FALSE(parse_machine_description(R"({"error":"not a machine"})").has_value());
}

TEST_CASE("A machine description carries its model's name when the server gives it",
          "[servers][machines]") {
    const auto machine = parse_machine_description(
        R"({"machine_dirpath":"/m/Elite.beebium-machine","name":"Elite","uuid":"u-1","model":"master-128","model_name":"BBC Master 128","created":"2026-11-01T10:00:00Z"})");
    REQUIRE(machine);
    CHECK(machine->model_name == "BBC Master 128");
}

TEST_CASE("A machine whose lock a server holds is running", "[servers][machines]") {
    const auto machine = parse_machine_description(
        R"({"machine_dirpath":"/m/Elite.beebium-machine","name":"Elite","uuid":"u-1","model":"model-b","created":"2026-11-01T10:00:00Z","locked_by_pid":4242})");
    REQUIRE(machine);
    CHECK(machine->running());
    CHECK(machine->locked_by_pid == 4242);

    const auto unnamed = parse_machine_description(
        R"({"machine_dirpath":"/m/Elite.beebium-machine","name":"Elite","uuid":"u-1","model":"model-b","created":"2026-11-01T10:00:00Z","locked_by_pid":null})");
    REQUIRE(unnamed);
    CHECK(unnamed->running());
    CHECK_FALSE(unnamed->locked_by_pid.has_value());
}

TEST_CASE("The disc formats are the server's, by kind", "[servers][discs]") {
    const auto formats = parse_disc_formats(
        R"json({"name":"SSD/DSD (DFS)","kind":"floppy","description":"x","extensions":[".ssd",".DSD"],"write_support":true})json"
        "\n"
        R"({"name":"HFE","kind":"floppy","extensions":[".hfe"]})"
        "\n"
        R"({"name":"Acorn SCSI","kind":"hard-disc","extensions":[".dat"]})"
        "\nnot json\n");
    REQUIRE(formats.size() == 3);
    CHECK(disc_extensions(formats, QStringLiteral("floppy")) ==
          QStringList{QStringLiteral("ssd"), QStringLiteral("dsd"), QStringLiteral("hfe")});
    CHECK(disc_extensions(formats, QStringLiteral("hard-disc")) == QStringList{QStringLiteral("dat")});
}

TEST_CASE("Which servers, and how they were chosen, are said in words", "[servers]") {
    CHECK(describe_servers({QStringLiteral("/usr/bin"), QStringLiteral("PATH")}) ==
          QStringLiteral("the servers in /usr/bin, found on PATH"));
    CHECK(describe_servers({QStringLiteral("/srv/beebium"), QStringLiteral("settings")}) ==
          QStringLiteral("the servers in /srv/beebium, from the Beebium setting"));
    CHECK(describe_servers({QStringLiteral("/opt/beebium/bin"), QStringLiteral("default")}) ==
          QStringLiteral("the servers in /opt/beebium/bin"));
}

TEST_CASE("Every launch logs the servers it will use, or that it found none", "[servers]") {
    CHECK(servers_log_line(ServerLocation{QStringLiteral("/usr/bin"), QStringLiteral("PATH")}) ==
          QStringLiteral("servers: the servers in /usr/bin, found on PATH"));
    CHECK(servers_log_line(std::nullopt).startsWith(QStringLiteral("servers: none found")));
}

TEST_CASE("Launch arguments block the machine until Run and report an ephemeral port",
          "[servers][launch]") {
    const auto preset = preset_launch_arguments(QStringLiteral("/p/x.beebium-preset"), 2,
                                                QStringLiteral("uuid-1"), {});
    CHECK(preset.contains(QStringLiteral("--wait=api")));
    CHECK(preset.join(' ').contains(QStringLiteral("--port 0")));
    CHECK(preset.join(' ').contains(QStringLiteral("--machine-ordinal 2")));
    CHECK(preset.join(' ').contains(QStringLiteral("--provenance-type linux-gui")));
    CHECK(preset.join(' ').contains(QStringLiteral("--provenance-uuid uuid-1")));
    CHECK_FALSE(preset.contains(QStringLiteral("--rom-dir")));

    const auto machine = machine_launch_arguments(QStringLiteral("/m/E.beebium-machine"),
                                                  QStringLiteral("uuid-2"),
                                                  QStringLiteral("/roms"));
    CHECK(machine.join(' ').contains(QStringLiteral("--machine /m/E.beebium-machine")));
    CHECK_FALSE(machine.contains(QStringLiteral("--machine-ordinal")));
    CHECK(machine.join(' ').contains(QStringLiteral("--rom-dir /roms")));
}

TEST_CASE("The listening port is read from the server's output", "[servers][launch]") {
    CHECK(parse_listening_port("Starting gRPC server...\nListening on port 41234\n") == 41234);
    CHECK_FALSE(parse_listening_port("Starting gRPC server...\n").has_value());
}

TEST_CASE("A subcommand's output, and its failure in the server's own words",
          "[servers][cli]") {
    QTemporaryDir directory;
    const QString ok = script(directory, QStringLiteral("ok"), "echo '{\"id\":\"a\",\"model\":\"m\"}'\n");
    const QString bad = script(directory, QStringLiteral("bad"), "echo 'no such preset' >&2\nexit 2\n");
    CoreCli cli;
    std::optional<CliResult> first;
    std::optional<CliResult> second;
    std::optional<CliResult> missing;
    cli.run(ok, {}, [&](const CliResult& r) { first = r; });
    cli.run(bad, {}, [&](const CliResult& r) { second = r; });
    cli.run(directory.filePath(QStringLiteral("absent")), {},
            [&](const CliResult& r) { missing = r; });
    REQUIRE(wait_until([&] { return first && second && missing; }));
    CHECK(first->ok());
    CHECK(parse_preset_listing(first->standard_output).size() == 1);
    CHECK_FALSE(second->ok());
    CHECK(second->exit_code == 2);
    CHECK(second->standard_error == "no such preset");
    CHECK_FALSE(missing->started);
}

TEST_CASE("A launched server reports its port and outlives its launcher", "[servers][launch]") {
    QTemporaryDir directory;
    const QString server = script(directory, QStringLiteral("beebium-model-b"),
                                  "echo 'Starting gRPC server...'\n"
                                  "echo 'Listening on port 45678'\n"
                                  "exec sleep 30\n");
    std::optional<LaunchResult> result;
    {
        ServerLauncher launcher(directory.filePath(QStringLiteral("logs")));
        launcher.launch(server, {}, QStringLiteral("uuid-3"),
                        [&](const LaunchResult& r) { result = r; });
        REQUIRE(wait_until([&] { return result.has_value(); }));
    }
    const auto* launched = std::get_if<LaunchedServer>(&*result);
    REQUIRE(launched != nullptr);
    CHECK(launched->port == 45678);
    CHECK(launched->provenance_uuid == "uuid-3");
    // Detached: still running with the launcher gone.
    CHECK(process_alive(launched->pid));
    terminate_process(launched->pid);
    CHECK(wait_until([&] { return !process_alive(launched->pid); }));
}

TEST_CASE("A server that fails to start reports what it said", "[servers][launch]") {
    QTemporaryDir directory;
    const QString server = script(directory, QStringLiteral("beebium-model-b"),
                                  "echo 'error: ROM not found: acorn-mos_1_20.rom' >&2\nexit 1\n");
    ServerLauncher launcher(directory.filePath(QStringLiteral("logs")));
    std::optional<LaunchResult> result;
    launcher.launch(server, {}, QStringLiteral("uuid-4"),
                    [&](const LaunchResult& r) { result = r; });
    REQUIRE(wait_until([&] { return result.has_value(); }));
    const auto* failure = std::get_if<LaunchFailure>(&*result);
    REQUIRE(failure != nullptr);
    CHECK(failure->server_message == "error: ROM not found: acorn-mos_1_20.rom");
    CHECK_FALSE(failure->timed_out);
}

TEST_CASE("A server that never listens is stopped after the timeout", "[servers][launch]") {
    QTemporaryDir directory;
    const QString server = script(directory, QStringLiteral("beebium-model-b"), "exec sleep 30\n");
    ServerLauncher launcher(directory.filePath(QStringLiteral("logs")));
    std::optional<LaunchResult> result;
    launcher.launch(server, {}, QStringLiteral("uuid-5"),
                    [&](const LaunchResult& r) { result = r; }, 500);
    REQUIRE(wait_until([&] { return result.has_value(); }));
    const auto* failure = std::get_if<LaunchFailure>(&*result);
    REQUIRE(failure != nullptr);
    CHECK(failure->timed_out);
}

TEST_CASE("Old server logs beyond the newest twenty are pruned", "[servers][logs]") {
    QTemporaryDir directory;
    const QDateTime now = QDateTime::currentDateTime();
    for (int i = 0; i < 25; ++i) {
        QFile log(directory.filePath(QStringLiteral("%1.log").arg(i)));
        REQUIRE(log.open(QIODevice::WriteOnly));
        log.close();
        // Logs 0..4 are recent; 5..24 are older, each a day further back.
        const QDateTime when = i < 5 ? now.addSecs(-i * 60) : now.addDays(-(i + 3));
        REQUIRE(log.open(QIODevice::Append));
        REQUIRE(log.setFileTime(when, QFileDevice::FileModificationTime));
        log.close();
    }
    // Newest twenty kept whatever their age; of the other five, those older
    // than a week go (all of them here).
    CHECK(prune_server_logs(directory.path(), now) == 5);
    CHECK(QDir(directory.path()).entryList({QStringLiteral("*.log")}, QDir::Files).size() == 20);
    CHECK(prune_server_logs(directory.path(), now) == 0);
}

TEST_CASE("Recent logs are kept even beyond twenty", "[servers][logs]") {
    QTemporaryDir directory;
    for (int i = 0; i < 25; ++i) {
        QFile log(directory.filePath(QStringLiteral("%1.log").arg(i)));
        REQUIRE(log.open(QIODevice::WriteOnly));
    }
    CHECK(prune_server_logs(directory.path(), QDateTime::currentDateTime()) == 0);
}

TEST_CASE("The ROM library's rows give each item's socket, parts and verdict", "[servers][roms][library]") {
    const auto items = parse_rom_library(
        R"({"id":"acornsoft-logo_1_0e","title":"Logo 1.0e","kind":"rom","usable":true,"reason":"","writable":false,"socket":"sideways","parts":2,"description":"Acornsoft Logo.","publisher":"Acornsoft","version":"1.0e"})"
        "\n"
        R"({"id":"acorn-mos_1_20","title":"Acorn MOS 1.20","kind":"rom","usable":false,"reason":"Already fitted.","socket":"mos"})"
        "\n"
        R"({"id":"iso-pascal_1_10","title":"ISO Pascal 1.10","kind":"rom","usable":true,"socket":"sideways","parts":["iso-pascal_1_10.1.rom","iso-pascal_1_10.2.rom"]})"
        "\n"
        R"({"id":"elite","title":"Elite","kind":"floppy-disc","usable":true})"
        "\n"
        "Error: not a row\n");
    REQUIRE(items.size() == 3);  // not the disc, not the noise
    CHECK(items[0].id == QStringLiteral("acornsoft-logo_1_0e"));
    CHECK(items[0].title == QStringLiteral("Logo 1.0e"));
    CHECK(items[0].socket == QStringLiteral("sideways"));
    CHECK(items[0].parts == 2);
    CHECK(items[0].is_set());
    CHECK(items[0].usable);
    CHECK(items[0].description == QStringLiteral("Acornsoft Logo."));
    CHECK(items[1].socket == QStringLiteral("mos"));
    CHECK(items[1].parts == 1);
    CHECK_FALSE(items[1].is_set());
    CHECK_FALSE(items[1].usable);
    CHECK(items[1].reason == QStringLiteral("Already fitted."));
    CHECK(items[2].parts == 2);  // the parts named, as the wire may give them
}

TEST_CASE("A ROM's row says whether hardware the draft could still gain would make it fit",
          "[servers][roms][library]") {
    const auto items = parse_rom_library(
        R"({"id":"acorn-hibasic_3","title":"Hi-BASIC 3","kind":"rom","usable":false,"reason":"Needs a 6502 second processor fitted.","could_fit":true,"socket":"sideways"})"
        "\n"
        R"({"id":"view_b3_0","title":"View B3.0","kind":"rom","usable":false,"reason":"Not offered on the BBC Model B.","could_fit":false,"socket":"sideways"})"
        "\n"
        R"({"id":"view_3_0","title":"View A3.0","kind":"rom","usable":true,"socket":"sideways"})");
    REQUIRE(items.size() == 3);
    CHECK(items[0].could_fit);
    CHECK_FALSE(items[1].could_fit);
    CHECK_FALSE(items[2].could_fit);  // absent, as from an older server
}

TEST_CASE("A ROM picker withholds, by title, the items for its socket that other hardware would make fit",
          "[servers][roms][library]") {
    const auto item = [](const char* id, const char* title, const char* socket, bool usable, bool could_fit) {
        RomLibraryItem i;
        i.id = QString::fromLatin1(id);
        i.title = QString::fromLatin1(title);
        i.socket = QString::fromLatin1(socket);
        i.usable = usable;
        i.could_fit = could_fit;
        i.reason = could_fit ? QStringLiteral("Needs it fitted.") : QString();
        return i;
    };
    const std::vector<RomLibraryItem> items{
        item("ample", "Hybrid AMPLE 1.00", "sideways", false, true),
        item("view_b3_0", "View B3.0", "sideways", false, false),  // never on this model
        item("acorn-hibasic_3", "Hi-BASIC 3", "sideways", false, true),
        item("view_3_0", "View A3.0", "sideways", true, false),
        item("odd-mos", "Odd MOS", "mos", false, true),
        item("contrary", "Contrary", "sideways", true, true),  // usable wins
    };
    QStringList sideways;
    for (const RomLibraryItem& i : withheld_roms(items, QStringLiteral("sideways"))) {
        sideways << i.id;
    }
    CHECK(sideways == QStringList({QStringLiteral("acorn-hibasic_3"), QStringLiteral("ample")}));
    REQUIRE(withheld_roms(items, QStringLiteral("mos")).size() == 1);
    CHECK(withheld_roms(items, QStringLiteral("cartridge")).empty());
}

TEST_CASE("The ROM library is listed for a draft as its preset, from the ROM directory set",
          "[servers][roms][library]") {
    CHECK(rom_library_arguments(QStringLiteral("/tmp/draft.json"), {}) ==
          QStringList({QStringLiteral("--format"), QStringLiteral("jsonl"), QStringLiteral("list-library"),
                       QStringLiteral("rom"), QStringLiteral("--preset"), QStringLiteral("/tmp/draft.json")}));
    CHECK(rom_library_arguments(QStringLiteral("/tmp/draft.json"), QStringLiteral("/home/me/roms"))
              .mid(6) == QStringList({QStringLiteral("--rom-dir"), QStringLiteral("/home/me/roms")}));
}

TEST_CASE("A ROM picker offers the usable items for its socket by title, and nothing without a socket",
          "[servers][roms][library]") {
    std::vector<RomLibraryItem> items(5);
    items[0] = {QStringLiteral("view_3_0"), QStringLiteral("View A3.0"), {}, QStringLiteral("sideways"), 1, true, {}};
    items[1] = {QStringLiteral("acornsoft-logo_1_0e"), QStringLiteral("Logo 1.0e"), {}, QStringLiteral("sideways"), 2, true, {}};
    items[2] = {QStringLiteral("acorn-dfs_2_26"), QStringLiteral("Acorn DFS 2.26"), {}, QStringLiteral("sideways"), 1, false,
                QStringLiteral("Already fitted.")};
    items[3] = {QStringLiteral("acorn-mos_2_0"), QStringLiteral("Acorn MOS 2.00"), {}, QStringLiteral("mos"), 1, true, {}};
    items[4] = {QStringLiteral("mystery"), QStringLiteral("Mystery"), {}, {}, 1, true, {}};
    const auto sideways = offered_roms(items, QStringLiteral("sideways"));
    REQUIRE(sideways.size() == 2);
    CHECK(sideways[0].title == QStringLiteral("Logo 1.0e"));
    CHECK(sideways[1].title == QStringLiteral("View A3.0"));
    const auto mos = offered_roms(items, QStringLiteral("mos"));
    REQUIRE(mos.size() == 1);
    CHECK(mos[0].id == QStringLiteral("acorn-mos_2_0"));
    CHECK(find_rom(items, QStringLiteral("acorn-dfs_2_26"))->title == QStringLiteral("Acorn DFS 2.26"));
    CHECK(find_rom(items, QStringLiteral("gone")) == nullptr);
}

TEST_CASE("A ROM's row says whether it is the machine's own or built in", "[servers][roms][library]") {
    const auto items = parse_rom_library(
        R"({"id":"house-mos","title":"House MOS","kind":"rom","usable":true,"socket":"mos","origin":"preset"})"
        "\n"
        R"({"id":"acorn-mos_1_20","title":"Acorn MOS 1.20","kind":"rom","usable":true,"socket":"mos","origin":"builtin"})"
        "\n"
        R"({"id":"acorn-mos_2_0","title":"Acorn MOS 2.00","kind":"rom","usable":true,"socket":"mos"})");
    REQUIRE(items.size() == 3);
    CHECK(items[0].from_preset);
    CHECK_FALSE(items[1].from_preset);
    CHECK_FALSE(items[2].from_preset);
}

TEST_CASE("A ROM picker offers the machine's own ROMs first, then the built-in ones, each by title",
          "[servers][roms][library]") {
    std::vector<RomLibraryItem> items(4);
    items[0] = {QStringLiteral("view_3_0"), QStringLiteral("View A3.0"), {}, QStringLiteral("sideways"), 1, true, {}};
    items[1] = {QStringLiteral("zeta"), QStringLiteral("Zeta"), {}, QStringLiteral("sideways"), 1, true, {}, true};
    items[2] = {QStringLiteral("acorn-dfs_2_26"), QStringLiteral("Acorn DFS 2.26"), {}, QStringLiteral("sideways"), 1, true, {}};
    items[3] = {QStringLiteral("house"), QStringLiteral("House ROM"), {}, QStringLiteral("sideways"), 1, true, {}, true};
    QStringList order;
    for (const RomLibraryItem& item : offered_roms(items, QStringLiteral("sideways"))) {
        order << item.id;
    }
    CHECK(order == QStringList({QStringLiteral("house"), QStringLiteral("zeta"), QStringLiteral("acorn-dfs_2_26"),
                                QStringLiteral("view_3_0")}));
}

TEST_CASE("A ROM's description gives its title and roles as shown", "[servers][roms]") {
    const auto dfs = parse_rom_description(
        R"({"recognised":true,"title":"DFS","version":"2.26","copyright":"(C)1985 Acorn","kinds":["service"]})");
    REQUIRE(dfs);
    CHECK(dfs->display_title() == "DFS 2.26");
    CHECK(dfs->display_kinds() == QStringList{QStringLiteral("service")});
    const auto basic = parse_rom_description(R"({"recognised":true,"title":"BASIC","version":"","kinds":["language","romfs"]})");
    REQUIRE(basic);
    CHECK(basic->display_title() == "BASIC");
    CHECK(basic->display_kinds() == QStringList({QStringLiteral("language"), QStringLiteral("ROMFS")}));
    const auto unknown = parse_rom_description(R"({"recognised":false,"title":"","version":""})");
    REQUIRE(unknown);
    CHECK(unknown->display_title().isEmpty());
    CHECK_FALSE(parse_rom_description("Error: no such ROM").has_value());
}

TEST_CASE("The blank hard disc templates are read from the server's listing, in its order",
          "[servers][hard-discs]") {
    const auto blanks = parse_blank_hard_discs(
        "{\"label\":\"Acorn ADFS 10 MB\",\"size_bytes\":10002432}\n"
        "not a row\n"
        "{\"label\":\"Acorn ADFS 20 MB\",\"size_bytes\":20004864}\n");
    REQUIRE(blanks.size() == 2);
    CHECK(blanks[0].label == QStringLiteral("Acorn ADFS 10 MB"));
    CHECK(blanks[0].size_bytes == 10002432);
    CHECK(blanks[1].label == QStringLiteral("Acorn ADFS 20 MB"));
    CHECK(blank_hard_discs_arguments() ==
          QStringList({QStringLiteral("--format"), QStringLiteral("jsonl"), QStringLiteral("list-blank-hard-discs")}));
}

TEST_CASE("A blank hard disc is created at a destination, replacing one only when asked",
          "[servers][hard-discs]") {
    CHECK(create_hard_disc_arguments(QStringLiteral("Acorn ADFS 20 MB"), QStringLiteral("/home/me/work.dat"), false) ==
          QStringList({QStringLiteral("create-hard-disc"), QStringLiteral("Acorn ADFS 20 MB"),
                       QStringLiteral("/home/me/work.dat")}));
    CHECK(create_hard_disc_arguments(QStringLiteral("Acorn ADFS 20 MB"), QStringLiteral("/home/me/work.dat"), true)
              .endsWith(QStringLiteral("--overwrite")));
}

TEST_CASE("A hard disc that could not be created is told in a sentence, then the server's words",
          "[servers][hard-discs]") {
    const auto failure = [](int exit_code, const char* error) {
        return created_disc_failure(CliResult{true, exit_code, {}, QString::fromLatin1(error)});
    };
    CHECK(failure(73, "Error: destination already exists: /home/me/work.dsc\n") ==
          QStringList({QStringLiteral("A file already exists there."),
                       QStringLiteral("destination already exists: /home/me/work.dsc")}));
    CHECK(failure(66, "Error: no blank hard disc named 'Nope'")[0] ==
          QStringLiteral("That blank hard disc template is not available."));
    CHECK(failure(64, "Error: destination must end in .dat: /home/me/work.img")[0] ==
          QStringLiteral("That name has the wrong file extension for a hard disc."));
    CHECK(failure(74, "Error: could not write")[0] == QStringLiteral("The hard disc could not be written."));
    CHECK(failure(1, "") == QStringList({QStringLiteral("The hard disc could not be created.")}));
    CHECK(created_disc_failure(CliResult{}) ==
          QStringList({QStringLiteral("The hard disc could not be created."),
                       QStringLiteral("The server could not be run.")}));
}

TEST_CASE("A server's --version gives its version and build identity", "[servers][version]") {
    const ServerBuild built = parse_server_version_output("beebium-server 0.29.0 (d0f1d9bf, 2026-12-05)\n");
    CHECK(built.version == QStringLiteral("0.29.0"));
    CHECK(built.build_id == QStringLiteral("d0f1d9bf, 2026-12-05"));
    const ServerBuild bare = parse_server_version_output("beebium-server 0.28.1\n");
    CHECK(bare.version == QStringLiteral("0.28.1"));
    CHECK(bare.build_id.isEmpty());
    const ServerBuild other = parse_server_version_output("Unknown argument: --version\n");
    CHECK(other.version.isEmpty());
    CHECK(other.build_id.isEmpty());
}

TEST_CASE("A server of another version is named in a sentence, its own version silent",
          "[servers][version]") {
    CHECK(server_version_notice(QStringLiteral("0.29.0"), QStringLiteral("0.29.0")).isEmpty());
    CHECK(server_version_notice(QStringLiteral("0.28.1"), QStringLiteral("0.29.0")) ==
          QStringLiteral("This server is Beebium 0.28.1; this app is 0.29.0."));
    CHECK(server_version_notice(QString(), QStringLiteral("0.29.0")) ==
          QStringLiteral("This server is an older version of Beebium; this app is 0.29.0."));
}

TEST_CASE("The servers' version is asked of beebium-server beside them", "[servers][version]") {
    const ServerLocation servers{QStringLiteral("/opt/beebium/bin"), QStringLiteral("default")};
    CHECK(servers.multi_call_filepath() == QStringLiteral("/opt/beebium/bin/beebium-server"));
}
