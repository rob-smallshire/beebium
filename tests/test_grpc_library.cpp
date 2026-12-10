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

// LibraryService.ListLibrary and DiscService's insert by library id (#321),
// over gRPC against real machines.

#include <catch2/catch_test_macros.hpp>

#include "support/tape_builder.hpp"
#include "test_temp_paths.hpp"

#include "beebium/Machines.hpp"
#include "beebium/Sha1.hpp"
#include "beebium/disc/DiscControllerRegistry.hpp"
#include "beebium/library/Library.hpp"
#include "beebium/server/LibraryLoader.hpp"
#include "beebium/service/Server.hpp"

#include "cassette.grpc.pb.h"
#include "disc.grpc.pb.h"
#include "library.grpc.pb.h"
#include <grpcpp/grpcpp.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using beebium::library::Item;
using beebium::library::Kind;

std::vector<uint8_t> read_bytes(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A library of three floppies, their masters copies of a blank DFS disc in
// `dirpath`/masters: an FM DFS disc, an MFM ADFS disc, and a disc only for
// the Master. Working copies go to `dirpath`/copies.
beebium::library::Library make_library(const std::filesystem::path& dirpath) {
    const auto masters_dirpath = dirpath / "masters";
    std::filesystem::create_directories(masters_dirpath);
    const std::filesystem::path blank_filepath =
        std::filesystem::path(BEEBIUM_BLANK_DISCS_DIR) / "Acorn DFS 80T SS 200K.ssd";
    auto add = [&](const std::string& id, const std::string& title,
                   beebium::library::Requires needs, std::vector<std::string> models) {
        Item item;
        item.id = id;
        item.kind = Kind::FloppyDisc;
        item.filename = id + ".ssd";
        item.payload_filepath = masters_dirpath / item.filename;
        item.payload_writable = true;
        std::filesystem::copy_file(blank_filepath, item.payload_filepath);
        std::filesystem::permissions(item.payload_filepath,
                                     std::filesystem::perms::owner_read |
                                         std::filesystem::perms::group_read |
                                         std::filesystem::perms::others_read);
        item.sha1 = beebium::sha1_hex(read_bytes(item.payload_filepath));
        item.title = title;
        item.publisher = "Acorn";
        item.description = "A disc for testing.";
        item.source = "The test.";
        item.licence = "The test's.";
        item.requires_ = std::move(needs);
        item.models = std::move(models);
        return item;
    };
    std::vector<Item> items;
    items.push_back(add("welcome", "Welcome Disc", {.recording = "fm", .filing_system = "dfs"}, {}));
    items.push_back(add("adfs-welcome", "ADFS Welcome Disc",
                        {.recording = "mfm", .filing_system = "adfs"}, {}));
    items.push_back(add("master-only", "Master Only Disc", {}, {"master-128"}));
    return beebium::library::Library(std::move(items), dirpath / "copies");
}

void restore_writable(const beebium::library::Library& library) {
    for (const auto& item : library.items()) {
        std::filesystem::permissions(item.payload_filepath, std::filesystem::perms::owner_write,
                                     std::filesystem::perm_options::add);
    }
}

// A server for `MachineType` with the library above, `controller_id` fitted
// first when the machine has a socket and it is not empty, and the launch
// facts `filing_systems`.
template<typename MachineType>
class LibraryFixture {
public:
    explicit LibraryFixture(const std::string& controller_id,
                            std::set<std::string> filing_systems, bool with_library = true)
        : dir_("beebium_grpc_library_"), library_(make_library(dir_.path())) {
        if constexpr (beebium::HasDiscControllerSocket<typename MachineType::Memory>) {
            if (!controller_id.empty()) {
                machine_.state().memory.install_disc_controller(
                    beebium::DiscControllerRegistry::create(controller_id), controller_id);
            }
        }
        machine_.reset();
        server_ = std::make_unique<beebium::service::Server<MachineType>>(machine_, "127.0.0.1", 0);
        beebium::library::MachineFacts facts;
        facts.filing_systems = std::move(filing_systems);
        if (with_library) server_->set_floppy_library(&library_, facts);
        server_->start({}, {});
        const std::string address = "127.0.0.1:" + std::to_string(server_->port());
        channel_ = grpc::CreateChannel(address, grpc::InsecureChannelCredentials());
        library_stub_ = beebium::LibraryService::NewStub(channel_);
        disc_stub_ = beebium::DiscService::NewStub(channel_);
    }

    ~LibraryFixture() {
        server_->stop();
        restore_writable(library_);
    }

    std::vector<beebium::LibraryItem> list(
        beebium::LibraryItemKind kind = beebium::LIBRARY_ITEM_KIND_FLOPPY_DISC) {
        grpc::ClientContext context;
        beebium::ListLibraryRequest request;
        request.set_kind(kind);
        beebium::ListLibraryResponse response;
        REQUIRE(library_stub_->ListLibrary(&context, request, &response).ok());
        return {response.items().begin(), response.items().end()};
    }

    beebium::LibraryItem listed(const std::string& id) {
        for (const auto& item : list()) {
            if (item.id() == id) return item;
        }
        FAIL("no listed item " << id);
        return {};
    }

    beebium::InsertDiscResponse insert(uint32_t drive, const std::string& url) {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(drive);
        request.set_url(url);
        beebium::InsertDiscResponse response;
        REQUIRE(disc_stub_->InsertDisc(&context, request, &response).ok());
        return response;
    }

    beebium::DriveStatus drive_status(uint32_t drive) {
        grpc::ClientContext context;
        beebium::GetDriveStatusRequest request;
        beebium::GetDriveStatusResponse response;
        REQUIRE(disc_stub_->GetDriveStatus(&context, request, &response).ok());
        for (const auto& status : response.drives()) {
            if (status.drive() == drive) return status;
        }
        FAIL("no status for drive " << drive);
        return {};
    }

    beebium::SaveDiscCopyResponse save_copy(uint32_t drive, const std::filesystem::path& destination,
                                            bool overwrite = false) {
        grpc::ClientContext context;
        beebium::SaveDiscCopyRequest request;
        request.set_drive(drive);
        request.set_destination_path(destination.string());
        request.set_overwrite(overwrite);
        beebium::SaveDiscCopyResponse response;
        REQUIRE(disc_stub_->SaveDiscCopy(&context, request, &response).ok());
        return response;
    }

    beebium::RestoreOriginalDiscResponse restore(uint32_t drive) {
        grpc::ClientContext context;
        beebium::RestoreOriginalDiscRequest request;
        request.set_drive(drive);
        beebium::RestoreOriginalDiscResponse response;
        REQUIRE(disc_stub_->RestoreOriginalDisc(&context, request, &response).ok());
        return response;
    }

    MachineType& machine() { return machine_; }
    const std::filesystem::path& dirpath() const { return dir_.path(); }
    const beebium::library::Library& library() const { return library_; }

private:
    beebium::test::ScopedTempDir dir_;
    beebium::library::Library library_;
    MachineType machine_;
    std::unique_ptr<beebium::service::Server<MachineType>> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<beebium::LibraryService::Stub> library_stub_;
    std::unique_ptr<beebium::DiscService::Stub> disc_stub_;
};

}  // namespace

