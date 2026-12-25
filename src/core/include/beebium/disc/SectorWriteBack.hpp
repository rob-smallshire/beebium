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

#pragma once

#include "Disc.hpp"
#include "DiscImageFile.hpp"
#include "TrackDecoder.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace beebium {

inline constexpr size_t k_image_sector_size = 256;

// Write a track back to a sector image: one holding nothing but 256-byte
// sectors, `sectors_per_track` to a track, this track's from `track_offset`
// on. Returns why the track was not written, or nullopt when it was.
//
// A sector is stored only if it decoded cleanly: a trustworthy ID, so that the
// file offset is right, and a whole data field with a good CRC. Any other
// leaves the image's bytes as they are, never overwritten with corrupt data or
// padding the guest did not write (#88). A track with no sector to store is a
// failure, for the image then holds nothing of what the guest wrote (#391).
inline std::optional<std::string> write_back_sectors(const Disc& disc, bool upper_side,
                                                     uint32_t track_number,
                                                     uint8_t sectors_per_track,
                                                     size_t track_offset) {
    using SectorData = std::array<uint8_t, k_image_sector_size>;
    const TrackDecoder decoder(disc.track(upper_side, track_number));
    std::vector<std::pair<size_t, SectorData>> storable;  // by offset in the file
    for (const auto& sector : decoder.find_sectors()) {
        if (sector.sector >= sectors_per_track || sector.has_header_crc_error ||
            !sector.has_data_field || sector.has_data_crc_error) {
            continue;
        }
        SectorData data{};
        if (decoder.read_sector_data(sector, data) != data.size()) continue;
        storable.emplace_back(track_offset + sector.sector * k_image_sector_size, data);
    }
    if (storable.empty()) {
        return "the contents of track " + std::to_string(track_number) +
               (disc.is_double_sided() ? " on side " + std::to_string(upper_side ? 1 : 0) : "") +
               " cannot be stored in this image format";
    }
    return update_disc_image(disc.source_filepath(), [&](std::fstream& file) {
        for (const auto& [offset, data] : storable) {
            file.seekp(static_cast<std::streamoff>(offset));
            file.write(reinterpret_cast<const char*>(data.data()),
                       static_cast<std::streamsize>(data.size()));
        }
    });
}

}  // namespace beebium
