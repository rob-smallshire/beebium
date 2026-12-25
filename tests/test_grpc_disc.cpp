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

// Test gRPC DiscService
//
// These tests verify the DiscService implementation by acting as a gRPC client.
// They create a local server, connect to it, and verify disc operations work correctly.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include "test_temp_paths.hpp"

#include "beebium/Machines.hpp"
#include "beebium/disc/DiscControllerRegistry.hpp"
#include "beebium/disc/DiscUrl.hpp"
#include "beebium/service/Server.hpp"

#include "disc.grpc.pb.h"
#include <grpcpp/grpcpp.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <thread>
#include <vector>

namespace {

// A unique temporary file path with the given extension (portable; no getpid).
std::filesystem::path unique_tmp_path(const std::string& extension) {
    static std::atomic<unsigned> counter{0};
    auto name = "beebium_disc_test_" + std::to_string(counter.fetch_add(1)) +
                "_" + std::to_string(
                    std::chrono::steady_clock::now().time_since_epoch().count()) +
                extension;
    return std::filesystem::temp_directory_path() / name;
}

// Helper to load ROM file
std::vector<uint8_t> load_rom(const std::string& filepath) {
    std::ifstream file(filepath, std::ios::binary | std::ios::ate);
    if (!file) {
        throw std::runtime_error("Cannot open ROM: " + filepath);
    }
    auto size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(size);
    file.read(reinterpret_cast<char*>(data.data()), size);
    return data;
}

// Test fixture for Model B+ (which has disc drives)
class DiscTestFixtureBPlus {
public:
    DiscTestFixtureBPlus() {
        // Load ROMs
#ifdef BEEBIUM_ROM_DIR
        auto mos = load_rom(std::string(BEEBIUM_ROM_DIR) + "/acorn-mos_2_0.rom");
        auto basic = load_rom(std::string(BEEBIUM_ROM_DIR) + "/bbc-basic_2.rom");
        std::copy(mos.begin(), mos.end(), machine_.state().memory.mos_rom.data());
        machine_.state().memory.load_basic(basic.data(), basic.size());
#endif
        machine_.reset();

        // Start server on a dynamically allocated port
        server_ = std::make_unique<beebium::service::Server<beebium::ModelBPlus>>(
            machine_, "127.0.0.1", 0);
        server_->start({}, {});

        // Create client channel using the actual bound port
        std::string address = "127.0.0.1:" + std::to_string(server_->port());
        channel_ = grpc::CreateChannel(address, grpc::InsecureChannelCredentials());
        stub_ = beebium::DiscService::NewStub(channel_);
    }

    ~DiscTestFixtureBPlus() {
        server_->stop();
    }

    beebium::ModelBPlus& machine() { return machine_; }
    beebium::DiscService::Stub& stub() { return *stub_; }

private:
    beebium::ModelBPlus machine_;
    std::unique_ptr<beebium::service::Server<beebium::ModelBPlus>> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<beebium::DiscService::Stub> stub_;
};

// Test fixture for Model B (which does NOT have disc drives)
class DiscTestFixtureModelB {
public:
    // The machine as assembled before start, its indicators open, unless
    // `running`: then they are sealed, as on a started server. `controller_id`,
    // when not empty, is fitted first, as --fdc fits it.
    explicit DiscTestFixtureModelB(bool running = false, const std::string& controller_id = "") {
        // Load ROMs
#ifdef BEEBIUM_ROM_DIR
        auto mos = load_rom(std::string(BEEBIUM_ROM_DIR) + "/acorn-mos_1_20.rom");
        auto basic = load_rom(std::string(BEEBIUM_ROM_DIR) + "/bbc-basic_2.rom");
        std::copy(mos.begin(), mos.end(), machine_.state().memory.mos_rom.data());
        machine_.state().memory.load_basic(basic.data(), basic.size());
#endif
        if (!controller_id.empty()) {
            machine_.state().memory.install_disc_controller(
                beebium::DiscControllerRegistry::create(controller_id), controller_id);
        }
        machine_.reset();
        if (running) {
            machine_.state().memory.indicators.start();
        }

        // Start server on a dynamically allocated port
        server_ = std::make_unique<beebium::service::Server<beebium::ModelB>>(
            machine_, "127.0.0.1", 0);
        server_->start({}, {});

        // Create client channel using the actual bound port
        std::string address = "127.0.0.1:" + std::to_string(server_->port());
        channel_ = grpc::CreateChannel(address, grpc::InsecureChannelCredentials());
        stub_ = beebium::DiscService::NewStub(channel_);
    }

    ~DiscTestFixtureModelB() {
        server_->stop();
    }

