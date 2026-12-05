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

// Unit tests for write_frame_png, the one path behind capture-screenshot and a
// saved machine's thumbnail.png: a progressive frame is written at twice its
// scanline count, as the clients show it (client specification 6.2), so it
// comes out the same size as an interlaced frame of the same picture (#333).

#include <catch2/catch_test_macros.hpp>

#include <beebium/FrameBuffer.hpp>
#include <beebium/server/FramePng.hpp>

#include "test_temp_paths.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using beebium::FrameBuffer;
using beebium::FrameMetadata;
using beebium::server::write_frame_png;
using beebium::test::ScopedTempDir;

namespace {

constexpr std::uint32_t WHITE = 0xFFFFFFFFu;  // opaque white (BGRA)
constexpr std::uint32_t BLACK = 0xFF000000u;  // opaque black (BGRA)
constexpr std::uint32_t FRAME_WIDTH = 640;
constexpr std::uint32_t PROGRESSIVE_LINES = 256;
constexpr std::uint32_t BORDER = 20;

// The same picture for both kinds of frame: a white block in a black field,
// placed by picture line, so line L of the progressive frame is lines 2L and
// 2L+1 of the interlaced one.
bool picture_is_white(std::uint32_t x, std::uint32_t picture_line) {
    return x >= 40 && x < 200 && picture_line >= 16 && picture_line < 64;
}

// Publishes a frame of the picture into `frame_buffer`: 256 lines progressive,
// or 512 lines interlaced (two fields composited, as FrameRenderer does).
void publish_picture(FrameBuffer& frame_buffer, bool interlaced) {
    const std::uint32_t lines = interlaced ? 2 * PROGRESSIVE_LINES : PROGRESSIVE_LINES;
    for (std::uint32_t y = 0; y < lines; ++y) {
        const std::uint32_t picture_line = interlaced ? y / 2 : y;
        for (std::uint32_t x = 0; x < FRAME_WIDTH; ++x) {
            frame_buffer.write_pixel(x, y, picture_is_white(x, picture_line) ? WHITE : BLACK);
        }
    }
    FrameMetadata metadata;
    metadata.width = FRAME_WIDTH;
    metadata.height = lines;
    metadata.interlaced = interlaced;
    metadata.display_width = FRAME_WIDTH;
    metadata.display_height = lines;  // as FrameRenderer sets it at swap time
    frame_buffer.swap(metadata);
}

std::string read_bytes(const std::filesystem::path& filepath) {
    std::ifstream stream(filepath, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

// A big-endian 32-bit field of the PNG's IHDR chunk: width at 16, height at 20.
std::uint32_t ihdr_field(const std::string& png, std::size_t offset) {
    REQUIRE(png.size() >= offset + 4);
    REQUIRE(png.compare(12, 4, "IHDR") == 0);
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8) | static_cast<std::uint8_t>(png[offset + i]);
    }
    return value;
}

struct PngSize {
    std::uint32_t width;
    std::uint32_t height;
};

PngSize png_size(const std::string& png) {
    return PngSize{ihdr_field(png, 16), ihdr_field(png, 20)};
}

std::string capture(bool interlaced, bool crop_auto, const ScopedTempDir& temp_dir) {
    FrameBuffer frame_buffer;
    publish_picture(frame_buffer, interlaced);
    const std::filesystem::path png_filepath =
        temp_dir.path() / (std::string(interlaced ? "interlaced" : "progressive") +
                           (crop_auto ? "-auto" : "-none") + ".png");
    REQUIRE(write_frame_png(frame_buffer, png_filepath, BORDER, crop_auto));
    return read_bytes(png_filepath);
}

}  // namespace

TEST_CASE("write_frame_png doubles a progressive frame to 552 lines with border 20 (crop none)",
          "[frame_png]") {
    ScopedTempDir temp_dir("beebium-frame-png");
    const PngSize size = png_size(capture(false, false, temp_dir));
    CHECK(size.width == 680);
    CHECK(size.height == 552);
}

TEST_CASE("write_frame_png doubles a progressive frame to 552 lines with border 20 (crop auto)",
          "[frame_png]") {
    ScopedTempDir temp_dir("beebium-frame-png");
    const PngSize size = png_size(capture(false, true, temp_dir));
    CHECK(size.width == 680);
    CHECK(size.height == 552);
}

TEST_CASE("write_frame_png leaves an interlaced frame at its own 512 lines plus border",
          "[frame_png]") {
    ScopedTempDir temp_dir("beebium-frame-png");
    for (const bool crop_auto : {false, true}) {
        const PngSize size = png_size(capture(true, crop_auto, temp_dir));
        CHECK(size.width == 680);
        CHECK(size.height == 552);
    }
}

TEST_CASE("write_frame_png writes progressive and interlaced frames of one picture at one size",
          "[frame_png]") {
    ScopedTempDir temp_dir("beebium-frame-png");
    for (const bool crop_auto : {false, true}) {
        const PngSize progressive = png_size(capture(false, crop_auto, temp_dir));
        const PngSize interlaced = png_size(capture(true, crop_auto, temp_dir));
        CHECK(progressive.width == interlaced.width);
        CHECK(progressive.height == interlaced.height);
    }
}

TEST_CASE("write_frame_png replicates progressive rows into the interlaced picture (crop none)",
          "[frame_png]") {
    // Nearest-neighbour row doubling of the progressive frame is exactly the
    // interlaced frame of the same picture, so the two PNGs are the same bytes.
    ScopedTempDir temp_dir("beebium-frame-png");
    CHECK(capture(false, false, temp_dir) == capture(true, false, temp_dir));
}
