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

// The library (#321): reading sidecar manifests, judging an item against a
// machine, and a user's working copy of a borrowed disc.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "support/tape_builder.hpp"
#include "test_temp_paths.hpp"

#include "beebium/Sha1.hpp"
#include "beebium/library/Library.hpp"
#include "beebium/server/LibraryLoader.hpp"
#include "beebium/server/PointerDescriptors.hpp"
#include "beebium/server/PointerVariableCache.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

using beebium::library::Item;
using beebium::library::Kind;
using beebium::library::MachineFacts;
using beebium::server::read_library_dirpath;

std::vector<uint8_t> payload_bytes(char fill) { return std::vector<uint8_t>(2560, uint8_t(fill)); }

void write_bytes(const std::filesystem::path& filepath, const std::vector<uint8_t>& bytes) {
    std::ofstream out(filepath, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

void write_text(const std::filesystem::path& filepath, const std::string& text) {
    std::ofstream out(filepath, std::ios::binary);
    out << text;
}

std::vector<uint8_t> read_bytes(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A floppy disc's sidecar for `id`.ssd, with `requires_json` and `extra`
// fields spliced in.
std::string floppy_sidecar(const std::string& id, const std::string& sha1,
                           const std::string& requires_json = "{}",
                           const std::string& extra = "") {
    return "{\n"
           "  \"schema\": 1,\n"
           "  \"kind\": \"floppy-disc\",\n"
           "  \"filename\": \"" + id + ".ssd\",\n"
           "  \"sha1\": \"" + sha1 + "\",\n"
           "  \"title\": \"Title of " + id + "\",\n"
           "  \"publisher\": \"Acorn\",\n"
           "  \"version\": \"1.22\",\n"
           "  \"date\": \"1983\",\n"
           "  \"description\": \"A disc for testing.\",\n"
           "  \"keywords\": [\"Welcome\"],\n"
           "  \"source\": \"Written by the test.\",\n"
           "  \"licence\": \"The test's own.\",\n" +
           extra +
           "  \"requires\": " + requires_json + "\n"
           "}\n";
}

// `id`.ssd, its payload `fill` bytes, and its sidecar, in `dirpath`.
void add_floppy(const std::filesystem::path& dirpath, const std::string& id, char fill,
                const std::string& requires_json = "{}", const std::string& extra = "") {
    const auto bytes = payload_bytes(fill);
    write_bytes(dirpath / (id + ".ssd"), bytes);
    write_text(dirpath / (id + ".json"),
               floppy_sidecar(id, beebium::sha1_hex(bytes), requires_json, extra));
}

Item floppy_item(const std::string& requires_json, const std::string& extra = "") {
    beebium::test::ScopedTempDir dir("beebium_library_item_");
    add_floppy(dir.path(), "disc", 'a', requires_json, extra);
    std::ostringstream complaints;
    auto items = read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints);
    REQUIRE(items.size() == 1);
    REQUIRE(complaints.str().empty());
    return items.front();
}

// A Model B with an 8271 and Acorn DFS, the original disc interface.
MachineFacts model_b_with_8271() {
    MachineFacts facts;
    facts.model_id = "model-b";
    facts.model_display_name = "BBC Model B";
    facts.has_disc_controller = true;
    facts.fdc_chip = "8271";
    facts.filing_systems = {"dfs"};
    return facts;
}

// A Model B with a 1770 and DFS 2.26, and no ADFS.
MachineFacts model_b_with_1770() {
    MachineFacts facts = model_b_with_8271();
    facts.fdc_chip = "WD1770";
    return facts;
}

// A Master 128, DFS and ADFS fitted.
MachineFacts master_128() {
    MachineFacts facts;
    facts.model_id = "master-128";
    facts.model_display_name = "BBC Master 128";
    facts.has_disc_controller = true;
    facts.fdc_chip = "WD1770";
    facts.filing_systems = {"dfs", "adfs"};
    return facts;
}

}  // namespace

TEST_CASE("A library sidecar is read into an item with every field", "[library]") {
    const auto item = floppy_item(R"({"recording": "fm", "filing_system": "dfs"})",
                                  "  \"models\": [\"model-b\", \"master-128\"],\n"
                                  "  \"notes\": \"For the curator.\",\n");
    CHECK(item.id == "disc");
    CHECK(item.kind == Kind::FloppyDisc);
    CHECK(item.filename == "disc.ssd");
    CHECK(item.sha1 == beebium::sha1_hex(payload_bytes('a')));
    CHECK(item.title == "Title of disc");
    CHECK(item.publisher == "Acorn");
    CHECK(item.version == "1.22");
    CHECK(item.date == "1983");
    CHECK(item.description == "A disc for testing.");
    CHECK(item.keywords == std::vector<std::string>{"Welcome"});
    CHECK(item.source == "Written by the test.");
    CHECK(item.licence == "The test's own.");
    CHECK(item.models == std::vector<std::string>{"model-b", "master-128"});
    CHECK(item.notes == "For the curator.");
    CHECK(item.requires_.recording == "fm");
    CHECK(item.requires_.filing_system == "dfs");
    CHECK(item.writable());
}

TEST_CASE("A library payload without a sidecar is ignored in silence", "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "described", 'a');
    write_bytes(dir.path() / "undescribed.ssd", payload_bytes('b'));
    std::ostringstream complaints;
    const auto items = read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints);
    REQUIRE(items.size() == 1);
    CHECK(items.front().id == "described");
    CHECK(complaints.str().empty());
}

TEST_CASE("A library sidecar whose sha1 is not its payload's is not listed, and is reported",
          "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "good", 'a');
    write_bytes(dir.path() / "changed.ssd", payload_bytes('b'));
    write_text(dir.path() / "changed.json",
               floppy_sidecar("changed", beebium::sha1_hex(payload_bytes('c'))));
    std::ostringstream complaints;
    const auto items = read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints);
    REQUIRE(items.size() == 1);
    CHECK(items.front().id == "good");
    CHECK(complaints.str() ==
          "Warning: the library item changed is not listed, because its sha1 is not its "
          "payload's.\n");
}

TEST_CASE("A library sidecar with a requires key its kind does not take is not listed",
          "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "odd", 'a', R"({"socket": "mos"})");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints).empty());
    CHECK(complaints.str() ==
          "Warning: the library item odd is not listed, because its requires has the key "
          "'socket', which a floppy-disc does not take.\n");
}

TEST_CASE("A library sidecar with an unknown requires key is not listed", "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "odd", 'a', R"({"colour": "blue"})");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints).empty());
    CHECK(complaints.str().find("its requires has the key 'colour'") != std::string::npos);
}

TEST_CASE("A library sidecar that is malformed is not listed, saying why", "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    const auto bytes = payload_bytes('a');
    write_bytes(dir.path() / "a.ssd", bytes);
    write_text(dir.path() / "a.json", "{ not json");
    write_bytes(dir.path() / "b.ssd", bytes);
    std::string no_title = floppy_sidecar("b", beebium::sha1_hex(bytes));
    no_title.replace(no_title.find("\"title\""), std::string("\"title\": \"Title of b\",").size(),
                     "");
    write_text(dir.path() / "b.json", no_title);
    write_text(dir.path() / "c.json", floppy_sidecar("c", beebium::sha1_hex(bytes)));
    add_floppy(dir.path(), "d", 'a', R"({"recording": "gcr"})");
    add_floppy(dir.path(), "e", 'a', "{}", "  \"models\": [\"model-c\"],\n");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints).empty());
    const auto text = complaints.str();
    CHECK(text.find("item a is not listed, because it is not valid JSON.") != std::string::npos);
    CHECK(text.find("item b is not listed, because it has no 'title'.") != std::string::npos);
    CHECK(text.find("item c is not listed, because its payload c.ssd is not there.") !=
          std::string::npos);
    CHECK(text.find("item d is not listed, because its requires.recording is not one of "
                    "'fm', 'mfm'.") != std::string::npos);
    CHECK(text.find("item e is not listed, because its 'models' names \"model-c\", which is "
                    "not a model.") != std::string::npos);
}

TEST_CASE("A library sidecar whose kind is not its directory's is not listed", "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "tape", 'a');
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::Tape, complaints).empty());
    CHECK(complaints.str().find("its kind is 'floppy-disc', not 'tape'") != std::string::npos);
}

TEST_CASE("The library lists its items by title", "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "zz", 'a');
    add_floppy(dir.path(), "aa", 'b');
    auto items = read_library_dirpath(dir.path(), Kind::FloppyDisc);
    for (auto& item : items) item.title = item.id == "zz" ? "Alpha" : "Omega";
    const beebium::library::Library library(std::move(items), dir.path() / "copies");
    REQUIRE(library.items().size() == 2);
    CHECK(library.items()[0].id == "zz");
    CHECK(library.items()[1].id == "aa");
    CHECK(library.find("aa") != nullptr);
    CHECK(library.find("aa", Kind::Tape) == nullptr);
    CHECK(library.find("bb") == nullptr);
}

