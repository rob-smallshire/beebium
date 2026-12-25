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

#include "beebium/disc/formats/HfeFormatHandler.hpp"
#include "beebium/disc/DiscImageFile.hpp"
#include "beebium/disc/IbmDiscFormat.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace beebium {

using namespace ibm_disc_format;

// HFE header signatures
static constexpr char k_hfe_v1_sig[] = "HXCPICFE";
static constexpr char k_hfe_v3_sig[] = "HXCHFEV3";
static constexpr size_t k_sig_len = 8;

// HFE header offsets
static constexpr size_t k_hdr_revision = 8;         // 1 byte
static constexpr size_t k_hdr_num_tracks = 9;        // 1 byte
static constexpr size_t k_hdr_num_sides = 10;        // 1 byte
static constexpr size_t k_hdr_track_list_offset = 18; // 2 bytes LE (in 512-byte blocks)

// HFE v3 opcodes (values after bit-flip)
static constexpr uint8_t k_v3_opcode_mask = 0xF0;
static constexpr uint8_t k_v3_nop = 0xF0;
static constexpr uint8_t k_v3_setindex = 0xF1;
static constexpr uint8_t k_v3_setbitrate = 0xF2;
static constexpr uint8_t k_v3_skipbits = 0xF3;
static constexpr uint8_t k_v3_rand = 0xF4;

// Format metadata layout:
// Bytes 0-511: track LUT (copied from file)
// Byte 512: version (1 or 3)
static constexpr size_t k_metadata_size = 513;
static constexpr size_t k_metadata_version_offset = 512;

// Reverse the bits in a byte (HFE stores all data bit-reversed).
static constexpr uint8_t byte_flip(uint8_t b) {
    b = static_cast<uint8_t>(((b & 0xF0) >> 4) | ((b & 0x0F) << 4));
    b = static_cast<uint8_t>(((b & 0xCC) >> 2) | ((b & 0x33) << 2));
    b = static_cast<uint8_t>(((b & 0xAA) >> 1) | ((b & 0x55) << 1));
    return b;
}

// Read a 16-bit little-endian value from a byte buffer.
static uint16_t read_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

// Check if a flipped byte is a v3 opcode.
static bool is_v3_opcode(uint8_t flipped_byte) {
    return (flipped_byte & k_v3_opcode_mask) == k_v3_opcode_mask;
}

// Where byte `index` of one side of a track is, from the track's start. A track
// is stored in whole 512-byte blocks, 256 bytes of side 0 then 256 of side 1,
// so side 1's end can lie past the length the track list gives: that length
// counts both sides' bytes without the gap a part-filled last block leaves.
static constexpr size_t side_byte_offset(size_t index, bool upper_side) {
    return index / 256 * 512 + (upper_side ? 256 : 0) + index % 256;
}

// The data of one side of a track, from the image's bytes from the track's
// start on. A byte past the end of the image is zero.
static std::vector<uint8_t> deinterleave_side(std::span<const uint8_t> from_track_start,
                                              size_t track_byte_length, bool upper_side) {
    std::vector<uint8_t> result(track_byte_length / 2);
    for (size_t i = 0; i < result.size(); ++i) {
        const size_t offset = side_byte_offset(i, upper_side);
        if (offset < from_track_start.size()) result[i] = from_track_start[offset];
    }
    return result;
}

// Decode HFE side data (bit-flipped bytes) into pulse words.
// Handles v3 opcodes if is_v3 is true.
static void decode_hfe_to_pulses(DiscTrack& track,
                                   const std::vector<uint8_t>& side_data,
                                   bool is_v3) {
    uint32_t pulse_index = 0;
    uint32_t bit_index = 0;
    uint32_t current_pulse = 0;

    size_t i = 0;
    while (i < side_data.size() && pulse_index < k_max_pulse_positions_per_track) {
        uint8_t flipped = byte_flip(side_data[i]);

        if (is_v3 && is_v3_opcode(flipped)) {
            switch (flipped) {
                case k_v3_nop:
                    ++i;
                    break;
                case k_v3_setindex:
                    ++i;
                    break;
                case k_v3_setbitrate:
                    i += 2;  // Skip opcode + bitrate byte
                    break;
                case k_v3_skipbits: {
                    if (i + 2 >= side_data.size()) { i = side_data.size(); break; }
                    uint8_t count = byte_flip(side_data[i + 1]);
                    uint8_t data_byte = byte_flip(side_data[i + 2]);
                    // Only the top 'count' bits are valid
                    for (uint8_t b = 0; b < count && b < 8; ++b) {
                        current_pulse <<= 1;
                        if (data_byte & (0x80 >> b)) {
                            current_pulse |= 1;
                        }
                        ++bit_index;
                        if (bit_index == 32) {
                            track.pulses()[pulse_index++] = current_pulse;
                            current_pulse = 0;
                            bit_index = 0;
                            if (pulse_index >= k_max_pulse_positions_per_track) break;
                        }
                    }
                    i += 3;
                    break;
                }
                case k_v3_rand:
                    // Weak bits: store as all zeros (no flux)
                    for (int b = 0; b < 8; ++b) {
                        current_pulse <<= 1;
                        ++bit_index;
                        if (bit_index == 32) {
                            track.pulses()[pulse_index++] = current_pulse;
                            current_pulse = 0;
                            bit_index = 0;
                            if (pulse_index >= k_max_pulse_positions_per_track) break;
                        }
                    }
                    ++i;
                    break;
                default:
                    ++i;  // Unknown opcode, skip
                    break;
            }
        } else {
            // Normal data byte: 8 flux bits
            for (int b = 7; b >= 0; --b) {
                current_pulse <<= 1;
                if (flipped & (1 << b)) {
                    current_pulse |= 1;
                }
                ++bit_index;
                if (bit_index == 32) {
                    track.pulses()[pulse_index++] = current_pulse;
                    current_pulse = 0;
                    bit_index = 0;
                    if (pulse_index >= k_max_pulse_positions_per_track) break;
                }
            }
            ++i;
        }
    }

    // Flush any remaining bits
    if (bit_index > 0 && pulse_index < k_max_pulse_positions_per_track) {
        current_pulse <<= (32 - bit_index);
        track.pulses()[pulse_index++] = current_pulse;
    }

    track.set_length(pulse_index);
}

