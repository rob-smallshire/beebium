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

// Blank hard disc templates (#369): listing a directory of them, inflating
// one into place beside a copy of its .dsc, the extension and overwrite
// rules, finding the shipped directory, and the list-blank-hard-discs and
// create-hard-disc subcommands.

#include <catch2/catch_test_macros.hpp>

#include "beebium/Machines.hpp"
#include "beebium/disc/BlankHardDiscs.hpp"
#include "beebium/server/BlankHardDiscSubcommands.hpp"
#include "beebium/server/SystemDirectories.hpp"
#include "test_env.hpp"
#include "test_temp_paths.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using beebium::CreateBlankDiscErrorKind;
using beebium::test::ScopedEnv;
using beebium::test::ScopedTempDir;
using namespace beebium::server;

namespace {

const fs::path kCommittedDirpath = BEEBIUM_BLANK_HARD_DISCS_DIR;
const std::string k10Mb = "Acorn ADFS 10 MB";

std::vector<char> read_bytes(const fs::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write_text(const fs::path& filepath, const std::string& text) {
    std::ofstream(filepath, std::ios::binary) << text;
}

std::vector<char*> argv_of(std::vector<std::string>& args) {
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    return argv;
}

// Run a subcommand with the given arguments after its name, capturing stdout.
template <typename Command>
int run(std::vector<std::string> args, OutputFormat format, std::string& output) {
    args.insert(args.begin(), {"beebium", std::string(Command{}.name())});
    auto argv = argv_of(args);
    GlobalConfig global;
    global.subcommand_name = std::string(Command{}.name());
    global.subcommand_argv_start = 2;
    global.output_format = format;
    std::ostringstream capture;
    auto* previous = std::cout.rdbuf(capture.rdbuf());
    int code = Command{}.invoke(static_cast<int>(args.size()), argv.data(), global);
    std::cout.rdbuf(previous);
    output = capture.str();
    return code;
}

using ListCommand = ListBlankHardDiscsSubcommand<beebium::ModelB>;
using CreateCommand = CreateHardDiscSubcommand<beebium::ModelB>;

// The committed templates as the servers' blank-hard-discs directory.
struct ServersDir {
    ScopedTempDir servers{"beebium-servers-"};
    ScopedEnv env;
    ServersDir()
        : env("BEEBIUM_SERVERS_DIRPATH", (fs::create_directory_symlink(
                                              kCommittedDirpath, servers / "blank-hard-discs"),
                                          servers.path().string())) {}
};

}  // namespace

TEST_CASE("The committed blank hard discs list in label order with their inflated sizes",
          "[blank-hard-discs]") {
    const auto discs = beebium::list_blank_hard_discs(kCommittedDirpath);
    REQUIRE(discs.size() == 3);
    CHECK(discs[0].label == "Acorn ADFS 10 MB");
    CHECK(discs[1].label == "Acorn ADFS 20 MB");
    CHECK(discs[2].label == "Acorn ADFS 30 MB");
    // 296 cylinders x 4 heads x 33 sectors of 256 bytes, and the larger pair.
    CHECK(discs[0].size_bytes == 10002432);
    CHECK(discs[1].size_bytes == 20004864);
    CHECK(discs[2].size_bytes == 30007296);
    CHECK(discs[0].dsc_filepath.filename() == "Acorn ADFS 10 MB.dsc");
}

TEST_CASE("A template needs both its image and its .dsc", "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-blank-hard-discs-"};
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dat.gz"), dir / "Whole.dat.gz");
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dsc"), dir / "Whole.dsc");
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dat.gz"), dir / "No geometry.dat.gz");
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dsc"), dir / "No image.dsc");
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dat.gz"), dir / ".hidden.dat.gz");
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dsc"), dir / ".hidden.dsc");
    write_text(dir / "README.txt", "not a disc");

    const auto discs = beebium::list_blank_hard_discs(dir.path());
    REQUIRE(discs.size() == 1);
    CHECK(discs[0].label == "Whole");
}

TEST_CASE("No directory means no blank hard discs", "[blank-hard-discs]") {
    CHECK(beebium::list_blank_hard_discs(std::nullopt).empty());
}

TEST_CASE("create_blank_hard_disc inflates the image and copies the .dsc beside it",
          "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    auto result = beebium::create_blank_hard_disc(kCommittedDirpath, k10Mb, dir / "work", false);
    REQUIRE(result);
    CHECK(result.created_filepath == fs::absolute(dir / "work.dat"));
    CHECK(fs::file_size(dir / "work.dat") == 10002432);
    CHECK(read_bytes(dir / "work.dsc") == read_bytes(kCommittedDirpath / (k10Mb + ".dsc")));
}

TEST_CASE("create_blank_hard_disc takes a .dat destination in any case", "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    auto result = beebium::create_blank_hard_disc(kCommittedDirpath, k10Mb, dir / "work.DAT", false);
    REQUIRE(result);
    CHECK(fs::exists(dir / "work.DAT"));
    CHECK(fs::exists(dir / "work.dsc"));
}

TEST_CASE("create_blank_hard_disc refuses a destination with another extension",
          "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    auto result = beebium::create_blank_hard_disc(kCommittedDirpath, k10Mb, dir / "work.adl", false);
    CHECK(result.kind == CreateBlankDiscErrorKind::WrongExtension);
    CHECK(result.error.find("must end in .dat") != std::string::npos);
    CHECK(fs::is_empty(dir.path()));
}