TEST_CASE("A library disc needing nothing is usable on any machine with a controller",
          "[library][usability]") {
    const auto item = floppy_item("{}");
    CHECK(evaluate(item, model_b_with_8271()).usable);
    CHECK(evaluate(item, master_128()).usable);
    CHECK(evaluate(item, master_128()).reason.empty());
}

TEST_CASE("A library disc is not usable on a machine with no disc controller",
          "[library][usability]") {
    MachineFacts facts = model_b_with_8271();
    facts.has_disc_controller = false;
    facts.fdc_chip.clear();
    const auto verdict = evaluate(floppy_item("{}"), facts);
    CHECK_FALSE(verdict.usable);
    CHECK(verdict.reason == "This machine has no disc controller.");
}

TEST_CASE("An MFM library disc needs a double-density controller", "[library][usability]") {
    const auto item = floppy_item(R"({"recording": "mfm"})");
    const auto on_8271 = evaluate(item, model_b_with_8271());
    CHECK_FALSE(on_8271.usable);
    CHECK(on_8271.reason == "Needs a double-density controller; this machine has the 8271.");
    CHECK(evaluate(item, model_b_with_1770()).usable);
    CHECK(evaluate(floppy_item(R"({"recording": "fm"})"), model_b_with_8271()).usable);
}

TEST_CASE("An ADFS library disc needs an ADFS ROM fitted", "[library][usability]") {
    const auto item = floppy_item(R"({"recording": "mfm", "filing_system": "adfs"})");
    const auto on_1770 = evaluate(item, model_b_with_1770());
    CHECK_FALSE(on_1770.usable);
    CHECK(on_1770.reason == "Needs an ADFS ROM; this machine has none.");
    CHECK(evaluate(item, master_128()).usable);

    MachineFacts no_dfs = model_b_with_1770();
    no_dfs.filing_systems.clear();
    CHECK(evaluate(floppy_item(R"({"filing_system": "dfs"})"), no_dfs).reason ==
          "Needs a DFS ROM; this machine has none.");
}

TEST_CASE("A library disc needing an extension names the extension", "[library][usability]") {
    const auto item = floppy_item(R"({"extension": "hybrid-music-5000"})");
    MachineFacts facts = model_b_with_1770();
    facts.extension_display_names["hybrid-music-5000"] = "Hybrid Music 5000";
    CHECK(evaluate(item, facts).reason == "Needs the Hybrid Music 5000 fitted.");
    facts.attached_extensions.insert("hybrid-music-5000");
    CHECK(evaluate(item, facts).usable);
}

TEST_CASE("A library item needing a coprocessor family takes any coprocessor of it",
          "[library][usability]") {
    const auto item = floppy_item(R"({"coprocessor_family": "6502"})");
    CHECK(item.requires_.coprocessor_family == "6502");
    MachineFacts facts = model_b_with_1770();
    CHECK(evaluate(item, facts).reason == "Needs a 6502 second processor fitted.");
    facts.coprocessor_family = "arm1";  // the ARM Evaluation System's
    CHECK(evaluate(item, facts).reason == "Needs a 6502 second processor fitted.");
    facts.coprocessor_family = "6502";  // the 65C02's and the 65C102's alike
    CHECK(evaluate(item, facts).usable);

    facts.coprocessor_family.clear();
    CHECK(evaluate(floppy_item(R"({"coprocessor_family": "arm1"})"), facts).reason ==
          "Needs an ARM1 second processor fitted.");
    // Panos runs on either Acorn 32016 board, the co-processor and the Cambridge Workstation's.
    CHECK(evaluate(floppy_item(R"({"coprocessor_family": "ns32016"})"), facts).reason ==
          "Needs a 32016 second processor fitted.");
    facts.coprocessor_family = "ns32016";
    CHECK(evaluate(floppy_item(R"({"coprocessor_family": "ns32016"})"), facts).usable);
}

TEST_CASE("A library disc needing a ROM is usable once a ROM with its SHA-1 is fitted",
          "[library][usability]") {
    const auto item = floppy_item(R"({"rom": ["hybrid-ample_1_00"]})");
    MachineFacts facts = model_b_with_1770();
    CHECK(evaluate(item, facts).reason == "Needs the hybrid-ample_1_00 ROM.");
    facts.known_roms["hybrid-ample_1_00"] = {"1eef91857b8ec557d1172f5d89373e04d63dbae7",
                                             "Hybrid AMPLE 1.00", {}};
    CHECK(evaluate(item, facts).reason == "Needs the Hybrid AMPLE 1.00 ROM.");
    facts.fitted_rom_sha1s.insert("1eef91857b8ec557d1172f5d89373e04d63dbae7");
    CHECK(evaluate(item, facts).usable);
}

TEST_CASE("A library disc needing Econet needs it enabled", "[library][usability]") {
    const auto item = floppy_item(R"({"econet": true})");
    MachineFacts facts = master_128();
    CHECK(evaluate(item, facts).reason == "Needs Econet enabled.");
    facts.econet_enabled = true;
    CHECK(evaluate(item, facts).usable);
}

TEST_CASE("A library disc restricted to some models is not usable on the others",
          "[library][usability]") {
    const auto item = floppy_item("{}", "  \"models\": [\"master-128\"],\n");
    CHECK(evaluate(item, master_128()).usable);
    CHECK(evaluate(item, model_b_with_1770()).reason ==
          "Not offered on the BBC Model B.");
}

TEST_CASE("The fitted ROMs say which filing systems a machine has", "[library][usability]") {
    using beebium::server::filing_system_of_rom;
    CHECK(filing_system_of_rom("cf2ebc422a8d24ec6f1a0320520c38a0e704109a") == "dfs");  // DFS 2.26
    CHECK(filing_system_of_rom("822c333526d08ad4582ac0360344210ce4e3f0fb") == "dfs");  // DNFS 3.02
    CHECK(filing_system_of_rom("cff80460954b3b9f75c83bd6a301c45d24d118a6") == "dfs");  // DFS 2.24
    CHECK(filing_system_of_rom("7557e99be10d81c0395df2dc6c2f8e2f95896c29") == "adfs"); // ADFS 1.50
    CHECK(filing_system_of_rom("0d9bcaf6a393c9ce2359ed700ddb53c232c2c45d").empty());   // MOS 1.20
}

TEST_CASE("A borrowed library disc is a working copy made once from the read-only master",
          "[library][working-copy]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    const auto library_dirpath = dir.path() / "library";
    std::filesystem::create_directories(library_dirpath);
    add_floppy(library_dirpath, "welcome", 'a');
    const auto master_filepath = library_dirpath / "welcome.ssd";
    std::filesystem::permissions(master_filepath,
                                 std::filesystem::perms::owner_read |
                                     std::filesystem::perms::group_read |
                                     std::filesystem::perms::others_read);
    const beebium::library::Library library(
        read_library_dirpath(library_dirpath, Kind::FloppyDisc), dir.path() / "copies");
    const auto* item = library.find("welcome");
    REQUIRE(item != nullptr);

    const auto copy_filepath = library.working_copy(*item);
    CHECK(copy_filepath == dir.path() / "copies" / "welcome.ssd");
    CHECK(read_bytes(copy_filepath) == payload_bytes('a'));
    {
        // The copy is the user's to write.
        std::ofstream out(copy_filepath, std::ios::binary | std::ios::in | std::ios::out);
        REQUIRE(out.good());
        out.put('z');
    }
    // A second borrowing finds the copy as the guest left it; the master is
    // as it was.
    CHECK(library.working_copy(*item) == copy_filepath);
    CHECK(read_bytes(copy_filepath).front() == 'z');
    CHECK(read_bytes(master_filepath) == payload_bytes('a'));
    std::filesystem::permissions(master_filepath, std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::add);
}