    beebium::ModelB& machine() { return machine_; }
    beebium::DiscService::Stub& stub() { return *stub_; }

private:
    beebium::ModelB machine_;
    std::unique_ptr<beebium::service::Server<beebium::ModelB>> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<beebium::DiscService::Stub> stub_;
};

// Get path to test disc image
std::filesystem::path get_test_disc_path() {
#ifdef BEEBIUM_DISCS_DIR
    return std::filesystem::path(BEEBIUM_DISCS_DIR) / "01-basic-validation.ssd";
#else
    return std::filesystem::path();
#endif
}

// A Model B+ server given blank disc and hard disc template directories, or none.
class BlankDiscsFixture {
public:
    explicit BlankDiscsFixture(
        std::optional<std::filesystem::path> blank_discs_dirpath,
        std::optional<std::filesystem::path> blank_hard_discs_dirpath = std::nullopt) {
        server_ = std::make_unique<beebium::service::Server<beebium::ModelBPlus>>(
            machine_, "127.0.0.1", 0);
        server_->set_blank_discs_dirpath(std::move(blank_discs_dirpath));
        server_->set_blank_hard_discs_dirpath(std::move(blank_hard_discs_dirpath));
        server_->start({}, {});
        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(server_->port()),
                                       grpc::InsecureChannelCredentials());
        stub_ = beebium::DiscService::NewStub(channel_);
    }

    ~BlankDiscsFixture() { server_->stop(); }

    beebium::DiscService::Stub& stub() { return *stub_; }

private:
    beebium::ModelBPlus machine_;
    std::unique_ptr<beebium::service::Server<beebium::ModelBPlus>> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<beebium::DiscService::Stub> stub_;
};

std::filesystem::path committed_blank_discs_dirpath() {
    return std::filesystem::path(BEEBIUM_BLANK_DISCS_DIR);
}

beebium::CreateDiscResponse create_disc(beebium::DiscService::Stub& stub, const std::string& label,
                                        const std::filesystem::path& destination, bool overwrite) {
    grpc::ClientContext context;
    beebium::CreateDiscRequest request;
    request.set_label(label);
    request.set_destination_path(destination.string());
    request.set_overwrite(overwrite);
    beebium::CreateDiscResponse response;
    auto status = stub.CreateDisc(&context, request, &response);
    REQUIRE(status.ok());
    return response;
}

std::filesystem::path committed_blank_hard_discs_dirpath() {
    return std::filesystem::path(BEEBIUM_BLANK_HARD_DISCS_DIR);
}

beebium::CreateHardDiscResponse create_hard_disc(beebium::DiscService::Stub& stub,
                                                 const std::string& label,
                                                 const std::filesystem::path& destination,
                                                 bool overwrite) {
    grpc::ClientContext context;
    beebium::CreateHardDiscRequest request;
    request.set_label(label);
    request.set_destination_path(destination.string());
    request.set_overwrite(overwrite);
    beebium::CreateHardDiscResponse response;
    auto status = stub.CreateHardDisc(&context, request, &response);
    REQUIRE(status.ok());
    return response;
}

std::vector<char> file_bytes(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // anonymous namespace

TEST_CASE("DiscService GetDriveStatus returns controller info for Model B+", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;

    auto status = fixture.stub().GetDriveStatus(&context, request, &response);

    REQUIRE(status.ok());
    CHECK(response.has_disc_controller());
    CHECK(response.controller_type() == "WD1770");
    REQUIRE(response.drives_size() == 2);

    // Both drives should be empty initially
    CHECK(response.drives(0).state() == beebium::DISC_DRIVE_STATE_EMPTY);
    CHECK(response.drives(1).state() == beebium::DISC_DRIVE_STATE_EMPTY);
}

TEST_CASE("DiscService GetDriveStatus reports no controller for Model B", "[grpc][disc]") {
    DiscTestFixtureModelB fixture;

    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;

    auto status = fixture.stub().GetDriveStatus(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.has_disc_controller());
    CHECK(response.controller_type().empty());
    CHECK(response.drives_size() == 0);
}

TEST_CASE("DiscService InsertDisc loads disc from filepath", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url(disc_path.string());
    beebium::InsertDiscResponse response;

    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK(response.success());
    CHECK(response.error().empty());
    CHECK(response.has_disc());
    CHECK_FALSE(response.disc().name().empty());
}

TEST_CASE("DiscService InsertDisc loads disc from file:// URL", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    // Use file:// URL format (DiscUrl handles Windows path conversion)
    std::string url = beebium::DiscUrl::from_filepath(disc_path).url();

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(1);
    request.set_url(url);
    beebium::InsertDiscResponse response;

    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK(response.success());
    CHECK(response.has_disc());
}

TEST_CASE("DiscService InsertDisc rejects invalid drive number", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(2);  // Invalid: only 0 and 1 are valid
    request.set_url("/some/path.ssd");
    beebium::InsertDiscResponse response;

    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.success());
    CHECK(response.error().find("Invalid drive number") != std::string::npos);
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_INVALID_DRIVE);
}

TEST_CASE("DiscService InsertDisc fails for non-existent file", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url("/non/existent/file.ssd");
    beebium::InsertDiscResponse response;

    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.success());
    CHECK_FALSE(response.error().empty());
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_CANNOT_OPEN);
}