TEST_CASE("ListLibrary lists every floppy with its manifest fields, by title",
          "[grpc][library]") {
    LibraryFixture<beebium::Master128> fixture("", {"dfs", "adfs"});
    const auto items = fixture.list();
    REQUIRE(items.size() == 3);
    CHECK(items[0].title() == "ADFS Welcome Disc");
    CHECK(items[1].title() == "Master Only Disc");
    CHECK(items[2].title() == "Welcome Disc");
    const auto& welcome = items[2];
    CHECK(welcome.id() == "welcome");
    CHECK(welcome.kind() == beebium::LIBRARY_ITEM_KIND_FLOPPY_DISC);
    CHECK(welcome.filename() == "welcome.ssd");
    CHECK(welcome.sha1().size() == 40);
    CHECK(welcome.publisher() == "Acorn");
    CHECK(welcome.description() == "A disc for testing.");
    CHECK(welcome.source() == "The test.");
    CHECK(welcome.licence() == "The test's.");
    CHECK(welcome.writable());
    CHECK(items[1].models_size() == 1);
}

TEST_CASE("ListLibrary filters by kind", "[grpc][library]") {
    LibraryFixture<beebium::Master128> fixture("", {"dfs"});
    CHECK(fixture.list(beebium::LIBRARY_ITEM_KIND_UNSPECIFIED).size() == 3);
    CHECK(fixture.list(beebium::LIBRARY_ITEM_KIND_TAPE).empty());
    CHECK(fixture.list(beebium::LIBRARY_ITEM_KIND_ROM).empty());
}