TEST_CASE("A machine's own items are listed first and take a built-in item's place",
          "[library][machine]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    const auto builtin_dirpath = dir.path() / "builtin";
    const auto machine_dirpath = dir.path() / "machine";
    std::filesystem::create_directories(builtin_dirpath);
    std::filesystem::create_directories(machine_dirpath);
    add_floppy(builtin_dirpath, "alpha", 'a');
    add_floppy(builtin_dirpath, "shared", 'b');
    add_floppy(machine_dirpath, "zulu", 'c');
    add_floppy(machine_dirpath, "shared", 'd');
    beebium::library::Library library(read_library_dirpath(builtin_dirpath, Kind::FloppyDisc),
                                      dir.path() / "user-copies");
    std::ostringstream notices;
    library.add_machine_items(read_library_dirpath(machine_dirpath, Kind::FloppyDisc),
                              dir.path() / "machine-copies", notices);

    std::vector<std::pair<std::string, beebium::library::Origin>> listed;
    for (const auto& item : library.items()) listed.emplace_back(item.id, item.origin);
    using beebium::library::Origin;
    CHECK(listed == std::vector<std::pair<std::string, Origin>>{
                        {"shared", Origin::Preset}, {"zulu", Origin::Preset},
                        {"alpha", Origin::Builtin}});
    CHECK(notices.str() == "Note: the machine's library item shared (Title of shared) takes the "
                           "place of the built-in Title of shared.\n");
    CHECK(library.find("shared")->payload_filepath == machine_dirpath / "shared.ssd");
}

TEST_CASE("A machine's own item is borrowed into the machine's directory, a built-in one the "
          "user's",
          "[library][machine][working-copy]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    const auto builtin_dirpath = dir.path() / "builtin";
    const auto machine_dirpath = dir.path() / "machine";
    std::filesystem::create_directories(builtin_dirpath);
    std::filesystem::create_directories(machine_dirpath);
    add_floppy(builtin_dirpath, "alpha", 'a');
    add_floppy(machine_dirpath, "zulu", 'z');
    beebium::library::Library library(read_library_dirpath(builtin_dirpath, Kind::FloppyDisc),
                                      dir.path() / "user-copies");
    std::ostringstream notices;
    library.add_machine_items(read_library_dirpath(machine_dirpath, Kind::FloppyDisc),
                              machine_dirpath / "working-copies", notices);
    const auto copy_filepath = library.working_copy(*library.find("zulu"));
    CHECK(copy_filepath == machine_dirpath / "working-copies" / "zulu.ssd");
    CHECK(read_bytes(copy_filepath) == payload_bytes('z'));
    CHECK(library.working_copy(*library.find("alpha")) ==
          dir.path() / "user-copies" / "alpha.ssd");
    write_bytes(copy_filepath, payload_bytes('x'));
    library.discard_working_copy(*library.find("zulu"));
    CHECK_FALSE(std::filesystem::exists(copy_filepath));
    CHECK(read_bytes(library.working_copy(*library.find("zulu"))) == payload_bytes('z'));
}

TEST_CASE("A hidden built-in kind is not listed, but the machine's own items are",
          "[library][machine]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    const auto builtin_dirpath = dir.path() / "builtin";
    const auto machine_dirpath = dir.path() / "machine";
    std::filesystem::create_directories(builtin_dirpath);
    std::filesystem::create_directories(machine_dirpath);
    add_floppy(builtin_dirpath, "alpha", 'a');
    add_floppy(machine_dirpath, "zulu", 'z');
    beebium::library::Library library(read_library_dirpath(builtin_dirpath, Kind::FloppyDisc),
                                      dir.path() / "user-copies");
    std::ostringstream notices;
    library.add_machine_items(read_library_dirpath(machine_dirpath, Kind::FloppyDisc),
                              machine_dirpath / "working-copies", notices);
    CHECK(library.listed(*library.find("alpha")));
    library.hide_builtin(Kind::FloppyDisc);
    CHECK_FALSE(library.listed(*library.find("alpha")));
    CHECK(library.listed(*library.find("zulu")));
    // Hidden from a listing, not from a borrowing by id.
    CHECK(library.find("alpha") != nullptr);
}

TEST_CASE("A machine's library holds items of every kind, each read as its sidecar says",
          "[library][machine]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    const auto machine_dirpath = dir.path() / "library";
    CHECK(beebium::server::read_machine_library_dirpath(machine_dirpath).empty());
    std::filesystem::create_directories(machine_dirpath);
    add_floppy(machine_dirpath, "disc", 'a');
    const std::vector<uint8_t> rom(16384, 0xEA);
    write_bytes(machine_dirpath / "util.rom", rom);
    write_text(machine_dirpath / "util.json",
               R"({"schema": 1, "kind": "rom", "filename": "util.rom", "sha1": ")" +
                   beebium::sha1_hex(rom) +
                   R"(", "title": "Util", "publisher": "P", "description": "D.",
                   "source": "S.", "licence": "L.", "models": ["model-b"],
                   "requires": {"socket": "sideways"}})");
    write_text(machine_dirpath / "odd.json", R"({"schema": 1, "kind": "cartridge"})");
    std::ostringstream complaints;
    const auto items = beebium::server::read_machine_library_dirpath(machine_dirpath, complaints);
    REQUIRE(items.size() == 2);
    CHECK(items[0].id == "disc");
    CHECK(items[0].kind == Kind::FloppyDisc);
    CHECK(items[1].id == "util");
    CHECK(items[1].kind == Kind::Rom);
    CHECK(complaints.str() == "Warning: the library item odd is not listed, because its kind is "
                              "not one of 'rom', 'floppy-disc', 'tape'.\n");
}

TEST_CASE("A preset may name its own library's items by id", "[library][machine]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    std::filesystem::create_directories(dir.path() / "library");
    add_floppy(dir.path() / "library", "issue_001", 'a');
    const beebium::server::ReferenceContainer container(dir.path());
    CHECK(beebium::server::is_preset_library_id(&container, "issue_001"));
    CHECK_FALSE(beebium::server::is_preset_library_id(&container, "issue_002"));
    CHECK_FALSE(beebium::server::is_preset_library_id(&container, "library/issue_001"));
    CHECK_FALSE(beebium::server::is_preset_library_id(nullptr, "issue_001"));
    CHECK_FALSE(beebium::server::preset_library_disc_error({"issue_001"}, &container));
    CHECK_FALSE(beebium::server::preset_library_tape_error("issue_001", &container));
}

TEST_CASE("The shipped floppy sidecars describe their payloads", "[library][bundled]") {
#ifdef BEEBIUM_FLOPPY_LIBRARY_DIR
    std::ostringstream complaints;
    const auto items =
        read_library_dirpath(BEEBIUM_FLOPPY_LIBRARY_DIR, Kind::FloppyDisc, complaints);
    CHECK(complaints.str().empty());
    std::vector<std::string> ids;
    for (const auto& item : items) ids.push_back(item.id);
    std::sort(ids.begin(), ids.end());
    CHECK(ids == std::vector<std::string>{"acorn-65c102-turbo-support-disc",
                                          "acorn-aes-disc-1-twin-and-assemblers",
                                          "acorn-aes-disc-2-utilities-1",
                                          "acorn-aes-disc-3-basic-and-utilities-2",
                                          "acorn-aes-disc-4-cambridge-lisp",
                                          "acorn-aes-disc-5-prolog",
                                          "acorn-aes-disc-6-fortran-77",
                                          "acorn-master-128-welcome-rel3",
                                          "amx-art",
                                          "amx-database",
                                          "amx-desk",
                                          "amx-pagemaker-plus",
                                          "amx-pagemaker-plus-fonts",
                                          "amx-paintpot",
                                          "amx-super-art",
                                          "amx-super-art-master",
                                          "hybrid-music-5000-system-4",
                                          "marconi-rb2-softball",
                                          "panos-1_40-disc-1-startup-and-utilities",
                                          "panos-1_40-disc-2-system",
                                          "panos-1_40-disc-3-fortran-77",
                                          "panos-1_40-disc-4-iso-pascal",
                                          "panos-1_40-disc-5-c",
                                          "panos-1_40-disc-6-cambridge-lisp",
                                          "panos-1_40-disc-7-welcome"});
    for (const auto& item : items) {
        if (item.id != "hybrid-music-5000-system-4") continue;
        CHECK(item.notes.find("Provisional sidecar written for the first slice; to be curated.") !=
              std::string::npos);
    }
#else
    SKIP("BEEBIUM_FLOPPY_LIBRARY_DIR is not defined");
#endif
}

TEST_CASE("The shipped tape sidecars describe their payloads", "[library][bundled]") {
#ifdef BEEBIUM_TAPE_LIBRARY_DIR
    std::ostringstream complaints;
    const auto items = read_library_dirpath(BEEBIUM_TAPE_LIBRARY_DIR, Kind::Tape, complaints);
    CHECK(complaints.str().empty());
    std::vector<std::string> ids;
    for (const auto& item : items) ids.push_back(item.id);
    std::sort(ids.begin(), ids.end());
    CHECK(ids == std::vector<std::string>{"acorn-master-welcome-cassette-side-1",
                                          "acorn-master-welcome-cassette-side-2",
                                          "acorn-welcome-cassette"});
#else
    SKIP("BEEBIUM_TAPE_LIBRARY_DIR is not defined");
#endif
}