TEST_CASE("DiscService InsertDisc fails on Model B", "[grpc][disc]") {
    DiscTestFixtureModelB fixture;

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url("/some/path.ssd");
    beebium::InsertDiscResponse response;

    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.success());
    CHECK(response.error() ==
          "This machine has no disc controller, so it has no drive to insert a disc into.");
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_NO_CONTROLLER);
}

TEST_CASE("DiscService EjectDisc on a Model B with no disc controller is refused (#292)", "[grpc][disc]") {
    DiscTestFixtureModelB fixture{true};

    grpc::ClientContext context;
    beebium::EjectDiscRequest request;
    request.set_drive(0);
    beebium::EjectDiscResponse response;

    REQUIRE(fixture.stub().EjectDisc(&context, request, &response).ok());
    CHECK_FALSE(response.accepted());
    CHECK(response.error() == "This machine has no disc controller, so it has no drives.");
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_NO_CONTROLLER);
}

TEST_CASE("DiscService GetDriveStatus on a running Model B with no disc controller lists no drives (#292)",
          "[grpc][disc]") {
    DiscTestFixtureModelB fixture{true};

    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;
    REQUIRE(fixture.stub().GetDriveStatus(&context, request, &response).ok());
    CHECK_FALSE(response.has_disc_controller());
    CHECK(response.is_socketed());
    CHECK(response.drives_size() == 0);
}

TEST_CASE("DiscService GetDriveStatus on a running Model B with the 1770 fitted lists two drives (#292)",
          "[grpc][disc]") {
    DiscTestFixtureModelB fixture{true, "acorn-1770"};

    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;
    REQUIRE(fixture.stub().GetDriveStatus(&context, request, &response).ok());
    CHECK(response.has_disc_controller());
    CHECK(response.installed_controller_id() == "acorn-1770");
    CHECK(response.drives_size() == 2);
}

TEST_CASE("DiscService InsertDisc classifies an empty image as EMPTY", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;
    auto tmp = unique_tmp_path(".ssd");
    { std::ofstream out(tmp, std::ios::binary); }  // zero bytes

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url(tmp.string());
    beebium::InsertDiscResponse response;
    auto status = fixture.stub().InsertDisc(&context, request, &response);

    std::error_code ec; std::filesystem::remove(tmp, ec);
    REQUIRE(status.ok());
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_EMPTY);
}

TEST_CASE("DiscService InsertDisc classifies non-disc bytes as UNRECOGNISED", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;
    auto tmp = unique_tmp_path(".ssd");
    {
        std::ofstream out(tmp, std::ios::binary);
        // 3000 bytes: not a 256-byte multiple, so no handler detects it.
        std::vector<char> bytes(3000, static_cast<char>(0xEE));
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url(tmp.string());
    beebium::InsertDiscResponse response;
    auto status = fixture.stub().InsertDisc(&context, request, &response);

    std::error_code ec; std::filesystem::remove(tmp, ec);
    REQUIRE(status.ok());
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_UNRECOGNISED);
}

TEST_CASE("DiscService InsertDisc classifies an occupied drive as DRIVE_OCCUPIED", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }
    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        auto status = fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(status.ok());
        REQUIRE(response.success());
    }

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url(disc_path.string());
    beebium::InsertDiscResponse response;
    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::DISC_ERROR_KIND_DRIVE_OCCUPIED);
}

TEST_CASE("DiscService EjectDisc immediate eject works", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    // First insert a disc
    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    // Verify disc is loaded
    {
        grpc::ClientContext context;
        beebium::GetDriveStatusRequest request;
        beebium::GetDriveStatusResponse response;
        fixture.stub().GetDriveStatus(&context, request, &response);
        REQUIRE(response.drives(0).state() == beebium::DISC_DRIVE_STATE_LOADED);
    }

    // Now eject it
    {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_drive(0);
        request.set_immediate(true);
        beebium::EjectDiscResponse response;

        auto status = fixture.stub().EjectDisc(&context, request, &response);

        REQUIRE(status.ok());
        CHECK(response.accepted());
    }

    // Verify disc is ejected
    {
        grpc::ClientContext context;
        beebium::GetDriveStatusRequest request;
        beebium::GetDriveStatusResponse response;
        fixture.stub().GetDriveStatus(&context, request, &response);
        CHECK(response.drives(0).state() == beebium::DISC_DRIVE_STATE_EMPTY);
    }
}

TEST_CASE("DiscService EjectDisc on empty drive fails", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::EjectDiscRequest request;
    request.set_drive(0);
    request.set_immediate(true);
    beebium::EjectDiscResponse response;

    auto status = fixture.stub().EjectDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.accepted());
    CHECK(response.error().find("empty") != std::string::npos);
}

TEST_CASE("DiscService EjectDisc rejects invalid drive number", "[grpc][disc]") {
    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::EjectDiscRequest request;
    request.set_drive(5);  // Invalid
    beebium::EjectDiscResponse response;

    auto status = fixture.stub().EjectDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.accepted());
    CHECK(response.error().find("Invalid drive number") != std::string::npos);
}