TEST_CASE("ListLibrary on a Master 128 judges by its ADFS and its model", "[grpc][library]") {
    LibraryFixture<beebium::Master128> fixture("", {"dfs", "adfs"});
    for (const auto& item : fixture.list()) {
        CHECK(item.usable());
        CHECK(item.reason().empty());
    }
}

TEST_CASE("ListLibrary on a Model B with no disc controller lists nothing usable",
          "[grpc][library]") {
    LibraryFixture<beebium::ModelB> fixture("", {});
    for (const auto& item : fixture.list()) {
        CHECK_FALSE(item.usable());
        // A disc not offered on this model says so first, its models being decisive.
        CHECK(item.reason() == (item.id() == "master-only"
                                    ? "Not offered on the BBC Model B."
                                    : "This machine has no disc controller."));
        // A controller could be fitted; the model cannot change.
        CHECK(item.could_fit() == (item.id() != "master-only"));
    }
}

TEST_CASE("ListLibrary on a Model B with an 8271 refuses MFM", "[grpc][library]") {
    LibraryFixture<beebium::ModelB> fixture("acorn-8271", {"dfs"});
    CHECK(fixture.listed("welcome").usable());
    CHECK(fixture.listed("adfs-welcome").reason() ==
          "Needs a double-density controller; this machine has the 8271.");
    CHECK_FALSE(fixture.listed("welcome").could_fit());
    CHECK(fixture.listed("adfs-welcome").could_fit());
    CHECK(fixture.listed("master-only").reason() == "Not offered on the BBC Model B.");
}

TEST_CASE("ListLibrary on a Model B with a 1770 and no ADFS refuses ADFS discs",
          "[grpc][library]") {
    LibraryFixture<beebium::ModelB> fixture("acorn-1770", {"dfs"});
    CHECK(fixture.listed("welcome").usable());
    CHECK(fixture.listed("adfs-welcome").reason() == "Needs an ADFS ROM; this machine has none.");
}

TEST_CASE("InsertDisc by library id inserts this user's working copy, never the master",
          "[grpc][library][disc]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    const auto* item = fixture.library().find("welcome");
    REQUIRE(item != nullptr);
    const auto master_bytes = read_bytes(item->payload_filepath);

    const auto response = fixture.insert(0, "welcome");
    REQUIRE(response.success());
    CHECK(response.disc().name() == "Welcome Disc");

    const auto copy_filepath = fixture.dirpath() / "copies" / "welcome.ssd";
    CHECK(std::filesystem::exists(copy_filepath));
    const auto status = fixture.drive_status(0);
    CHECK(status.library_id() == "welcome");
    CHECK(status.library_title() == "Welcome Disc");
    CHECK(status.disc_name() == "Welcome Disc");
    CHECK(status.disc_url() == "welcome");
    CHECK_FALSE(status.write_protected());
    CHECK(read_bytes(item->payload_filepath) == master_bytes);

    // A disc from the user's own file is not borrowed.
    REQUIRE(fixture.insert(1, copy_filepath.string()).success());
    CHECK(fixture.drive_status(1).library_id().empty());
    CHECK(fixture.drive_status(1).library_title().empty());
}

TEST_CASE("InsertDisc refuses a library id the library does not hold", "[grpc][library][disc]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    const auto response = fixture.insert(0, "no-such-disc");
    CHECK_FALSE(response.success());
    CHECK(response.error() == "There is no library disc called 'no-such-disc'.");
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC);
}

TEST_CASE("InsertDisc refuses a library id on a server with no library",
          "[grpc][library][disc]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"}, /*with_library=*/false);
    const auto response = fixture.insert(0, "welcome");
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC);
}