TEST_CASE("The ROM sidecars are staged beside their ROMs", "[library][bundled]") {
#if defined(BEEBIUM_SOURCE_ROM_DIR) && defined(BEEBIUM_STAGED_ROM_DIR)
    std::vector<std::string> source_ids;
    for (const auto& entry : std::filesystem::directory_iterator(BEEBIUM_SOURCE_ROM_DIR)) {
        if (entry.path().extension() == ".json") source_ids.push_back(entry.path().stem().string());
    }
    std::sort(source_ids.begin(), source_ids.end());
    std::ostringstream complaints;
    const auto items = read_library_dirpath(BEEBIUM_STAGED_ROM_DIR, Kind::Rom, complaints);
    CHECK(complaints.str().empty());
    std::vector<std::string> staged_ids;
    for (const auto& item : items) staged_ids.push_back(item.id);
    std::sort(staged_ids.begin(), staged_ids.end());
    CHECK(staged_ids == source_ids);
#else
    SKIP("BEEBIUM_SOURCE_ROM_DIR or BEEBIUM_STAGED_ROM_DIR is not defined");
#endif
}

TEST_CASE("A tape's writability is the deck's judgement of its payload", "[library][tape]") {
    beebium::test::ScopedTempDir dir("beebium_library_tapes_");
    beebium::test::TapeBuilder uef_builder;
    uef_builder.file("TONE", 0xFFFF3000, 0xFFFF3000, std::vector<uint8_t>(64, 0x41), {});
    beebium::test::TapeBuilder csw_builder;
    csw_builder.carrier(2400);
    auto add = [&](const std::string& id, const std::string& extension,
                   const std::vector<uint8_t>& bytes, const std::string& requires_json) {
        write_bytes(dir.path() / (id + extension), bytes);
        write_text(dir.path() / (id + ".json"),
                   "{\"schema\": 1, \"kind\": \"tape\", \"filename\": \"" + id + extension +
                       "\", \"sha1\": \"" + beebium::sha1_hex(bytes) +
                       "\", \"title\": \"" + id + "\", \"publisher\": \"Acorn\", "
                       "\"description\": \"A tape.\", \"source\": \"The test.\", "
                       "\"licence\": \"The test's.\", \"requires\": " + requires_json + "}\n");
    };
    add("plain", ".uef", uef_builder.uef(), "{}");
    add("sampled", ".csw", csw_builder.csw(), "{}");
    add("dense", ".uef", uef_builder.uef(), R"({"recording": "fm"})");
    add("broken", ".uef", std::vector<uint8_t>(32, 0x00), "{}");
    std::ostringstream complaints;
    const auto items = read_library_dirpath(dir.path(), Kind::Tape, complaints);
    REQUIRE(items.size() == 2);
    CHECK(items[0].id == "plain");
    CHECK(items[0].writable());
    CHECK(items[1].id == "sampled");
    CHECK_FALSE(items[1].writable());
    CHECK(complaints.str().find("item dense is not listed, because its requires has the key "
                                "'recording', which a tape does not take.") != std::string::npos);
    CHECK(complaints.str().find("item broken is not listed, because its payload broken.uef is "
                                "not a tape Beebium can read.") != std::string::npos);
}

namespace {

// A ROM sidecar for `id`.rom, its payload `fill` bytes, in `dirpath`.
void add_rom(const std::filesystem::path& dirpath, const std::string& id, char fill,
             const std::string& title, const std::string& requires_json,
             const std::string& extra = "  \"models\": [\"model-b\"],\n") {
    const std::vector<uint8_t> bytes(16384, uint8_t(fill));
    write_bytes(dirpath / (id + ".rom"), bytes);
    write_text(dirpath / (id + ".json"),
               "{\n  \"schema\": 1,\n  \"kind\": \"rom\",\n  \"filename\": \"" + id +
                   ".rom\",\n  \"sha1\": \"" + beebium::sha1_hex(bytes) + "\",\n  \"title\": \"" +
                   title + "\",\n  \"publisher\": \"Acorn\",\n  \"description\": \"A ROM.\",\n"
                   "  \"source\": \"The test.\",\n  \"licence\": \"The test's.\",\n" + extra +
                   "  \"requires\": " + requires_json + "\n}\n");
}

}  // namespace

TEST_CASE("A ROM sidecar needs a socket and models, and may say what it provides",
          "[library][rom]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "dfs", 'd', "Acorn DFS 2.26", R"({"socket": "sideways", "fdc_chip": "WD1770"})",
            "  \"models\": [\"model-b\"],\n  \"provides\": {\"filing_system\": \"dfs\"},\n");
    add_rom(dir.path(), "nosocket", 'n', "No Socket", "{}");
    add_rom(dir.path(), "nomodels", 'm', "No Models", R"({"socket": "sideways"})", "");
    add_rom(dir.path(), "odd", 'o', "Odd", R"({"socket": "sideways"})",
            "  \"models\": [\"model-b\"],\n  \"provides\": {\"language\": \"basic\"},\n");
    std::ostringstream complaints;
    const auto items = read_library_dirpath(dir.path(), Kind::Rom, complaints);
    REQUIRE(items.size() == 1);
    CHECK(items[0].provides_filing_system == "dfs");
    CHECK(items[0].requires_.fdc_chip == "WD1770");
    CHECK_FALSE(items[0].writable());
    const auto text = complaints.str();
    CHECK(text.find("item nosocket is not listed, because its requires has no 'socket'.") !=
          std::string::npos);
    CHECK(text.find("item nomodels is not listed, because it names no 'models', which a rom "
                    "must.") != std::string::npos);
    CHECK(text.find("item odd is not listed, because its provides has the key 'language', "
                    "which a rom does not take.") != std::string::npos);
}

TEST_CASE("Only a ROM takes a provides block", "[library][rom]") {
    beebium::test::ScopedTempDir dir("beebium_library_");
    add_floppy(dir.path(), "disc", 'a', "{}", "  \"provides\": {\"filing_system\": \"dfs\"},\n");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints).empty());
    CHECK(complaints.str().find("it has a 'provides' block, which only a rom takes") !=
          std::string::npos);
}

TEST_CASE("A ROM's models are decisive", "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "adfs", 'a', "Acorn ADFS 1.50", R"({"socket": "sideways"})",
            "  \"models\": [\"master-128\"],\n");
    const auto items = read_library_dirpath(dir.path(), Kind::Rom);
    REQUIRE(items.size() == 1);
    CHECK(evaluate(items[0], master_128()).usable);
    CHECK(evaluate(items[0], model_b_with_1770()).reason == "Not offered on the BBC Model B.");
}

TEST_CASE("A ROM's models are judged before its other needs", "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "dfs-0-90", 'd', "Acorn DFS 0.90",
            R"({"socket": "sideways", "fdc_chip": "8271"})", "  \"models\": [\"model-b\"],\n");
    const auto items = read_library_dirpath(dir.path(), Kind::Rom);
    REQUIRE(items.size() == 1);
    CHECK(evaluate(items[0], model_b_with_8271()).usable);
    MachineFacts model_b_plus = model_b_with_1770();
    model_b_plus.model_id = "model-b-plus";
    model_b_plus.model_display_name = "BBC Model B+";
    CHECK(evaluate(items[0], model_b_plus).reason == "Not offered on the BBC Model B+.");
}

TEST_CASE("A disc's models are judged before its other needs", "[library][usability]") {
    const auto item = floppy_item(R"({"recording": "mfm", "filing_system": "adfs"})",
                                  "  \"models\": [\"master-128\"],\n");
    CHECK(evaluate(item, model_b_with_8271()).reason == "Not offered on the BBC Model B.");
}

TEST_CASE("A filing system ROM needs the controller it drives", "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "dfs", 'd', "Acorn DFS 2.26",
            R"({"socket": "sideways", "fdc_chip": "WD1770"})");
    const auto items = read_library_dirpath(dir.path(), Kind::Rom);
    REQUIRE(items.size() == 1);
    CHECK(evaluate(items[0], model_b_with_1770()).usable);
    CHECK(evaluate(items[0], model_b_with_8271()).reason ==
          "Needs the WD1770 disc controller; this machine has the 8271.");
    MachineFacts no_controller = model_b_with_8271();
    no_controller.has_disc_controller = false;
    no_controller.fdc_chip.clear();
    CHECK(evaluate(items[0], no_controller).reason ==
          "Needs the WD1770 disc controller; this machine has none.");
}