// Encode pulse words into HFE side data (bit-flipped bytes) for write-back.
// Returns v3-format data with opcodes.
static std::vector<uint8_t> encode_pulses_to_hfe_v3(const DiscTrack& track) {
    std::vector<uint8_t> result;
    // Header: setindex + setbitrate + 72 (250kbps)
    result.push_back(byte_flip(k_v3_setindex));
    result.push_back(byte_flip(k_v3_setbitrate));
    result.push_back(byte_flip(72));

    uint32_t length = track.length();
    for (uint32_t i = 0; i < length; ++i) {
        uint32_t pulse = track.read_pulses(i);

        if (pulse == 0) {
            // Zero pulse = weak bits -> 4 rand opcodes (one per byte = 8 bits x 4 = 32 bits)
            for (int j = 0; j < 4; ++j) {
                result.push_back(byte_flip(k_v3_rand));
            }
        } else {
            // Convert 32-bit pulse word to 4 bytes (MSB first)
            for (int j = 3; j >= 0; --j) {
                uint8_t byte_val = static_cast<uint8_t>((pulse >> (j * 8)) & 0xFF);
                uint8_t flipped = byte_flip(byte_val);
                // Check if the flipped byte accidentally looks like an opcode
                if (is_v3_opcode(byte_flip(flipped))) {
                    // Replace with rand to avoid opcode collision
                    result.push_back(byte_flip(k_v3_rand));
                } else {
                    result.push_back(flipped);
                }
            }
        }
    }

    return result;
}

// Encode pulse words into HFE v1 side data, which is the flux bits and nothing
// else. It has no opcode for weak bits: they are written, as they are held and
// loaded, as no flux.
static std::vector<uint8_t> encode_pulses_to_hfe_v1(const DiscTrack& track) {
    std::vector<uint8_t> result;
    for (uint32_t i = 0; i < track.length(); ++i) {
        const uint32_t pulse = track.read_pulses(i);
        for (int shift = 24; shift >= 0; shift -= 8) {
            result.push_back(byte_flip(static_cast<uint8_t>(pulse >> shift)));
        }
    }
    return result;
}

// Write one side of a track in place, leaving the other side's bytes alone.
static void write_side(std::fstream& file, size_t track_file_offset, bool upper_side,
                       const std::vector<uint8_t>& data) {
    for (size_t i = 0; i < data.size(); i += 256) {
        file.seekp(static_cast<std::streamoff>(track_file_offset + side_byte_offset(i, upper_side)));
        file.write(reinterpret_cast<const char*>(data.data() + i),
                   static_cast<std::streamsize>(std::min<size_t>(256, data.size() - i)));
    }
}

// Write-back callback for HFE format.
static std::optional<std::string> hfe_write_track_callback(Disc& disc, bool upper_side,
                                                           uint32_t track_number) {
    auto metadata = disc.format_metadata();
    if (metadata.size() < k_metadata_size) return "the image has no track list";

    // Look up track offset and length from LUT
    const auto no_room = [&] {
        return "the image has no room for track " + std::to_string(track_number);
    };
    size_t lut_entry = track_number * 4;
    if (lut_entry + 4 > 512) return no_room();

    uint16_t block_offset = read_le16(metadata.data() + lut_entry);
    uint16_t byte_length = read_le16(metadata.data() + lut_entry + 2);
    size_t track_file_offset = static_cast<size_t>(block_offset) * 512;

    if (byte_length == 0) return no_room();

    // In the image's own version: a v1 reader would take v3's opcodes for flux.
    const DiscTrack& track = disc.track(upper_side, track_number);
    auto side_data = metadata[k_metadata_version_offset] == 3 ? encode_pulses_to_hfe_v3(track)
                                                              : encode_pulses_to_hfe_v1(track);
    side_data.resize(byte_length / 2, 0);  // the room the track has

    return update_disc_image(disc.source_filepath(), [&](std::fstream& file) {
        write_side(file, track_file_offset, upper_side, side_data);
    });
}

