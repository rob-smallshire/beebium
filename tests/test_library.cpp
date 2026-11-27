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

#include <catch2/catch_test_macros.hpp>

#include "support/tape_builder.hpp"
#include "test_temp_paths.hpp"

#include "beebium/Sha1.hpp"
#include "beebium/library/Library.hpp"
#include "beebium/server/LibraryLoader.hpp"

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

TEST_CASE("A library disc needing a ROM is usable once a ROM with its SHA-1 is fitted",
          "[library][usability]") {
    const auto item = floppy_item(R"({"rom": ["hybrid-ample_1_00"]})");
    MachineFacts facts = model_b_with_1770();
    CHECK(evaluate(item, facts).reason == "Needs the hybrid-ample_1_00 ROM.");
    facts.known_roms["hybrid-ample_1_00"] = {"1eef91857b8ec557d1172f5d89373e04d63dbae7",
                                             "Hybrid AMPLE 1.00"};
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
          "Not known to work on the BBC Model B.");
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

TEST_CASE("The shipped floppy sidecars describe their payloads", "[library][bundled]") {
#ifdef BEEBIUM_FLOPPY_LIBRARY_DIR
    std::ostringstream complaints;
    const auto items =
        read_library_dirpath(BEEBIUM_FLOPPY_LIBRARY_DIR, Kind::FloppyDisc, complaints);
    CHECK(complaints.str().empty());
    std::vector<std::string> ids;
    for (const auto& item : items) ids.push_back(item.id);
    CHECK(ids == std::vector<std::string>{"amplinex-001-002", "hybrid-music-5000-system-4"});
    for (const auto& item : items) {
        CHECK(item.notes.find("Provisional sidecar written for the first slice; to be curated.") !=
              std::string::npos);
    }
#else
    SKIP("BEEBIUM_FLOPPY_LIBRARY_DIR is not defined");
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