TEST_CASE("A ROM tied to one MOS needs that MOS fitted", "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "mos", 'm', "Acorn MOS 3.20", R"({"socket": "mos"})",
            "  \"models\": [\"master-128\"],\n");
    add_rom(dir.path(), "terminal", 't', "Acorn Terminal 1.20",
            R"({"socket": "sideways", "mos": "mos"})", "  \"models\": [\"master-128\"],\n");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    const auto* terminal = roms.find("terminal");
    REQUIRE(terminal != nullptr);
    MachineFacts facts = master_128();
    facts.known_roms = beebium::server::known_library_roms(roms, {}, &roms);
    CHECK(evaluate(*terminal, facts).reason == "Needs Acorn MOS 3.20 as the MOS.");
    facts.mos_sha1 = roms.find("mos")->sha1;
    CHECK(evaluate(*terminal, facts).usable);
}

TEST_CASE("A ROM a disc requires is known by its sidecar's SHA-1 and title",
          "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "hybrid-ample_1_00", 'h', "Hybrid AMPLE 1.00", R"({"socket": "sideways"})");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    const auto disc = floppy_item(R"({"rom": "hybrid-ample_1_00"})");
    const beebium::library::Library discs({disc}, {});
    MachineFacts facts = model_b_with_1770();
    facts.known_roms = beebium::server::known_library_roms(discs, {}, &roms);
    CHECK(evaluate(disc, facts).reason == "Needs the Hybrid AMPLE 1.00 ROM.");
    facts.fitted_rom_sha1s.insert(roms.find("hybrid-ample_1_00")->sha1);
    CHECK(evaluate(disc, facts).usable);
}

TEST_CASE("A sidecar with a key the schema does not have is refused", "[library]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "basic", 'b', "BBC BASIC II", R"({"socket": "sideways"})",
            "  \"models\": [\"model-b\"],\n  \"offered\": false,\n");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::Rom, complaints).empty());
    CHECK(complaints.str().find("item basic is not listed, because it has the key 'offered', "
                                "which a sidecar does not take.") != std::string::npos);
}

TEST_CASE("A ROM the machine already has is not offered", "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "mos", 'm', "Acorn MOS 1.20", R"({"socket": "mos"})");
    add_rom(dir.path(), "basic", 'b', "BBC BASIC II", R"({"socket": "sideways"})");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    MachineFacts facts = model_b_with_8271();
    CHECK(evaluate(*roms.find("basic"), facts).usable);
    CHECK(evaluate(*roms.find("mos"), facts).usable);
    facts.fitted_rom_sha1s.insert(roms.find("basic")->sha1);
    CHECK(evaluate(*roms.find("basic"), facts).reason == "Already fitted.");
    // The MOS socket counts as fitted.
    facts.mos_sha1 = roms.find("mos")->sha1;
    CHECK(evaluate(*roms.find("mos"), facts).reason == "Already fitted.");
}

TEST_CASE("A ROM providing a filing system the machine has is not offered",
          "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "adfs", 'a', "Acorn ADFS 1.30", R"({"socket": "sideways"})",
            "  \"models\": [\"model-b\"],\n  \"provides\": {\"filing_system\": \"adfs\"},\n");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    MachineFacts facts = model_b_with_1770();
    CHECK(evaluate(*roms.find("adfs"), facts).usable);
    facts.filing_systems.insert("adfs");
    CHECK(evaluate(*roms.find("adfs"), facts).reason == "This machine already has an ADFS.");
}

namespace {

// A two-part ROM set `id` in `dirpath`: `id`.1.rom and `id`.2.rom, their
// payloads `fill` and `fill` + 1, and the sidecar listing them as parts, with
// `parts_json` in place of the parts when it is given.
void add_rom_set(const std::filesystem::path& dirpath, const std::string& id, char fill,
                 const std::string& title, const std::string& parts_json = "") {
    std::string parts = "[";
    for (int number = 1; number <= 2; ++number) {
        const std::vector<uint8_t> bytes(16384, uint8_t(fill + number - 1));
        const auto filename = id + "." + std::to_string(number) + ".rom";
        write_bytes(dirpath / filename, bytes);
        parts += std::string(number > 1 ? ", " : "") + "{\"filename\": \"" + filename +
                 "\", \"sha1\": \"" + beebium::sha1_hex(bytes) + "\"}";
    }
    parts += "]";
    write_text(dirpath / (id + ".json"),
               "{\n  \"schema\": 1,\n  \"kind\": \"rom\",\n  \"parts\": " +
                   (parts_json.empty() ? parts : parts_json) + ",\n  \"title\": \"" + title +
                   "\",\n  \"publisher\": \"Acornsoft\",\n  \"description\": \"A pair.\",\n"
                   "  \"source\": \"The test.\",\n  \"licence\": \"The test's.\",\n"
                   "  \"models\": [\"model-b\"],\n  \"requires\": {\"socket\": \"sideways\"}\n}\n");
}

}  // namespace

TEST_CASE("A ROM set is one item with its parts in order", "[library][rom][set]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e");
    std::ostringstream complaints;
    const auto items = read_library_dirpath(dir.path(), Kind::Rom, complaints);
    CHECK(complaints.str().empty());
    REQUIRE(items.size() == 1);
    const auto& logo = items[0];
    CHECK(logo.id == "logo");
    CHECK(logo.is_set());
    CHECK(logo.filename.empty());
    CHECK(logo.sha1.empty());
    REQUIRE(logo.parts.size() == 2);
    CHECK(logo.parts[0].filename == "logo.1.rom");
    CHECK(logo.parts[1].filename == "logo.2.rom");
    CHECK(logo.parts[0].sha1 == beebium::sha1_hex(std::vector<uint8_t>(16384, uint8_t('l'))));
    CHECK(logo.parts[1].payload_filepath == dir.path() / "logo.2.rom");
}

TEST_CASE("A ROM set that is not well formed is not listed, saying why", "[library][rom][set]") {
    const std::string good_sha1 = beebium::sha1_hex(std::vector<uint8_t>(16384, uint8_t('l')));
    const auto [parts, expected] = GENERATE_COPY(table<std::string, std::string>({
        {"[{\"filename\": \"logo.1.rom\", \"sha1\": \"" + good_sha1 + "\"}]",
         "its 'parts' is not a list of two or more parts"},
        {"[{\"filename\": \"logo.1.rom\", \"sha1\": \"" + good_sha1 +
             "\"}, {\"filename\": \"logo.3.rom\", \"sha1\": \"" + good_sha1 + "\"}]",
         "its part 2's filename 'logo.3.rom' is not logo.2.rom"},
        {"[{\"filename\": \"logo.1.rom\", \"sha1\": \"" + good_sha1 +
             "\"}, {\"filename\": \"logo.2.rom\", \"sha1\": \"" + good_sha1 + "\"}]",
         "its part 2's sha1 is not its payload's"},
    }));
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e", parts);
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::Rom, complaints).empty());
    CHECK(complaints.str() ==
          "Warning: the library item logo is not listed, because " + expected + ".\n");
}

TEST_CASE("A ROM set with a flat filename beside its parts is not listed", "[library][rom][set]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e");
    const auto bytes = read_bytes(dir.path() / "logo.json");
    std::string text(bytes.begin(), bytes.end());
    text.replace(text.find("\"parts\""), 0, "\"filename\": \"logo.rom\",\n  ");
    write_text(dir.path() / "logo.json", text);
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::Rom, complaints).empty());
    CHECK(complaints.str().find("it has 'parts' and a 'filename' or 'sha1', which a set does "
                                "not take") != std::string::npos);
}

TEST_CASE("A ROM set is already fitted only when every part is", "[library][rom][set][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    const auto& logo = *roms.find("logo");
    MachineFacts facts = model_b_with_8271();
    facts.free_sideways_sockets = 2;
    CHECK(evaluate(logo, facts).usable);
    // Half a set is no use, so the set is still offered.
    facts.fitted_rom_sha1s.insert(logo.parts[1].sha1);
    CHECK(evaluate(logo, facts).usable);
    // In whichever banks the halves are.
    facts.fitted_rom_sha1s.insert(logo.parts[0].sha1);
    CHECK(evaluate(logo, facts).reason == "Already fitted.");
}

TEST_CASE("A ROM set needs a free sideways socket for every part",
          "[library][rom][set][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    MachineFacts facts = model_b_with_8271();
    facts.free_sideways_sockets = 1;
    CHECK(evaluate(*roms.find("logo"), facts).reason ==
          "Needs two free sideways sockets; this machine has one.");
    facts.free_sideways_sockets = 0;
    CHECK(evaluate(*roms.find("logo"), facts).reason ==
          "Needs two free sideways sockets; this machine has none.");
    facts.free_sideways_sockets = 2;
    CHECK(evaluate(*roms.find("logo"), facts).usable);
}