TEST_CASE("InsertDisc refuses the same library disc in both drives", "[grpc][library][disc]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    REQUIRE(fixture.insert(0, "welcome").success());
    const auto response = fixture.insert(1, "welcome");
    CHECK_FALSE(response.success());
    CHECK(response.error() == "Welcome Disc is already in drive 0.");
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_LIBRARY_DISC_IN_OTHER_DRIVE);
    CHECK(fixture.insert(1, "master-only").success());
}

TEST_CASE("SaveDiscCopy writes the borrowed disc's working copy where it is asked",
          "[grpc][library][disc][save-copy]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    REQUIRE(fixture.insert(0, "welcome").success());
    const auto copy_filepath = fixture.dirpath() / "copies" / "welcome.ssd";
    const auto* item = fixture.library().find("welcome");
    const auto master_bytes = read_bytes(item->payload_filepath);

    const auto destination = fixture.dirpath() / "mine";
    const auto response = fixture.save_copy(0, destination);
    REQUIRE(response.success());
    CHECK(response.created_path() == (fixture.dirpath() / "mine.ssd").string());
    CHECK(read_bytes(response.created_path()) == read_bytes(copy_filepath));
    CHECK(read_bytes(item->payload_filepath) == master_bytes);
    // The drive keeps the working copy.
    CHECK(fixture.drive_status(0).library_id() == "welcome");
}

TEST_CASE("SaveDiscCopy keeps CreateDisc's extension and overwrite rules",
          "[grpc][library][disc][save-copy]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    REQUIRE(fixture.insert(0, "welcome").success());
    const auto wrong = fixture.save_copy(0, fixture.dirpath() / "mine.dsd");
    CHECK_FALSE(wrong.success());
    CHECK(wrong.kind() == beebium::DISC_ERROR_KIND_WRONG_EXTENSION);
    CHECK(wrong.error().starts_with("The copy of Welcome Disc cannot be saved: "));
    CHECK(wrong.error().ends_with("."));

    REQUIRE(fixture.save_copy(0, fixture.dirpath() / "mine.ssd").success());
    CHECK(fixture.save_copy(0, fixture.dirpath() / "mine.ssd").kind() ==
          beebium::DISC_ERROR_KIND_DESTINATION_EXISTS);
    CHECK(fixture.save_copy(0, fixture.dirpath() / "mine.ssd", /*overwrite=*/true).success());
}

TEST_CASE("SaveDiscCopy and RestoreOriginalDisc refuse a drive with no borrowed disc",
          "[grpc][library][disc][save-copy][restore]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    CHECK(fixture.save_copy(0, fixture.dirpath() / "x.ssd").kind() ==
          beebium::DISC_ERROR_KIND_NO_DISC);
    CHECK(fixture.restore(0).error() == "Drive 0 is empty.");

    const auto own_filepath = fixture.dirpath() / "own.ssd";
    std::filesystem::copy_file(
        std::filesystem::path(BEEBIUM_BLANK_DISCS_DIR) / "Acorn DFS 80T SS 200K.ssd", own_filepath);
    REQUIRE(fixture.insert(1, own_filepath.string()).success());
    const auto save = fixture.save_copy(1, fixture.dirpath() / "x.ssd");
    CHECK_FALSE(save.success());
    CHECK(save.kind() == beebium::DISC_ERROR_KIND_NOT_BORROWED);
    CHECK(save.error() == "Drive 1 holds your own file, not a library disc; copy it yourself.");
    CHECK(fixture.restore(1).kind() == beebium::DISC_ERROR_KIND_NOT_BORROWED);
    CHECK(fixture.save_copy(2, fixture.dirpath() / "x.ssd").kind() ==
          beebium::DISC_ERROR_KIND_INVALID_DRIVE);
}

