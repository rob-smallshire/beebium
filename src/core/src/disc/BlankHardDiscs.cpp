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

#include "beebium/disc/BlankHardDiscs.hpp"

#include "../cassette/Inflate.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

namespace beebium {

namespace {

constexpr const char* kImageSuffix = ".dat.gz";

bool ends_with(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::optional<std::vector<uint8_t>> read_bytes(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    if (!in.is_open()) return std::nullopt;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return bytes;
}

// A gzip member's last four bytes give its inflated size, modulo 2^32.
std::optional<std::uintmax_t> inflated_size(const std::filesystem::path& gzip_filepath) {
    std::ifstream in(gzip_filepath, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return std::nullopt;
    const auto end = static_cast<std::streamoff>(in.tellg());
    if (end < 18) return std::nullopt;  // header and trailer at the least
    in.seekg(end - 4);
    unsigned char trailer[4];
    if (!in.read(reinterpret_cast<char*>(trailer), 4)) return std::nullopt;
    return std::uintmax_t{trailer[0]} | std::uintmax_t{trailer[1]} << 8 |
           std::uintmax_t{trailer[2]} << 16 | std::uintmax_t{trailer[3]} << 24;
}

bool write_bytes(const std::filesystem::path& filepath, const std::vector<uint8_t>& bytes) {
    std::ofstream out(filepath, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    return static_cast<bool>(out);
}

CreateBlankDiscResult failed(CreateBlankDiscErrorKind kind, std::string error) {
    CreateBlankDiscResult result;
    result.kind = kind;
    result.error = std::move(error);
    return result;
}

}  // namespace

std::vector<BlankHardDiscTemplate> list_blank_hard_discs(
    const std::optional<std::filesystem::path>& dirpath) {
    std::vector<BlankHardDiscTemplate> discs;
    if (!dirpath) return discs;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(*dirpath, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const auto filename = entry.path().filename().string();
        if (filename.empty() || filename.front() == '.' || !ends_with(filename, kImageSuffix)) {
            continue;
        }
        const auto label = filename.substr(0, filename.size() - std::string(kImageSuffix).size());
        if (label.empty()) continue;
        const auto dsc_filepath = *dirpath / (label + ".dsc");
        if (!std::filesystem::is_regular_file(dsc_filepath, ec)) continue;
        const auto size_bytes = inflated_size(entry.path());
        if (!size_bytes) continue;
        discs.push_back({label, entry.path(), dsc_filepath, *size_bytes});
    }
    std::sort(discs.begin(), discs.end(),
              [](const BlankHardDiscTemplate& a, const BlankHardDiscTemplate& b) {
                  return a.label < b.label;
              });
    return discs;
}

std::optional<BlankHardDiscTemplate> find_blank_hard_disc(
    const std::optional<std::filesystem::path>& dirpath, const std::string& label) {
    for (auto& disc : list_blank_hard_discs(dirpath)) {
        if (disc.label == label) return std::move(disc);
    }
    return std::nullopt;
}

CreateBlankDiscResult create_blank_hard_disc(const std::optional<std::filesystem::path>& dirpath,
                                             const std::string& label,
                                             const std::filesystem::path& destination_filepath,
                                             bool overwrite) {
    const auto disc = find_blank_hard_disc(dirpath, label);
    if (!disc) {
        return failed(CreateBlankDiscErrorKind::UnknownLabel,
                      "no blank hard disc named '" + label + "'");
    }
    if (destination_filepath.empty()) {
        return failed(CreateBlankDiscErrorKind::WriteFailed, "no destination given");
    }

    std::error_code ec;
    if (std::filesystem::is_directory(destination_filepath, ec)) {
        return failed(CreateBlankDiscErrorKind::DestinationExists,
                      "destination is a directory: " + destination_filepath.string());
    }
    auto dat_filepath = destination_filepath;
    if (!dat_filepath.has_extension()) {
        dat_filepath += ".dat";
    } else if (lower_case_extension(dat_filepath) != ".dat") {
        return failed(CreateBlankDiscErrorKind::WrongExtension,
                      "destination must end in .dat: " + destination_filepath.string());
    }
    auto dsc_filepath = dat_filepath;
    dsc_filepath.replace_extension(".dsc");

    for (const auto& filepath : {dat_filepath, dsc_filepath}) {
        const auto status = std::filesystem::status(filepath, ec);
        if (std::filesystem::is_directory(status)) {
            return failed(CreateBlankDiscErrorKind::DestinationExists,
                          "destination is a directory: " + filepath.string());
        }
        if (std::filesystem::exists(status) && !overwrite) {
            return failed(CreateBlankDiscErrorKind::DestinationExists,
                          "destination already exists: " + filepath.string());
        }
    }

    const auto compressed = read_bytes(disc->image_filepath);
    const auto dsc = read_bytes(disc->dsc_filepath);
    std::optional<std::vector<uint8_t>> image;
    if (compressed) image = cassette_detail::inflate_all(*compressed, cassette_detail::Container::Gzip);
    if (!image || image->size() != disc->size_bytes || !dsc) {
        return failed(CreateBlankDiscErrorKind::WriteFailed,
                      "cannot read blank hard disc: " + disc->image_filepath.string());
    }

    if (!write_bytes(dat_filepath, *image)) {
        std::filesystem::remove(dat_filepath, ec);
        return failed(CreateBlankDiscErrorKind::WriteFailed,
                      "cannot write " + dat_filepath.string());
    }
    if (!write_bytes(dsc_filepath, *dsc)) {
        std::filesystem::remove(dat_filepath, ec);
        std::filesystem::remove(dsc_filepath, ec);
        return failed(CreateBlankDiscErrorKind::WriteFailed,
                      "cannot write " + dsc_filepath.string());
    }

    CreateBlankDiscResult result;
    result.created_filepath = std::filesystem::absolute(dat_filepath, ec);
    if (ec) result.created_filepath = dat_filepath;
    return result;
}

}  // namespace beebium