TEST_CASE("A sideways ROM needs a free sideways socket", "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "basic", 'b', "BBC BASIC II", R"({"socket": "sideways"})");
    add_rom(dir.path(), "mos", 'm', "Acorn MOS 1.20", R"({"socket": "mos"})");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    MachineFacts facts = model_b_with_8271();
    facts.free_sideways_sockets = 0;
    CHECK(evaluate(*roms.find("basic"), facts).reason ==
          "Needs a free sideways socket; this machine has none.");
    // A MOS goes in the MOS socket, not a sideways one.
    CHECK(evaluate(*roms.find("mos"), facts).usable);
    facts.free_sideways_sockets = 1;
    CHECK(evaluate(*roms.find("basic"), facts).usable);
    // What is already fitted is said first.
    facts.free_sideways_sockets = 0;
    facts.fitted_rom_sha1s.insert(roms.find("basic")->sha1);
    CHECK(evaluate(*roms.find("basic"), facts).reason == "Already fitted.");
}

TEST_CASE("A disc requiring a ROM set needs every part fitted", "[library][rom][set][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    const auto disc = floppy_item(R"({"rom": "logo"})");
    const beebium::library::Library discs({disc}, {});
    MachineFacts facts = model_b_with_8271();
    facts.known_roms = beebium::server::known_library_roms(discs, {}, &roms);
    const auto& logo = *roms.find("logo");
    facts.fitted_rom_sha1s.insert(logo.parts[0].sha1);
    CHECK(evaluate(disc, facts).reason == "Needs the Logo 1.0e ROM.");
    facts.fitted_rom_sha1s.insert(logo.parts[1].sha1);
    CHECK(evaluate(disc, facts).usable);
}

TEST_CASE("The shipped ROMs are offered on the machines that lack them",
          "[library][rom][usability][bundled]") {
#ifdef BEEBIUM_SOURCE_ROM_DIR
    std::ostringstream complaints;
    const beebium::library::Library roms(
        read_library_dirpath(BEEBIUM_SOURCE_ROM_DIR, Kind::Rom, complaints), {});
    REQUIRE(complaints.str().empty());
    auto rom = [&](std::string_view id) {
        const auto* found = roms.find(id);
        REQUIRE(found != nullptr);
        return found;
    };
    auto fitted = [&](MachineFacts facts, std::initializer_list<std::string_view> ids) {
        for (auto id : ids) facts.fitted_rom_sha1s.insert(rom(id)->sha1);
        facts.filing_systems =
            beebium::server::fitted_filing_systems(facts.fitted_rom_sha1s, roms);
        return facts;
    };

    // A Model B with BASIC II and DFS 2.26 fitted; and one with no BASIC.
    const auto model_b = fitted(model_b_with_1770(), {"bbc-basic_2", "acorn-dfs_2_26"});
    CHECK(evaluate(*rom("bbc-basic_2"), model_b).reason == "Already fitted.");
    CHECK(evaluate(*rom("acorn-dfs_2_45"), model_b).reason == "This machine already has a DFS.");
    const auto no_basic = fitted(model_b_with_1770(), {"acorn-dfs_2_26"});
    CHECK(evaluate(*rom("bbc-basic_2"), no_basic).usable);

    // A Model B with an 8271 and DFS 0.90 is not offered DFS 0.98.
    const auto dfs_0_90 = fitted(model_b_with_8271(), {"acorn-dfs_0_90"});
    CHECK(evaluate(*rom("acorn-dfs_0_98"), dfs_0_90).reason == "This machine already has a DFS.");

    // A Master 128 with its DFS 2.24 and ADFS 1.50.
    const auto master = fitted(master_128(), {"acorn-dfs_2_24", "acorn-adfs_1_50"});
    CHECK(evaluate(*rom("acorn-dfs_2_45"), master).reason == "This machine already has a DFS.");
    CHECK(evaluate(*rom("acorn-adfs_1_50"), master).reason == "Already fitted.");
#else
    SKIP("BEEBIUM_SOURCE_ROM_DIR is not defined");
#endif
}

TEST_CASE("A verdict says whether hardware the machine could gain would make an item usable",
          "[library][rom][usability][bundled]") {
#ifdef BEEBIUM_SOURCE_ROM_DIR
    std::ostringstream complaints;
    const beebium::library::Library roms(
        read_library_dirpath(BEEBIUM_SOURCE_ROM_DIR, Kind::Rom, complaints), {});
    REQUIRE(complaints.str().empty());
    auto rom = [&](std::string_view id) {
        const auto* found = roms.find(id);
        REQUIRE(found != nullptr);
        return found;
    };
    MachineFacts model_b = model_b_with_1770();
    model_b.fitted_rom_sha1s.insert(rom("acorn-dfs_2_26")->sha1);
    model_b.free_sideways_sockets = 2;

    // Usable: nothing is withheld.
    const auto usable = evaluate(*rom("bbc-basic_2"), model_b);
    CHECK(usable.usable);
    CHECK_FALSE(usable.could_fit);

    // Withheld by hardware: a Model B with no coprocessor could be given one.
    const auto hibasic = evaluate(*rom("acorn-hibasic_3"), model_b);
    CHECK_FALSE(hibasic.usable);
    CHECK(hibasic.could_fit);
    CHECK(hibasic.reason == "Needs a 6502 second processor fitted.");

    // Excluded by the model: ADFS 1.30 is for the B family and the B+ only.
    const auto adfs = evaluate(*rom("acorn-adfs_1_30"), master_128());
    CHECK_FALSE(adfs.usable);
    CHECK_FALSE(adfs.could_fit);
    CHECK(adfs.reason == "Not offered on the BBC Master 128.");

    // Neither is what the machine already has, nor a lack of free sockets.
    CHECK_FALSE(evaluate(*rom("acorn-dfs_2_26"), model_b).could_fit);
    CHECK_FALSE(evaluate(*rom("acorn-dfs_2_45"), model_b).could_fit);
    model_b.free_sideways_sockets = 0;
    const auto full = evaluate(*rom("bbc-basic_2"), model_b);
    CHECK(full.reason == "Needs a free sideways socket; this machine has none.");
    CHECK_FALSE(full.could_fit);
#else
    SKIP("BEEBIUM_SOURCE_ROM_DIR is not defined");
#endif
}

TEST_CASE("A library disc withheld for want of hardware could fit once it is gained",
          "[library][usability]") {
    MachineFacts no_controller = model_b_with_8271();
    no_controller.has_disc_controller = false;
    CHECK(evaluate(floppy_item("{}"), no_controller).could_fit);
    CHECK(evaluate(floppy_item(R"({"recording": "mfm"})"), model_b_with_8271()).could_fit);
    CHECK(evaluate(floppy_item(R"({"filing_system": "adfs"})"), model_b_with_1770()).could_fit);
    CHECK(evaluate(floppy_item(R"({"extension": "hybrid-music-5000"})"), master_128()).could_fit);
    CHECK(evaluate(floppy_item(R"({"rom": ["hybrid-ample_1_00"]})"), master_128()).could_fit);
    CHECK(evaluate(floppy_item(R"({"econet": true})"), master_128()).could_fit);
    CHECK_FALSE(evaluate(floppy_item("{}"), master_128()).could_fit);
}

TEST_CASE("A fitted ROM's filing system is its sidecar's, else the SHA-1 list's",
          "[library][rom][usability]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom(dir.path(), "adfs", 'a', "Some ADFS", R"({"socket": "sideways"})",
            "  \"models\": [\"model-b\"],\n  \"provides\": {\"filing_system\": \"adfs\"},\n");
    add_rom(dir.path(), "anfs", 'n', "Some ANFS", R"({"socket": "sideways"})");
    const beebium::library::Library roms(read_library_dirpath(dir.path(), Kind::Rom), {});
    using beebium::server::fitted_filing_systems;
    CHECK(fitted_filing_systems({roms.find("adfs")->sha1}, roms) == std::set<std::string>{"adfs"});
    CHECK(fitted_filing_systems({roms.find("anfs")->sha1}, roms).empty());
    // DFS 2.26 has no sidecar here, so the SHA-1 list says what it is.
    CHECK(fitted_filing_systems({"cf2ebc422a8d24ec6f1a0320520c38a0e704109a"}, roms) ==
          std::set<std::string>{"dfs"});
}

namespace {

constexpr const char* POINTER_JSON =
    "\"x\": {\"address\": \"&1A2B\", \"width\": 2}, "
    "\"y\": {\"address\": \"&1A2D\", \"width\": 2}, \"gain\": 4, \"units\": \"graphics\", "
    "\"ranges\": {\"x\": [0, 1279], \"y\": [0, 1023]}, \"notes\": \"Found by searching.\"";

std::string pointer_field(const std::string& contents) {
    return "  \"pointers\": [{" + contents + "}],\n";
}

}  // namespace