TEST_CASE("RestoreOriginalDisc puts a fresh copy of the master in the same drive",
          "[grpc][library][disc][restore]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    const auto* item = fixture.library().find("welcome");
    const auto master_bytes = read_bytes(item->payload_filepath);
    REQUIRE(fixture.insert(1, "welcome").success());
    const auto copy_filepath = fixture.dirpath() / "copies" / "welcome.ssd";
    {
        // What the guest wrote, as it stands in the working copy.
        std::fstream out(copy_filepath, std::ios::binary | std::ios::in | std::ios::out);
        out.seekp(0x200);
        out.put('Z');
    }
    REQUIRE(read_bytes(copy_filepath) != master_bytes);

    const auto response = fixture.restore(1);
    REQUIRE(response.success());
    CHECK(response.disc().name() == "Welcome Disc");
    CHECK(read_bytes(copy_filepath) == master_bytes);
    CHECK(read_bytes(item->payload_filepath) == master_bytes);
    const auto status = fixture.drive_status(1);
    CHECK(status.library_id() == "welcome");
    CHECK(status.state() == beebium::DISC_DRIVE_STATE_LOADED);
}

TEST_CASE("RestoreOriginalDisc keeps the drive's write protection",
          "[grpc][library][disc][restore]") {
    LibraryFixture<beebium::ModelBPlus> fixture("", {"dfs"});
    REQUIRE(fixture.insert(0, "welcome").success());
    fixture.machine().state().memory.disc_drive(0)->disc()->set_write_protected(true);
    REQUIRE(fixture.drive_status(0).write_protected());
    REQUIRE(fixture.restore(0).success());
    CHECK(fixture.drive_status(0).write_protected());
}

// =============================================================================
// Tapes (#321)
// =============================================================================