// A Model B+ whose drive 0 holds a disc the guest has written to while its
// image file is away, so that the changes are held in memory (#375).
class UnwritableDiscFixture {
public:
    UnwritableDiscFixture() {
        const std::vector<char> blank(204800, 0);
        std::ofstream(image_filepath, std::ios::binary).write(blank.data(), 204800);
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_url(image_filepath.string());
        beebium::InsertDiscResponse response;
        REQUIRE(server.stub().InsertDisc(&context, request, &response).ok());
        REQUIRE(response.success());
        std::filesystem::rename(image_filepath, away_filepath);
        write();
    }

    ~UnwritableDiscFixture() {
        std::error_code ec;
        std::filesystem::remove(image_filepath, ec);
        std::filesystem::remove(away_filepath, ec);
    }

    beebium::DiscDrive& drive() { return *server.machine().state().memory.disc_drive(0); }

    void write() {
        drive().write_pulses(0x12345678);
        drive().flush_if_dirty();
    }

    void bring_image_back() { std::filesystem::rename(away_filepath, image_filepath); }

    beebium::DriveStatus status() {
        grpc::ClientContext context;
        beebium::GetDriveStatusResponse response;
        REQUIRE(server.stub().GetDriveStatus(&context, {}, &response).ok());
        return response.drives(0);
    }

    beebium::EjectDiscResponse eject(bool immediate) {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_immediate(immediate);
        beebium::EjectDiscResponse response;
        REQUIRE(server.stub().EjectDisc(&context, request, &response).ok());
        return response;
    }

    std::string name() const { return image_filepath.filename().string(); }

    // The system words its reason in its own way, so only the rest is fixed.
    void check_held(const std::string& sentence) const {
        CHECK(sentence.starts_with("The disc image " + name() + " could not be written: "));
        CHECK(sentence.ends_with(". Changes since then are held in memory."));
    }

    std::filesystem::path image_filepath = unique_tmp_path(".ssd");
    std::filesystem::path away_filepath = unique_tmp_path(".away");
    DiscTestFixtureBPlus server;
};

TEST_CASE("DiscService drive status says when the image cannot be written", "[grpc][disc][writeback]") {
    UnwritableDiscFixture fixture;
    fixture.check_held(fixture.status().write_failure());

    fixture.bring_image_back();
    fixture.drive().flush_if_dirty();
    CHECK(fixture.status().write_failure().empty());
}

TEST_CASE("DiscService refuses a safe eject that would lose changes", "[grpc][disc][writeback]") {
    UnwritableDiscFixture fixture;
    const auto refused = fixture.eject(false);
    CHECK_FALSE(refused.accepted());
    CHECK(refused.kind() == beebium::DISC_ERROR_KIND_WRITE_FAILED);
    fixture.check_held(refused.error());
    CHECK(fixture.status().state() == beebium::DISC_DRIVE_STATE_LOADED);

    // With the file back, asking again writes the changes and is accepted.
    fixture.bring_image_back();
    const auto accepted = fixture.eject(false);
    CHECK(accepted.accepted());
    CHECK(fixture.status().write_failure().empty());
}

TEST_CASE("DiscService immediate eject says what was lost", "[grpc][disc][writeback]") {
    UnwritableDiscFixture fixture;
    const auto ejected = fixture.eject(true);
    CHECK(ejected.accepted());
    CHECK(ejected.write_failure().starts_with("The disc image " + fixture.name() +
                                              " could not be written: "));
    CHECK(ejected.write_failure().ends_with(". The changes to " + fixture.name() +
                                            " since the last successful write were not saved."));
    CHECK(fixture.status().state() == beebium::DISC_DRIVE_STATE_EMPTY);
    CHECK(fixture.status().write_failure().empty());
}