TEST_CASE("A library sidecar may say where its software keeps the mouse pointer",
          "[library][pointer]") {
    const auto item = floppy_item("{}", pointer_field(POINTER_JSON));
    REQUIRE(item.pointers.size() == 1);
    const auto& pointer = item.pointers[0];
    CHECK(pointer.x.address == 0x1A2B);
    CHECK(pointer.y.address == 0x1A2D);
    CHECK(pointer.y.last == 1023);
    CHECK(pointer.gain == 4);
    CHECK(pointer.address_space == "main");
    CHECK(pointer.program.empty());

    // It is used while the disc is in a drive, and on the machine's own names.
    const beebium::library::Library discs({item}, {});
    const beebium::library::Library roms;
    using beebium::server::known_pointer_variables;
    CHECK(known_pointer_variables(roms, {}, discs, {}).x.empty());
    const auto known = known_pointer_variables(roms, {}, discs, {"disc"});
    REQUIRE(known.x.size() == 1);
    CHECK(known.x[0].region == "main_ram");
    CHECK(known.x[0].address == 0x1A2B);
    CHECK(known.y[0].highest == 1023);

    auto rom = item;
    rom.kind = Kind::Rom;
    rom.pointers[0].address_space = "sideways:4";
    const beebium::library::Library fitted({rom}, {});
    CHECK(known_pointer_variables(fitted, {}, {}, {}).x.empty());
    CHECK(known_pointer_variables(fitted, {rom.sha1}, {}, {}).x.at(0).region == "bank_4");
}

TEST_CASE("A library sidecar may list a pointer for each of its programs, all of them used",
          "[library][pointer]") {
    std::string second = POINTER_JSON;
    second.replace(second.find("&1A2B"), 5, "&0903");
    second.replace(second.find("&1A2D"), 5, "&0905");
    const auto item = floppy_item(
        "{}", "  \"pointers\": [{" + std::string(POINTER_JSON) + ", \"program\": \"FIRST\"}, {" +
                  second + "}],\n");
    REQUIRE(item.pointers.size() == 2);
    CHECK(item.pointers[0].program == "FIRST");
    CHECK(item.pointers[1].program.empty());
    CHECK(item.pointers[1].x.address == 0x0903);

    // The server cannot tell which program is running, so it tries every one.
    const beebium::library::Library discs({item}, {});
    const auto known = beebium::server::known_pointer_variables({}, {}, discs, {"disc"});
    REQUIRE(known.x.size() == 2);
    CHECK(known.x[0].address == 0x1A2B);
    CHECK(known.x[1].address == 0x0903);
    CHECK(known.y[1].address == 0x0905);
}

TEST_CASE("A library sidecar's pointer may keep a coordinate in a byte", "[library][pointer]") {
    std::string json = POINTER_JSON;
    json.replace(json.find("\"width\": 2"), 10, "\"width\": 1");
    json.replace(json.find("graphics"), 8, "pixels");
    json.replace(json.find("[0, 1279]"), 9, "[0, 255]");
    const auto item = floppy_item("{}", pointer_field(json));
    REQUIRE(item.pointers.size() == 1);
    CHECK(item.pointers[0].x.width == 1);
    const beebium::library::Library discs({item}, {});
    const auto known = beebium::server::known_pointer_variables({}, {}, discs, {"disc"});
    REQUIRE(known.x.size() == 1);
    CHECK(known.x[0].width == 1);
    CHECK(known.y.at(0).width == 2);
    CHECK(std::abs(known.x[0].origin + known.x[0].scale * 255 - 1279) < 0.001);
}

TEST_CASE("A pointer in pixels is laid over the display by the values at its edges",
          "[library][pointer]") {
    // The origin is at the top left, then at the bottom left.
    const auto [top, bottom] = GENERATE(std::pair{0, 255}, std::pair{507, 0});
    std::string json = POINTER_JSON;
    const auto swap = [&](const std::string& from, const std::string& to) {
        json.replace(json.find(from), from.size(), to);
    };
    swap("graphics", "pixels");
    swap("[0, 1279]", "[0, 639]");
    swap("[0, 1023]", "[" + std::to_string(top) + ", " + std::to_string(bottom) + "]");
    const beebium::library::Library discs({floppy_item("{}", pointer_field(json))}, {});
    const auto known = beebium::server::known_pointer_variables({}, {}, discs, {"disc"});
    REQUIRE(known.y.size() == 1);
    const auto graphics = [](const beebium::PointerVariable& v, int value) {
        return v.origin + v.scale * value;
    };
    CHECK(std::abs(graphics(known.x.at(0), 0)) < 0.001);
    CHECK(std::abs(graphics(known.x.at(0), 639) - 1279) < 0.001);
    CHECK(std::abs(graphics(known.y[0], top) - 1023) < 0.001);
    CHECK(std::abs(graphics(known.y[0], bottom)) < 0.001);
    CHECK(known.y[0].lowest == std::min(top, bottom));
    CHECK(known.y[0].highest == std::max(top, bottom));
}

TEST_CASE("A library sidecar whose pointer is malformed is not listed, saying why",
          "[library][pointer]") {
    struct Fault {
        std::string from, to, complaint;
    };
    const auto fault = GENERATE(
        Fault{"&1A2B", "6699", "an address that is not text like '&0D5E'"},
        Fault{"\"width\": 2", "\"width\": 4", "not an address and a width of 1 or 2"},
        Fault{"graphics", "furlongs", "units are not one of"},
        Fault{"\"gain\": 4", "\"gain\": 0", "gain is not a number of units"},
        Fault{"\"x\": [0, 1279]", "\"x\": [0]", "no range for x"},
        Fault{"[0, 1023]", "[1023, 0]", "no range for y"},
        Fault{"\"notes\"", "\"speed\"", "the key 'speed'"},
        Fault{"\"notes\": \"Found by searching.\"", "\"program\": 7", "'program' is not a string"});
    std::string json = POINTER_JSON;
    json.replace(json.find(fault.from), fault.from.size(), fault.to);
    beebium::test::ScopedTempDir dir("beebium_library_pointer_");
    add_floppy(dir.path(), "disc", 'a', "{}", pointer_field(json));
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints).empty());
    INFO(complaints.str());
    CHECK(complaints.str().find(fault.complaint) != std::string::npos);
}

TEST_CASE("A library sidecar whose pointers are not a list is not listed, saying why",
          "[library][pointer]") {
    const auto contents = GENERATE(std::string("[]"), std::string("{") + POINTER_JSON + "}");
    beebium::test::ScopedTempDir dir("beebium_library_pointers_");
    add_floppy(dir.path(), "disc", 'a', "{}", "  \"pointers\": " + contents + ",\n");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, complaints).empty());
    INFO(complaints.str());
    CHECK(complaints.str().find("is not a list of one or more pointers") != std::string::npos);
}

TEST_CASE("Where a pointer was found is kept for the next machine with the same ROMs",
          "[library][pointer]") {
    beebium::test::ScopedTempDir dir("beebium_pointer_cache_");
    const auto filepath = dir.path() / "user" / "pointer-variables.json";
    using beebium::server::PointerVariableCache;
    const PointerVariableCache cache({"aa", "bb"}, filepath);
    CHECK(cache.load().x.empty());
    cache.save({{{"main_ram", 0x1234, 4, 0, 1276}}, {{"main_ram", 0x1236, 4, 8, 1020}}});

    const auto found = PointerVariableCache({"aa", "bb"}, filepath).load();
    REQUIRE(found.x.size() == 1);
    CHECK(found.x[0].address == 0x1234);
    CHECK(found.y.at(0).lowest == 8);
    CHECK(PointerVariableCache({"aa"}, filepath).load().x.empty());

    write_text(filepath, "not JSON");
    CHECK(cache.load().x.empty());
}

TEST_CASE("A pointer found in other units is kept with where it is on the screen",
          "[library][pointer]") {
    beebium::test::ScopedTempDir dir("beebium_pointer_cache_");
    const auto filepath = dir.path() / "user" / "pointer-variables.json";
    using beebium::server::PointerVariableCache;
    beebium::PointerVariable x{"main_ram", 0x0D92, 2, 0, 319};
    x.scale = 1279.0 / 319;
    beebium::PointerVariable y{"main_ram", 0x0D94, 2, 0, 255};
    y.scale = -1;
    y.mapped = false;
    PointerVariableCache({"aa"}, filepath).save({{x}, {y}});

    const auto found = PointerVariableCache({"aa"}, filepath).load();
    REQUIRE(found.x.size() == 1);
    CHECK(found.x[0].scale == Catch::Approx(1279.0 / 319));
    CHECK(found.x[0].mapped);
    REQUIRE(found.y.size() == 1);
    CHECK(found.y[0].scale == -1);
    CHECK_FALSE(found.y[0].mapped);
}