std::string_view HfeFormatHandler::format_name() const {
    return "HFE (HxC Floppy Emulator)";
}

std::string_view HfeFormatHandler::format_description() const {
    return "HxC Floppy Emulator flux-level disc image";
}

std::vector<std::string_view> HfeFormatHandler::file_extensions() const {
    return {".hfe"};
}

FormatDetectionResult HfeFormatHandler::detect(std::span<const uint8_t> file_data,
                                                 std::string_view extension) const {
    if (file_data.size() < 512) return {};

    // Check magic signature (highest priority, ignores extension)
    bool is_v1 = std::memcmp(file_data.data(), k_hfe_v1_sig, k_sig_len) == 0;
    bool is_v3 = std::memcmp(file_data.data(), k_hfe_v3_sig, k_sig_len) == 0;

    if (is_v1 || is_v3) {
        // Validate revision
        if (file_data[k_hdr_revision] != 0) return {};

        return {true, 100, is_v3 ? "HFE v3" : "HFE v1"};
    }

    // Extension-only match with low confidence (file might be HFE but header check failed)
    if (extension == ".hfe") {
        return {true, 30, "HFE (unverified)"};
    }

    return {};
}

DiscLoadResult HfeFormatHandler::load(std::span<const uint8_t> file_data,
                                        const std::filesystem::path& source_filepath) const {
    if (file_data.size() < 512) {
        return {nullptr, "HFE file too small for header"};
    }

    // Validate signature
    bool is_v1 = std::memcmp(file_data.data(), k_hfe_v1_sig, k_sig_len) == 0;
    bool is_v3 = std::memcmp(file_data.data(), k_hfe_v3_sig, k_sig_len) == 0;

    if (!is_v1 && !is_v3) {
        return {nullptr, "Not a valid HFE file: unrecognised signature"};
    }

    if (file_data[k_hdr_revision] != 0) {
        return {nullptr, "Unsupported HFE revision: " + std::to_string(file_data[k_hdr_revision])};
    }

    uint8_t num_tracks = file_data[k_hdr_num_tracks];
    uint8_t num_sides = file_data[k_hdr_num_sides];

    if (num_sides < 1 || num_sides > 2) {
        return {nullptr, "Invalid HFE side count: " + std::to_string(num_sides)};
    }
    if (num_tracks == 0 || num_tracks > 84) {
        return {nullptr, "Invalid HFE track count: " + std::to_string(num_tracks)};
    }

    uint16_t lut_block = read_le16(file_data.data() + k_hdr_track_list_offset);
    size_t lut_offset = static_cast<size_t>(lut_block) * 512;

    if (lut_offset + 512 > file_data.size()) {
        return {nullptr, "HFE track list offset beyond end of file"};
    }

    // Create disc
    auto disc = std::make_unique<Disc>();
    disc->set_name(source_filepath.filename().string());
    disc->set_double_sided(num_sides == 2);
    disc->set_source_filepath(source_filepath);
    disc->set_format_name(is_v3 ? "HFE v3" : "HFE v1");

    // Store format metadata: 512-byte LUT + 1-byte version
    disc->allocate_format_metadata(k_metadata_size);
    auto metadata = disc->format_metadata();
    std::memcpy(metadata.data(), file_data.data() + lut_offset, 512);
    metadata[k_metadata_version_offset] = is_v3 ? 3 : 1;

    // Check write protection
    std::error_code ec;
    auto perms = std::filesystem::status(source_filepath, ec).permissions();
    if (!ec && (perms & std::filesystem::perms::owner_write) == std::filesystem::perms::none) {
        disc->set_write_protected(true);
    }

    // Load each track
    for (uint8_t t = 0; t < num_tracks; ++t) {
        size_t entry_offset = t * 4;
        uint16_t block_offset = read_le16(metadata.data() + entry_offset);
        uint16_t byte_length = read_le16(metadata.data() + entry_offset + 2);

        size_t track_file_offset = static_cast<size_t>(block_offset) * 512;

        if (track_file_offset + byte_length > file_data.size()) continue;
        if (byte_length == 0) continue;

        const auto from_track_start = file_data.subspan(track_file_offset);

        for (uint8_t s = 0; s < num_sides; ++s) {
            bool upper_side = (s == 1);
            auto side_data = deinterleave_side(from_track_start, byte_length, upper_side);
            decode_hfe_to_pulses(disc->track(upper_side, t), side_data, is_v3);
        }
    }

    // Set write-back callback
    if (!disc->is_write_protected()) {
        disc->set_write_track_callback(hfe_write_track_callback);
    }

    return {std::move(disc), ""};
}

bool HfeFormatHandler::supports_write() const {
    return true;
}

} // namespace beebium