TEST_CASE("DiscService streams a write failure's start and end", "[grpc][disc][writeback]") {
    UnwritableDiscFixture fixture;
    grpc::ClientContext context;
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
    auto reader = fixture.server.stub().SubscribeDiscEvents(&context, {});

    // The stream has no first message, so a failure is made to start and end
    // until one of its events shows that the subscription is in place.
    std::atomic<bool> seen_end{false};
    std::thread guest([&] {
        std::error_code ec;
        while (!seen_end && std::chrono::system_clock::now() < context.deadline()) {
            std::filesystem::rename(fixture.away_filepath, fixture.image_filepath, ec);
            fixture.server.machine().with_emulation_paused([&] { fixture.drive().flush_if_dirty(); });
            std::filesystem::rename(fixture.image_filepath, fixture.away_filepath, ec);
            fixture.server.machine().with_emulation_paused([&] { fixture.write(); });
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });

    std::string started;
    bool ended = false;
    beebium::DiscEvent event;
    while (!(ended && !started.empty()) && reader->Read(&event)) {
        if (event.type() != beebium::DISC_EVENT_WRITE_FAILURE_CHANGED) continue;
        if (event.write_failure().empty()) ended = true;
        else started = event.write_failure();
    }
    seen_end = true;
    guest.join();
    fixture.check_held(started);
    CHECK(ended);
    context.TryCancel();
    while (reader->Read(&event)) {
    }
    (void)reader->Finish();
}

TEST_CASE("DiscService InsertDisc with write_protect_override", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    grpc::ClientContext context;
    beebium::InsertDiscRequest request;
    request.set_drive(0);
    request.set_url(disc_path.string());
    request.set_write_protect_override(true);
    beebium::InsertDiscResponse response;

    auto status = fixture.stub().InsertDisc(&context, request, &response);

    REQUIRE(status.ok());
    CHECK(response.success());
    CHECK(response.disc().write_protected());
}

TEST_CASE("DiscService GetDriveStatus shows inserted disc info", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    // Insert disc
    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    // Get status
    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;

    auto status = fixture.stub().GetDriveStatus(&context, request, &response);

    REQUIRE(status.ok());
    REQUIRE(response.drives_size() == 2);

    auto& drive0 = response.drives(0);
    CHECK(drive0.state() == beebium::DISC_DRIVE_STATE_LOADED);
    CHECK(drive0.disc_url() == disc_path.string());
    CHECK(drive0.has_disc());
    CHECK_FALSE(drive0.disc().name().empty());

    // Drive 1 should still be empty
    CHECK(response.drives(1).state() == beebium::DISC_DRIVE_STATE_EMPTY);
}

TEST_CASE("DiscService InsertDisc refuses an occupied drive", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    // Loading over a disc that is already there would have to eject it, and
    // the only eject available here is the immediate one that skips the
    // quiescence wait. Ejecting is the user's decision, so refuse instead.
    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;

        auto status = fixture.stub().InsertDisc(&context, request, &response);

        REQUIRE(status.ok());
        CHECK_FALSE(response.success());
        CHECK(response.error().find("eject") != std::string::npos);
    }

    // The disc that was there is untouched and still loaded.
    {
        grpc::ClientContext context;
        beebium::GetDriveStatusRequest request;
        beebium::GetDriveStatusResponse response;
        fixture.stub().GetDriveStatus(&context, request, &response);

        REQUIRE(response.drives_size() == 2);
        CHECK(response.drives(0).state() == beebium::DISC_DRIVE_STATE_LOADED);
        CHECK(response.drives(0).disc_url() == disc_path.string());
    }
}

TEST_CASE("DiscService InsertDisc succeeds once the drive is ejected", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_drive(0);
        request.set_immediate(true);
        beebium::EjectDiscResponse response;
        fixture.stub().EjectDisc(&context, request, &response);
        REQUIRE(response.accepted());
    }

    // A deliberate eject is what makes room for the next disc, and the
    // options on the new insert take effect as they would on a fresh drive.
    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        request.set_write_protect_override(true);
        beebium::InsertDiscResponse response;

        auto status = fixture.stub().InsertDisc(&context, request, &response);

        REQUIRE(status.ok());
        REQUIRE(response.success());
        CHECK(response.disc().write_protected());
    }
}

TEST_CASE("DiscService GetDriveStatus reports is_socketed correctly", "[grpc][disc]") {
    SECTION("Model B+ is not socketed") {
        DiscTestFixtureBPlus fixture;

        grpc::ClientContext context;
        beebium::GetDriveStatusRequest request;
        beebium::GetDriveStatusResponse response;
        fixture.stub().GetDriveStatus(&context, request, &response);

        CHECK_FALSE(response.is_socketed());
        CHECK(response.installed_controller_id().empty());  // Built-in, not from registry
    }

    SECTION("Model B is socketed") {
        DiscTestFixtureModelB fixture;

        grpc::ClientContext context;
        beebium::GetDriveStatusRequest request;
        beebium::GetDriveStatusResponse response;
        fixture.stub().GetDriveStatus(&context, request, &response);

        CHECK(response.is_socketed());
    }
}

TEST_CASE("DiscService insert event carries the disc source URL", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    // Subscribe before inserting, so the stream observes the Empty -> Loaded
    // transition. A client that only ever sees the event stream (rather than
    // re-polling GetDriveStatus) must be able to learn where the disc came
    // from; without disc_url on the event it cannot.
    grpc::ClientContext stream_context;
    // The stream is open-ended, so bound the read loop: on regression the
    // insert event never arrives and Read() would otherwise block forever.
    stream_context.set_deadline(std::chrono::system_clock::now() +
                                std::chrono::seconds(5));
    beebium::SubscribeDiscEventsRequest stream_request;
    auto reader = fixture.stub().SubscribeDiscEvents(&stream_context, stream_request);

    // The subscription samples drive state every 50ms; give it a beat to
    // record the pre-insert baseline before changing it.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    bool saw_insert = false;
    beebium::DiscEvent event;
    while (reader->Read(&event)) {
        if (event.type() == beebium::DISC_EVENT_INSERTED) {
            saw_insert = true;
            break;
        }
    }
    stream_context.TryCancel();

    REQUIRE(saw_insert);
    CHECK(event.drive() == 0);
    CHECK(event.disc_url() == disc_path.string());
}



