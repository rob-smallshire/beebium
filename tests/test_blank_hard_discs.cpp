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
// one into place beside a copy of its .dsc, and the extension and overwrite
// rules.

#include <catch2/catch_test_macros.hpp>

#include "beebium/disc/BlankHardDiscs.hpp"
#include "test_temp_paths.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using beebium::CreateBlankDiscErrorKind;
using beebium::test::ScopedTempDir;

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