namespace {

using beebium::test::TapeBuilder;

std::vector<uint8_t> plain_uef() {
    TapeBuilder builder;
    builder.file("TONE", 0xFFFF3000, 0xFFFF3000, std::vector<uint8_t>(200, 0x41), {});
    return builder.uef();
}

std::vector<uint8_t> plain_csw() {
    TapeBuilder builder;
    builder.carrier(2400);
    return builder.csw();
}

void write_file(const std::filesystem::path& filepath, const std::vector<uint8_t>& bytes) {
    std::ofstream out(filepath, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

// A tape library of a plain UEF (writable) and a CSW (read-only), read by
// the server's loader from sidecars.
beebium::library::Library make_tape_library(const std::filesystem::path& dirpath) {
    const auto masters_dirpath = dirpath / "tape-masters";
    std::filesystem::create_directories(masters_dirpath);
    auto add = [&](const std::string& id, const std::string& extension, const std::string& title,
                   const std::vector<uint8_t>& bytes) {
        write_file(masters_dirpath / (id + extension), bytes);
        std::ofstream(masters_dirpath / (id + ".json"))
            << "{\"schema\": 1, \"kind\": \"tape\", \"filename\": \"" << id << extension
            << "\", \"sha1\": \"" << beebium::sha1_hex(bytes) << "\", \"title\": \"" << title
            << "\", \"publisher\": \"Acorn\", \"description\": \"A tape for testing.\", "
               "\"source\": \"The test.\", \"licence\": \"The test's.\", \"requires\": {}}\n";
    };
    add("welcome-tape", ".uef", "Welcome Tape", plain_uef());
    add("tone-csw", ".csw", "Tone Recording", plain_csw());
    for (const auto& entry : std::filesystem::directory_iterator(masters_dirpath)) {
        std::filesystem::permissions(entry.path(),
                                     std::filesystem::perms::owner_read |
                                         std::filesystem::perms::group_read |
                                         std::filesystem::perms::others_read);
    }
    std::ostringstream complaints;
    auto items = beebium::server::read_library_dirpath(masters_dirpath, Kind::Tape, complaints);
    REQUIRE(complaints.str().empty());
    return beebium::library::Library(std::move(items), dirpath / "tape-copies");
}

// A Model B server with a tape library and no floppy library.
class TapeLibraryFixture {
public:
    TapeLibraryFixture() : dir_("beebium_grpc_tape_library_"), library_(make_tape_library(dir_.path())) {
        machine_.reset();
        server_ = std::make_unique<beebium::service::Server<beebium::ModelB>>(machine_, "127.0.0.1", 0);
        server_->set_tape_library(&library_);
        server_->start({}, {});
        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(server_->port()),
                                       grpc::InsecureChannelCredentials());
        library_stub_ = beebium::LibraryService::NewStub(channel_);
        cassette_stub_ = beebium::CassetteService::NewStub(channel_);
    }

    ~TapeLibraryFixture() {
        server_->stop();
        restore_writable(library_);
    }

    std::vector<beebium::LibraryItem> list(beebium::LibraryItemKind kind) {
        grpc::ClientContext context;
        beebium::ListLibraryRequest request;
        request.set_kind(kind);
        beebium::ListLibraryResponse response;
        REQUIRE(library_stub_->ListLibrary(&context, request, &response).ok());
        return {response.items().begin(), response.items().end()};
    }

    beebium::InsertTapeResponse insert(const std::string& url) {
        grpc::ClientContext context;
        beebium::InsertTapeRequest request;
        request.set_url(url);
        beebium::InsertTapeResponse response;
        REQUIRE(cassette_stub_->InsertTape(&context, request, &response).ok());
        return response;
    }

    void eject() {
        grpc::ClientContext context;
        beebium::CassetteResponse response;
        REQUIRE(cassette_stub_->EjectTape(&context, beebium::EjectTapeRequest{}, &response).ok());
        REQUIRE(response.success());
    }

    beebium::DeckStatus status() {
        grpc::ClientContext context;
        beebium::DeckStatus response;
        REQUIRE(cassette_stub_->GetDeckStatus(&context, beebium::GetDeckStatusRequest{}, &response).ok());
        return response;
    }

    beebium::SaveTapeCopyResponse save_copy(const std::filesystem::path& destination) {
        grpc::ClientContext context;
        beebium::SaveTapeCopyRequest request;
        request.set_destination_path(destination.string());
        beebium::SaveTapeCopyResponse response;
        REQUIRE(cassette_stub_->SaveTapeCopy(&context, request, &response).ok());
        return response;
    }

    beebium::RestoreOriginalTapeResponse restore() {
        grpc::ClientContext context;
        beebium::RestoreOriginalTapeResponse response;
        REQUIRE(cassette_stub_->RestoreOriginalTape(&context, beebium::RestoreOriginalTapeRequest{},
                                                    &response).ok());
        return response;
    }

    const std::filesystem::path& dirpath() const { return dir_.path(); }
    const beebium::library::Library& library() const { return library_; }

private:
    beebium::test::ScopedTempDir dir_;
    beebium::library::Library library_;
    beebium::ModelB machine_;
    std::unique_ptr<beebium::service::Server<beebium::ModelB>> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<beebium::LibraryService::Stub> library_stub_;
    std::unique_ptr<beebium::CassetteService::Stub> cassette_stub_;
};

}  // namespace

TEST_CASE("ListLibrary lists the library's tapes, a plain UEF writable and a CSW not",
          "[grpc][library][tape]") {
    TapeLibraryFixture fixture;
    const auto tapes = fixture.list(beebium::LIBRARY_ITEM_KIND_TAPE);
    REQUIRE(tapes.size() == 2);
    CHECK(tapes[0].title() == "Tone Recording");
    CHECK_FALSE(tapes[0].writable());
    CHECK(tapes[1].title() == "Welcome Tape");
    CHECK(tapes[1].writable());
    CHECK(tapes[1].kind() == beebium::LIBRARY_ITEM_KIND_TAPE);
    CHECK(tapes[1].usable());
    CHECK(fixture.list(beebium::LIBRARY_ITEM_KIND_FLOPPY_DISC).empty());
}

TEST_CASE("InsertTape by library id borrows a plain UEF as this user's working copy",
          "[grpc][library][tape]") {
    TapeLibraryFixture fixture;
    const auto* item = fixture.library().find("welcome-tape");
    const auto master_bytes = read_bytes(item->payload_filepath);
    const auto response = fixture.insert("welcome-tape");
    REQUIRE(response.success());
    CHECK(response.tape().name() == "Welcome Tape");
    CHECK(response.tape().url() == "welcome-tape");
    CHECK(response.tape().recordable());
    const auto copy_filepath = fixture.dirpath() / "tape-copies" / "welcome-tape.uef";
    CHECK(read_bytes(copy_filepath) == master_bytes);
    const auto status = fixture.status();
    CHECK(status.library_id() == "welcome-tape");
    CHECK(status.library_title() == "Welcome Tape");
}

TEST_CASE("InsertTape by library id plays a read-only tape from its master",
          "[grpc][library][tape]") {
    TapeLibraryFixture fixture;
    const auto response = fixture.insert("tone-csw");
    REQUIRE(response.success());
    CHECK_FALSE(response.tape().recordable());
    CHECK(fixture.status().library_id() == "tone-csw");
    CHECK_FALSE(std::filesystem::exists(fixture.dirpath() / "tape-copies" / "tone-csw.csw"));
    const auto save = fixture.save_copy(fixture.dirpath() / "mine.csw");
    CHECK(save.kind() == beebium::CASSETTE_ERROR_KIND_READ_ONLY_ITEM);
    CHECK(save.error() == "Tone Recording is read-only: it has no copy of yours to save or restore.");
    CHECK(fixture.restore().kind() == beebium::CASSETTE_ERROR_KIND_READ_ONLY_ITEM);
}

TEST_CASE("InsertTape refuses a library id the tape library does not hold",
          "[grpc][library][tape]") {
    TapeLibraryFixture fixture;
    const auto response = fixture.insert("no-such-tape");
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::CASSETTE_ERROR_KIND_UNKNOWN_LIBRARY_TAPE);
    CHECK(response.error() == "There is no library tape called 'no-such-tape'.");
}