TEST_CASE("DiscService reports an eject and insert in quick succession", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    // A second image with a distinct path; only the source URL matters here.
    auto replacement_path = beebium::test::unique_temp_path("beebium-replacement-disc-", ".ssd");
    std::filesystem::copy_file(disc_path, replacement_path,
                               std::filesystem::copy_options::overwrite_existing);

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    grpc::ClientContext stream_context;
    stream_context.set_deadline(std::chrono::system_clock::now() +
                                std::chrono::seconds(5));
    beebium::SubscribeDiscEventsRequest stream_request;
    auto reader = fixture.stub().SubscribeDiscEvents(&stream_context, stream_request);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // An immediate eject followed straight away by an insert goes
    // Loaded -> Empty -> Loaded in well under a millisecond. Anything that
    // sampled drive state periodically would read Loaded on both sides and
    // see nothing happen at all; events raised where the state changes cannot
    // miss it.
    {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_drive(0);
        request.set_immediate(true);
        beebium::EjectDiscResponse response;
        fixture.stub().EjectDisc(&context, request, &response);
        REQUIRE(response.accepted());
    }
    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(replacement_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    bool saw_eject = false;
    bool saw_insert = false;
    std::string inserted_url;
    beebium::DiscEvent event;
    while (reader->Read(&event)) {
        // An immediate eject is a forced one, and says so. A reconstruction
        // from sampled state could not tell the two apart.
        if (event.type() == beebium::DISC_EVENT_FORCE_EJECTED) {
            saw_eject = true;
        } else if (event.type() == beebium::DISC_EVENT_INSERTED) {
            saw_insert = true;
            inserted_url = event.disc_url();
            break;
        }
    }
    stream_context.TryCancel();

    // Both halves arrive, in order, so a client folding the stream into its
    // own state ends up showing the disc that is actually in the drive.
    CHECK(saw_eject);
    REQUIRE(saw_insert);
    CHECK(inserted_url == replacement_path.string());

    std::filesystem::remove(replacement_path);
}

TEST_CASE("DiscService never forces a pending eject on its own", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    // A quiescence longer than this test keeps the eject pending. Nothing
    // else may end it: the server used to force after ten seconds, taking a
    // decision that belongs to whoever asked for the eject.
    {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_drive(0);
        request.set_quiescence_ms(60000);
        beebium::EjectDiscResponse response;
        fixture.stub().EjectDisc(&context, request, &response);
        REQUIRE(response.accepted());
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;
    fixture.stub().GetDriveStatus(&context, request, &response);

    REQUIRE(response.drives_size() == 2);
    CHECK(response.drives(0).state() == beebium::DISC_DRIVE_STATE_EJECTING);
}

TEST_CASE("DiscService CancelEject returns the disc to rest", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }
    {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_drive(0);
        request.set_quiescence_ms(60000);
        beebium::EjectDiscResponse response;
        fixture.stub().EjectDisc(&context, request, &response);
        REQUIRE(response.accepted());
    }

    {
        grpc::ClientContext context;
        beebium::CancelEjectRequest request;
        request.set_drive(0);
        beebium::CancelEjectResponse response;

        auto status = fixture.stub().CancelEject(&context, request, &response);

        REQUIRE(status.ok());
        CHECK(response.cancelled());
    }

    grpc::ClientContext context;
    beebium::GetDriveStatusRequest request;
    beebium::GetDriveStatusResponse response;
    fixture.stub().GetDriveStatus(&context, request, &response);

    REQUIRE(response.drives_size() == 2);
    CHECK(response.drives(0).state() == beebium::DISC_DRIVE_STATE_LOADED);
    CHECK(response.drives(0).disc_url() == disc_path.string());
}

TEST_CASE("DiscService CancelEject refuses when no eject is pending", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    grpc::ClientContext context;
    beebium::CancelEjectRequest request;
    request.set_drive(0);
    beebium::CancelEjectResponse response;

    auto status = fixture.stub().CancelEject(&context, request, &response);

    REQUIRE(status.ok());
    CHECK_FALSE(response.cancelled());
    CHECK_FALSE(response.error().empty());
}

TEST_CASE("DiscService reports a cancelled eject to subscribers", "[grpc][disc]") {
    auto disc_path = get_test_disc_path();
    if (!std::filesystem::exists(disc_path)) {
        SKIP("Test disc image not available");
    }

    DiscTestFixtureBPlus fixture;

    {
        grpc::ClientContext context;
        beebium::InsertDiscRequest request;
        request.set_drive(0);
        request.set_url(disc_path.string());
        beebium::InsertDiscResponse response;
        fixture.stub().InsertDisc(&context, request, &response);
        REQUIRE(response.success());
    }

    grpc::ClientContext stream_context;
    stream_context.set_deadline(std::chrono::system_clock::now() +
                                std::chrono::seconds(5));
    beebium::SubscribeDiscEventsRequest stream_request;
    auto reader = fixture.stub().SubscribeDiscEvents(&stream_context, stream_request);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    {
        grpc::ClientContext context;
        beebium::EjectDiscRequest request;
        request.set_drive(0);
        request.set_quiescence_ms(60000);
        beebium::EjectDiscResponse response;
        fixture.stub().EjectDisc(&context, request, &response);
        REQUIRE(response.accepted());
    }
    {
        grpc::ClientContext context;
        beebium::CancelEjectRequest request;
        request.set_drive(0);
        beebium::CancelEjectResponse response;
        fixture.stub().CancelEject(&context, request, &response);
        REQUIRE(response.cancelled());
    }

    // Both halves reach the stream. Until cancelling was reachable at all,
    // DISC_EVENT_EJECT_CANCELLED was an event every client handled and no
    // server could ever send.
    bool saw_requested = false;
    bool saw_cancelled = false;
    beebium::DiscEvent event;
    while (reader->Read(&event)) {
        if (event.type() == beebium::DISC_EVENT_EJECT_REQUESTED) {
            saw_requested = true;
        } else if (event.type() == beebium::DISC_EVENT_EJECT_CANCELLED) {
            saw_cancelled = true;
            break;
        }
    }
    stream_context.TryCancel();

    CHECK(saw_requested);
    CHECK(saw_cancelled);
}

TEST_CASE("DiscService ListBlankDiscs lists the templates in file name order",
          "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(committed_blank_discs_dirpath());

    grpc::ClientContext context;
    beebium::ListBlankDiscsResponse response;
    auto status = fixture.stub().ListBlankDiscs(&context, beebium::ListBlankDiscsRequest(),
                                                &response);

    REQUIRE(status.ok());
    std::vector<std::string> labels;
    for (const auto& disc : response.discs()) labels.push_back(disc.label());
    CHECK(labels == std::vector<std::string>{
                        "Acorn ADFS L 640K", "Acorn ADFS M 320K", "Acorn ADFS S 160K",
                        "Acorn DFS 40T DS 200K", "Acorn DFS 40T SS 100K",
                        "Acorn DFS 80T DS 400K", "Acorn DFS 80T SS 200K"});
    const auto& first = response.discs(0);
    CHECK(first.filename() == "Acorn ADFS L 640K.adl");
    CHECK(first.kind() == "floppy");
    CHECK(first.size_bytes() == 655360);
}

TEST_CASE("DiscService ListBlankDiscs is empty without templates", "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(std::nullopt);

    grpc::ClientContext context;
    beebium::ListBlankDiscsResponse response;
    REQUIRE(fixture.stub()
                .ListBlankDiscs(&context, beebium::ListBlankDiscsRequest(), &response)
                .ok());
    CHECK(response.discs_size() == 0);
}

TEST_CASE("DiscService CreateDisc copies a template that InsertDisc then loads",
          "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(committed_blank_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-disc-"};
    auto destination = out / "blank.ssd";

    auto response = create_disc(fixture.stub(), "Acorn DFS 80T SS 200K", destination, false);

    REQUIRE(response.success());
    CHECK(response.kind() == beebium::CREATE_DISC_ERROR_KIND_UNSPECIFIED);
    CHECK(std::filesystem::path(response.created_path()) == destination);
    std::ifstream copy(destination, std::ios::binary);
    std::ifstream original(committed_blank_discs_dirpath() / "Acorn DFS 80T SS 200K.ssd",
                           std::ios::binary);
    CHECK(std::vector<char>(std::istreambuf_iterator<char>(copy), {}) ==
          std::vector<char>(std::istreambuf_iterator<char>(original), {}));

    grpc::ClientContext context;
    beebium::InsertDiscRequest insert;
    insert.set_drive(0);
    insert.set_url(response.created_path());
    beebium::InsertDiscResponse inserted;
    REQUIRE(fixture.stub().InsertDisc(&context, insert, &inserted).ok());
    CHECK(inserted.success());
    CHECK_FALSE(inserted.disc().write_protected());
}