TEST_CASE("create_blank_hard_disc refuses an existing .dat or .dsc unless overwriting",
          "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    SECTION("an existing .dat") { write_text(dir / "work.dat", "mine"); }
    SECTION("an existing .dsc") { write_text(dir / "work.dsc", "mine"); }

    auto refused = beebium::create_blank_hard_disc(kCommittedDirpath, k10Mb, dir / "work", false);
    CHECK(refused.kind == CreateBlankDiscErrorKind::DestinationExists);
    CHECK(refused.error.find("already exists") != std::string::npos);

    auto replaced = beebium::create_blank_hard_disc(kCommittedDirpath, k10Mb, dir / "work", true);
    REQUIRE(replaced);
    CHECK(fs::file_size(dir / "work.dat") == 10002432);
    CHECK(fs::file_size(dir / "work.dsc") == 22);
}

TEST_CASE("create_blank_hard_disc errors on an unknown label", "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    auto result = beebium::create_blank_hard_disc(kCommittedDirpath, "Acorn ADFS 99 MB",
                                                  dir / "work", false);
    CHECK(result.kind == CreateBlankDiscErrorKind::UnknownLabel);
    CHECK(result.error == "no blank hard disc named 'Acorn ADFS 99 MB'");
}

TEST_CASE("create_blank_hard_disc refuses a directory as its destination", "[blank-hard-discs]") {
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    auto result = beebium::create_blank_hard_disc(kCommittedDirpath, k10Mb, dir.path(), false);
    CHECK(result.kind == CreateBlankDiscErrorKind::DestinationExists);
}

TEST_CASE("A template whose image does not inflate is a read failure", "[blank-hard-discs]") {
    ScopedTempDir templates{"beebium-blank-hard-discs-"};
    ScopedTempDir dir{"beebium-new-hard-disc-"};
    // A gzip trailer's size, but a broken stream before it.
    write_text(templates / "Broken.dat.gz", std::string("\x1f\x8b\x08\x00garbage-garbage", 19) +
                                                std::string("\x00\x10\x00\x00", 4));
    fs::copy_file(kCommittedDirpath / (k10Mb + ".dsc"), templates / "Broken.dsc");
    auto result = beebium::create_blank_hard_disc(templates.path(), "Broken", dir / "work", false);
    CHECK(result.kind == CreateBlankDiscErrorKind::WriteFailed);
    CHECK(result.error.find("cannot read blank hard disc") != std::string::npos);
    CHECK_FALSE(fs::exists(dir / "work.dat"));
}

TEST_CASE("The blank hard discs directory is found under BEEBIUM_SERVERS_DIRPATH",
          "[blank-hard-discs]") {
    ScopedTempDir servers{"beebium-servers-"};
    fs::create_directory(servers / "blank-hard-discs");
    ScopedEnv env("BEEBIUM_SERVERS_DIRPATH", servers.path().string());

    auto dirpath = find_blank_hard_discs_dirpath();
    REQUIRE(dirpath);
    CHECK(*dirpath == servers / "blank-hard-discs");
}

TEST_CASE("list-blank-hard-discs lists the templates as TSV", "[blank-hard-discs][cli]") {
    ServersDir servers;
    std::string output;
    REQUIRE(run<ListCommand>({}, OutputFormat::Tsv, output) == ExitCode::OK);
    CHECK(output ==
          "label\tsize_bytes\n"
          "Acorn ADFS 10 MB\t10002432\n"
          "Acorn ADFS 20 MB\t20004864\n"
          "Acorn ADFS 30 MB\t30007296\n");
}

TEST_CASE("create-hard-disc makes a disc and prints the new .dat's path",
          "[blank-hard-discs][cli]") {
    ServersDir servers;
    ScopedTempDir out{"beebium-hard-disc-out-"};

    std::string output;
    REQUIRE(run<CreateCommand>({k10Mb, (out / "work").string()}, OutputFormat::Tsv, output) ==
            ExitCode::OK);
    CHECK(output == fs::absolute(out / "work.dat").string() + "\n");
    CHECK(fs::file_size(out / "work.dat") == 10002432);
    CHECK(fs::exists(out / "work.dsc"));

    CHECK(run<CreateCommand>({k10Mb, (out / "work.dat").string()}, OutputFormat::Tsv, output) ==
          ExitCode::CANTCREAT);
    CHECK(run<CreateCommand>({k10Mb, (out / "work.dat").string(), "--overwrite"},
                             OutputFormat::Tsv, output) == ExitCode::OK);
}

TEST_CASE("create-hard-disc rejects an unknown label, a wrong extension and missing arguments",
          "[blank-hard-discs][cli]") {
    ServersDir servers;
    ScopedTempDir out{"beebium-hard-disc-out-"};

    std::string output;
    CHECK(run<CreateCommand>({"No Such Disc", (out / "a.dat").string()}, OutputFormat::Tsv,
                             output) == ExitCode::NOINPUT);
    CHECK(run<CreateCommand>({k10Mb, (out / "a.adl").string()}, OutputFormat::Tsv, output) ==
          ExitCode::USAGE);
    CHECK(fs::is_empty(out.path()));
    CHECK(run<CreateCommand>({k10Mb}, OutputFormat::Tsv, output) == ExitCode::USAGE);
    CHECK(run<CreateCommand>({k10Mb, "a", "b"}, OutputFormat::Tsv, output) == ExitCode::USAGE);
    CHECK(run<CreateCommand>({k10Mb, "a", "--bogus"}, OutputFormat::Tsv, output) ==
          ExitCode::USAGE);
}