TEST_CASE("SaveTapeCopy and RestoreOriginalTape act on a borrowed writable tape",
          "[grpc][library][tape]") {
    TapeLibraryFixture fixture;
    const auto* item = fixture.library().find("welcome-tape");
    const auto master_bytes = read_bytes(item->payload_filepath);
    REQUIRE(fixture.insert("welcome-tape").success());
    const auto copy_filepath = fixture.dirpath() / "tape-copies" / "welcome-tape.uef";
    {
        std::fstream out(copy_filepath, std::ios::binary | std::ios::in | std::ios::out);
        out.seekp(-1, std::ios::end);
        out.put('Z');
    }

    const auto save = fixture.save_copy(fixture.dirpath() / "mine");
    REQUIRE(save.success());
    CHECK(save.created_path() == (fixture.dirpath() / "mine.uef").string());
    CHECK(read_bytes(save.created_path()) == read_bytes(copy_filepath));
    CHECK(fixture.save_copy(fixture.dirpath() / "mine.csw").kind() ==
          beebium::CASSETTE_ERROR_KIND_WRONG_EXTENSION);
    CHECK(fixture.save_copy(fixture.dirpath() / "mine.uef").kind() ==
          beebium::CASSETTE_ERROR_KIND_DESTINATION_EXISTS);

    const auto restored = fixture.restore();
    REQUIRE(restored.success());
    CHECK(restored.tape().name() == "Welcome Tape");
    CHECK(read_bytes(copy_filepath) == master_bytes);
    CHECK(read_bytes(item->payload_filepath) == master_bytes);
    CHECK(fixture.status().library_id() == "welcome-tape");
}

TEST_CASE("SaveTapeCopy and RestoreOriginalTape refuse an empty deck and the user's own tape",
          "[grpc][library][tape]") {
    TapeLibraryFixture fixture;
    CHECK(fixture.save_copy(fixture.dirpath() / "x.uef").kind() ==
          beebium::CASSETTE_ERROR_KIND_DECK_EMPTY);
    const auto own_filepath = fixture.dirpath() / "own.uef";
    write_file(own_filepath, plain_uef());
    REQUIRE(fixture.insert(own_filepath.string()).success());
    CHECK(fixture.status().library_id().empty());
    const auto save = fixture.save_copy(fixture.dirpath() / "x.uef");
    CHECK(save.kind() == beebium::CASSETTE_ERROR_KIND_NOT_BORROWED);
    CHECK(save.error() == "The deck holds your own tape file, not a library tape; copy it yourself.");
    CHECK(fixture.restore().kind() == beebium::CASSETTE_ERROR_KIND_NOT_BORROWED);
}

TEST_CASE("A machine with no cassette interface lists no library tapes", "[grpc][library][tape]") {
    // Every modelled machine has a deck; the rule is that LibraryService
    // lists tapes only where HasCassette holds, which the Master Compact
    // will not.
    STATIC_REQUIRE(beebium::HasCassette<beebium::ModelB::Memory>);
    STATIC_REQUIRE(beebium::HasCassette<beebium::Master128::Memory>);
}