TEST_CASE("DiscService CreateDisc refuses an existing destination unless overwrite",
          "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(committed_blank_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-disc-"};
    auto destination = out / "existing.ssd";
    std::ofstream(destination) << "keep";

    auto refused = create_disc(fixture.stub(), "Acorn DFS 40T SS 100K", destination, false);
    CHECK_FALSE(refused.success());
    CHECK(refused.kind() == beebium::CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS);
    CHECK(refused.error() == "destination already exists: " + destination.string());
    CHECK(std::filesystem::file_size(destination) == 4);

    auto replaced = create_disc(fixture.stub(), "Acorn DFS 40T SS 100K", destination, true);
    CHECK(replaced.success());
    CHECK(std::filesystem::file_size(destination) == 102400);
}

TEST_CASE("DiscService CreateDisc errors on an unknown label", "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(committed_blank_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-disc-"};

    auto response = create_disc(fixture.stub(), "Acorn DFS 81T", out / "new.ssd", false);
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL);
    CHECK(response.error() == "no blank disc named 'Acorn DFS 81T'");
    CHECK(response.created_path().empty());
}

TEST_CASE("DiscService CreateDisc adds the template's extension to a destination without one",
          "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(committed_blank_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-disc-"};

    auto response = create_disc(fixture.stub(), "Acorn DFS 80T DS 400K", out / "Work", false);

    REQUIRE(response.success());
    CHECK(std::filesystem::path(response.created_path()) == out / "Work.dsd");
    CHECK(std::filesystem::file_size(out / "Work.dsd") == 409600);
}