namespace {

constexpr const char* INTER_WORD_PALPROM =
    "{\"window\": \"16k\", \"triggers\": ["
    "{\"mask\": \"&3FE0\", \"match\": \"&0060\", \"bank\": 0}, "
    "{\"mask\": \"&3FE0\", \"match\": \"&3FC0\", \"bank\": 0}, "
    "{\"mask\": \"&3FE0\", \"match\": \"&0040\", \"bank\": 1}, "
    "{\"mask\": \"&3FE0\", \"match\": \"&3FA0\", \"bank\": 1}, "
    "{\"mask\": \"&3fe0\", \"match\": \"&3FE0\", \"bank\": 1}]}";

// A PALPROM `id`.rom of `size` bytes in `dirpath`, its sidecar carrying
// `palprom_json` as its palprom block.
void add_palprom(const std::filesystem::path& dirpath, const std::string& id,
                 std::size_t size, const std::string& palprom_json) {
    add_rom(dirpath, id, 'p', "A PALPROM", R"({"socket": "sideways"})",
            "  \"models\": [\"model-b\"],\n  \"palprom\": " + palprom_json + ",\n");
    // add_rom writes 16K: write the image at its size, and its hash.
    const std::vector<uint8_t> bytes(size, uint8_t('p'));
    write_bytes(dirpath / (id + ".rom"), bytes);
    const auto sidecar = read_bytes(dirpath / (id + ".json"));
    std::string text(sidecar.begin(), sidecar.end());
    const auto old_sha1 = beebium::sha1_hex(std::vector<uint8_t>(16384, uint8_t('p')));
    text.replace(text.find(old_sha1), old_sha1.size(), beebium::sha1_hex(bytes));
    write_text(dirpath / (id + ".json"), text);
}

}  // namespace

TEST_CASE("A ROM sidecar may say how its PALPROM switches banks", "[library][rom][palprom]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_palprom(dir.path(), "iword", 32768, INTER_WORD_PALPROM);
    add_palprom(dir.path(), "spell", 131072,
                "{\"window\": \"16k\", \"triggers\": ["
                "{\"mask\": \"&3FFF\", \"match\": \"&3FE0\", \"bank\": 0}, "
                "{\"mask\": \"&3FE0\", \"match\": \"&3FC0\", \"bank\": 1, \"when_bank\": 0}]}");
    add_palprom(dir.path(), "view", 65536,
                "{\"window\": \"16k\", \"triggers\": ["
                "{\"mask\": \"&3FF8\", \"match\": \"&3FF8\", \"bank\": \"address-bits:2\"}]}");
    add_palprom(dir.path(), "ted", 32768,
                "{\"window\": \"upper-8k\", \"triggers\": ["
                "{\"mask\": \"&3FE0\", \"match\": \"&1FE0\", \"bank\": 3}]}");
    std::ostringstream complaints;
    const auto items = read_library_dirpath(dir.path(), Kind::Rom, complaints);
    CHECK(complaints.str().empty());
    REQUIRE(items.size() == 4);
    auto find = [&](const std::string& id) {
        return *std::find_if(items.begin(), items.end(), [&](const Item& i) { return i.id == id; });
    };
    using beebium::PalpromWindow;
    const auto iword = find("iword");
    REQUIRE(iword.palprom);
    CHECK(iword.palprom->window == PalpromWindow::Full16K);
    REQUIRE(iword.palprom->triggers.size() == 5);
    CHECK(iword.palprom->triggers[0].mask == 0x3FE0);
    CHECK(iword.palprom->triggers[0].match == 0x0060);
    CHECK(iword.palprom->triggers[4].mask == 0x3FE0);
    CHECK(iword.palprom->triggers[4].bank == 1);
    CHECK_FALSE(iword.palprom->triggers[4].address_bits);
    CHECK_FALSE(iword.palprom->triggers[4].when_bank);
    const auto spell = find("spell");
    CHECK(spell.palprom->triggers[1].when_bank == std::optional<uint8_t>(0));
    const auto view = find("view");
    CHECK(view.palprom->triggers[0].address_bits == std::optional<uint8_t>(2));
    CHECK(find("ted").palprom->window == PalpromWindow::Upper8K);
    // A ROM without a block is a plain ROM.
    add_rom(dir.path(), "plain", 'q', "Plain", R"({"socket": "sideways"})");
    const auto again = read_library_dirpath(dir.path(), Kind::Rom);
    CHECK_FALSE(std::find_if(again.begin(), again.end(), [](const Item& i) {
                    return i.id == "plain";
                })->palprom);
}

TEST_CASE("A PALPROM sidecar that is not well formed is not listed, saying why",
          "[library][rom][palprom]") {
    const auto [size, palprom, expected] = GENERATE(table<std::size_t, std::string, std::string>({
        {32768, "[]", "its 'palprom' is not an object with a 'window' and 'triggers'"},
        {32768, "{\"window\": \"16k\", \"triggers\": [], \"banks\": 2}",
         "its palprom has the key 'banks', which a palprom block does not take"},
        {32768, "{\"window\": \"8k\", \"triggers\": []}",
         "its palprom.window is not one of '16k', 'upper-8k'"},
        {32768, "{\"window\": \"16k\", \"triggers\": []}",
         "its palprom.triggers is not a list of one or more triggers"},
        {32768, "{\"window\": \"16k\", \"triggers\": [7]}", "its palprom trigger 1 is not an object"},
        {32768,
         "{\"window\": \"16k\", \"triggers\": [{\"mask\": \"&3FE0\", \"match\": \"&3FE0\", "
         "\"bank\": 1, \"write\": true}]}",
         "its palprom trigger 1 has the key 'write', which a trigger does not take"},
        {32768,
         "{\"window\": \"16k\", \"triggers\": [{\"mask\": \"3FE0\", \"match\": \"&3FE0\", "
         "\"bank\": 1}]}",
         "its palprom trigger 1's mask is not an offset like '&3FE0'"},
        {32768,
         "{\"window\": \"16k\", \"triggers\": [{\"mask\": \"&3FE0\", \"match\": \"&3FE0\"}]}",
         "its palprom trigger 1's bank is not a bank number or 'address-bits:N'"},
        {32768,
         "{\"window\": \"16k\", \"triggers\": [{\"mask\": \"&3FE0\", \"match\": \"&3FE0\", "
         "\"bank\": \"address-bits:x\"}]}",
         "its palprom trigger 1's bank is not a bank number or 'address-bits:N'"},
        {32768,
         "{\"window\": \"16k\", \"triggers\": [{\"mask\": \"&3FE0\", \"match\": \"&3FE0\", "
         "\"bank\": 1, \"when_bank\": \"0\"}]}",
         "its palprom trigger 1's when_bank is not a bank number"},
        {32768,
         "{\"window\": \"16k\", \"triggers\": [{\"mask\": \"&3FE0\", \"match\": \"&3FE0\", "
         "\"bank\": 2}]}",
         "its palprom trigger 1 selects bank 2, and the image has 2 banks"},
        {16384, INTER_WORD_PALPROM,
         "its image is 16384 bytes, which is not two or more 16K banks for the '16k' window"},
    }));
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_palprom(dir.path(), "pal", size, palprom);
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::Rom, complaints).empty());
    CHECK(complaints.str() ==
          "Warning: the library item pal is not listed, because " + expected + ".\n");
}

TEST_CASE("A palprom block is for a single ROM image", "[library][rom][palprom]") {
    beebium::test::ScopedTempDir dir("beebium_library_roms_");
    add_rom_set(dir.path(), "logo", 'l', "Logo 1.0e");
    auto bytes = read_bytes(dir.path() / "logo.json");
    std::string text(bytes.begin(), bytes.end());
    text.replace(text.find("\"parts\""), 0,
                 "\"palprom\": " + std::string(INTER_WORD_PALPROM) + ",\n  ");
    write_text(dir.path() / "logo.json", text);
    add_floppy(dir.path(), "disc", 'a', "{}",
               "  \"palprom\": " + std::string(INTER_WORD_PALPROM) + ",\n");
    std::ostringstream complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::Rom, complaints).empty());
    CHECK(complaints.str().find("it has 'palprom' and 'parts', which a set does not take") !=
          std::string::npos);
    std::ostringstream disc_complaints;
    CHECK(read_library_dirpath(dir.path(), Kind::FloppyDisc, disc_complaints).empty());
    CHECK(disc_complaints.str().find("it has a 'palprom' block, which only a rom takes") !=
          std::string::npos);
}