TEST_CASE("DiscService CreateDisc refuses a destination with another format's extension",
          "[grpc][disc][blank-discs]") {
    BlankDiscsFixture fixture(committed_blank_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-disc-"};
    // The double-sided DFS template is a .dsd; as a .ssd it would not load.
    auto destination = out / "blank-Acorn-DFS-80T-DS-400K.ssd";

    auto response = create_disc(fixture.stub(), "Acorn DFS 80T DS 400K", destination, true);

    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION);
    CHECK(response.error() == "destination must end in .dsd: " + destination.string());
    CHECK(response.created_path().empty());
    CHECK_FALSE(std::filesystem::exists(destination));
}

// =============================================================================
// Blank hard discs (#369)
// =============================================================================

TEST_CASE("DiscService ListBlankHardDiscs lists the templates in label order",
          "[grpc][disc][blank-hard-discs]") {
    BlankDiscsFixture fixture(std::nullopt, committed_blank_hard_discs_dirpath());

    grpc::ClientContext context;
    beebium::ListBlankHardDiscsResponse response;
    REQUIRE(fixture.stub()
                .ListBlankHardDiscs(&context, beebium::ListBlankHardDiscsRequest(), &response)
                .ok());
    REQUIRE(response.discs_size() == 3);
    CHECK(response.discs(0).label() == "Acorn ADFS 10 MB");
    CHECK(response.discs(0).size_bytes() == 10002432);
    CHECK(response.discs(1).label() == "Acorn ADFS 20 MB");
    CHECK(response.discs(2).label() == "Acorn ADFS 30 MB");
}

TEST_CASE("DiscService ListBlankHardDiscs is empty without templates",
          "[grpc][disc][blank-hard-discs]") {
    BlankDiscsFixture fixture(std::nullopt);

    grpc::ClientContext context;
    beebium::ListBlankHardDiscsResponse response;
    REQUIRE(fixture.stub()
                .ListBlankHardDiscs(&context, beebium::ListBlankHardDiscsRequest(), &response)
                .ok());
    CHECK(response.discs_size() == 0);
}

TEST_CASE("DiscService CreateHardDisc makes the .dat and the .dsc beside it",
          "[grpc][disc][blank-hard-discs]") {
    BlankDiscsFixture fixture(std::nullopt, committed_blank_hard_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-hard-disc-"};

    auto response = create_hard_disc(fixture.stub(), "Acorn ADFS 10 MB", out / "Work", false);

    REQUIRE(response.success());
    CHECK(response.kind() == beebium::CREATE_DISC_ERROR_KIND_UNSPECIFIED);
    CHECK(std::filesystem::path(response.created_path()) == out / "Work.dat");
    CHECK(std::filesystem::file_size(out / "Work.dat") == 10002432);
    CHECK(file_bytes(out / "Work.dsc") ==
          file_bytes(committed_blank_hard_discs_dirpath() / "Acorn ADFS 10 MB.dsc"));
}

TEST_CASE("DiscService CreateHardDisc refuses another extension and an existing disc",
          "[grpc][disc][blank-hard-discs]") {
    BlankDiscsFixture fixture(std::nullopt, committed_blank_hard_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-hard-disc-"};

    auto wrong = create_hard_disc(fixture.stub(), "Acorn ADFS 10 MB", out / "Work.adl", true);
    CHECK_FALSE(wrong.success());
    CHECK(wrong.kind() == beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION);
    CHECK(wrong.error() == "destination must end in .dat: " + (out / "Work.adl").string());
    CHECK(std::filesystem::is_empty(out.path()));

    std::ofstream(out / "Work.dsc") << "keep";
    auto refused = create_hard_disc(fixture.stub(), "Acorn ADFS 10 MB", out / "Work.dat", false);
    CHECK_FALSE(refused.success());
    CHECK(refused.kind() == beebium::CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS);
    CHECK(refused.error() == "destination already exists: " + (out / "Work.dsc").string());
    CHECK_FALSE(std::filesystem::exists(out / "Work.dat"));

    auto replaced = create_hard_disc(fixture.stub(), "Acorn ADFS 10 MB", out / "Work.dat", true);
    CHECK(replaced.success());
    CHECK(std::filesystem::file_size(out / "Work.dsc") == 22);
}

TEST_CASE("DiscService CreateHardDisc errors on an unknown label",
          "[grpc][disc][blank-hard-discs]") {
    BlankDiscsFixture fixture(std::nullopt, committed_blank_hard_discs_dirpath());
    beebium::test::ScopedTempDir out{"beebium-create-hard-disc-"};

    auto response = create_hard_disc(fixture.stub(), "Acorn ADFS 99 MB", out / "Work", false);
    CHECK_FALSE(response.success());
    CHECK(response.kind() == beebium::CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL);
    CHECK(response.error() == "no blank hard disc named 'Acorn ADFS 99 MB'");
}
