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

// Reading the library's sidecar manifests (#321, docs/library-manifest.md),
// and what the server knows of a machine for judging items against it.
//
// A library directory holds payloads with a sidecar `<id>.json` beside each
// `<id>.<ext>`. A payload with no sidecar is not an item and is passed over
// in silence. A sidecar that cannot be an item -- it does not parse, a
// required field is missing, its `requires` names a key the kind does not
// have, or its `sha1` is not its payload's -- is not listed, and is reported
// once, as a sentence, on the stream given.

#ifndef BEEBIUM_SERVER_LIBRARY_LOADER_HPP
#define BEEBIUM_SERVER_LIBRARY_LOADER_HPP

#include "beebium/MachineModels.hpp"
#include "beebium/PlatformUtils.hpp"
#include "beebium/Sha1.hpp"
#include "beebium/cassette/TapeImage.hpp"
#include "beebium/library/Library.hpp"
#include "beebium/server/DfsRomManifest.hpp"
#include "beebium/server/ResourcePaths.hpp"
#include "beebium/server/RomPaths.hpp"
#include "beebium/server/SystemDirectories.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace beebium::server {

// The floppy disc library: the bundled discs' directory beside the servers
// (discs/library/).
inline constexpr std::string_view FLOPPY_LIBRARY_DIRNAME = "discs/library";

inline std::optional<std::filesystem::path> find_floppy_library_dirpath() {
    return find_system_dirpath(FLOPPY_LIBRARY_DIRNAME);
}

// Where this user's working copies of borrowed floppy discs are kept: beside
// the user's presets, in the per-user Beebium directory.
inline std::filesystem::path floppy_library_working_copies_dirpath() {
    return beebium::platform::user_state_base_dirpath() / "library" / "discs";
}

// The tape library: tapes/library/ beside the servers.
inline constexpr std::string_view TAPE_LIBRARY_DIRNAME = "tapes/library";

inline std::optional<std::filesystem::path> find_tape_library_dirpath() {
    return find_system_dirpath(TAPE_LIBRARY_DIRNAME);
}

// Where this user's working copies of borrowed tapes are kept.
inline std::filesystem::path tape_library_working_copies_dirpath() {
    return beebium::platform::user_state_base_dirpath() / "library" / "tapes";
}

namespace library_detail {
inline bool has_sidecar(const std::optional<std::filesystem::path>& dirpath,
                        const std::string& reference) {
    if (!dirpath || !is_bare_reference(reference)) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(*dirpath / (reference + ".json"), ec);
}
}  // namespace library_detail

// True when `reference` is a bare name the floppy library has a sidecar for:
// a library id, not a file name.
inline bool is_floppy_library_id(const std::string& reference) {
    return library_detail::has_sidecar(find_floppy_library_dirpath(), reference);
}

// The same for the tape library.
inline bool is_tape_library_id(const std::string& reference) {
    return library_detail::has_sidecar(find_tape_library_dirpath(), reference);
}

// A preset's own library: the directory of items, in the built-in library's
// form, a preset carries beside its document, and the machine made from it
// has a copy of in its own directory. Every kind may be there.
inline constexpr std::string_view PRESET_LIBRARY_DIRNAME = "library";
// Where, within a machine's library, the working copies of its writable
// items are kept: never part of a preset made from the machine.
inline constexpr std::string_view LIBRARY_WORKING_COPIES_DIRNAME = "working-copies";

// True when `reference` is a bare name that the library of the preset held
// in `container` has a sidecar for: an id of the preset's own library.
inline bool is_preset_library_id(const ReferenceContainer* container,
                                 const std::string& reference) {
    if (!container || !is_bare_reference(reference)) return false;
    return container->has_file(container->dirpath() / PRESET_LIBRARY_DIRNAME /
                               (reference + ".json"));
}

// Why a preset may not name the floppy references `references`, or nullopt
// when it may. A preset borrows only from its own library (#321), the one in
// `container`: an id of that library is the preset's to name, and any other
// library id is refused. A saved machine, an instance and not a preset, may
// borrow.
inline std::optional<std::string> preset_library_disc_error(
    const std::vector<std::string>& references, const ReferenceContainer* container = nullptr) {
    for (const auto& reference : references) {
        if (is_preset_library_id(container, reference)) continue;
        if (is_floppy_library_id(reference)) {
            return "A preset names its disc file; '" + reference + "' is a library id.";
        }
    }
    return std::nullopt;
}

// The same rule for a preset's tape.
inline std::optional<std::string> preset_library_tape_error(
    const std::string& reference, const ReferenceContainer* container = nullptr) {
    if (is_preset_library_id(container, reference)) return std::nullopt;
    if (is_tape_library_id(reference)) {
        return "A preset names its tape file; '" + reference + "' is a library id.";
    }
    return std::nullopt;
}

namespace library_detail {

inline std::vector<uint8_t> read_bytes(const std::filesystem::path& filepath) {
    std::ifstream in(filepath, std::ios::binary);
    if (!in) throw std::runtime_error("its payload " + filepath.filename().string() +
                                      " cannot be read");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline std::string required_string(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    if (it == j.end() || !it->is_string() || it->get<std::string>().empty()) {
        throw std::runtime_error(std::string("it has no '") + key + "'");
    }
    return it->get<std::string>();
}

inline std::string optional_string(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    if (it == j.end()) return {};
    if (!it->is_string()) throw std::runtime_error(std::string("its '") + key +
                                                   "' is not a string");
    return it->get<std::string>();
}

// A string or a list of strings, as `requires.extension` and `.rom` take.
inline std::vector<std::string> one_or_many(const nlohmann::json& value, const char* key) {
    std::vector<std::string> out;
    if (value.is_string()) {
        out.push_back(value.get<std::string>());
    } else if (value.is_array()) {
        for (const auto& element : value) {
            if (!element.is_string()) {
                throw std::runtime_error(std::string("its requires.") + key +
                                         " holds something other than names");
            }
            out.push_back(element.get<std::string>());
        }
    } else {
        throw std::runtime_error(std::string("its requires.") + key +
                                 " is neither a name nor a list of names");
    }
    return out;
}

inline std::string one_of(const nlohmann::json& value, const char* key,
                          std::initializer_list<std::string_view> allowed) {
    if (value.is_string()) {
        const auto text = value.get<std::string>();
        for (auto a : allowed) {
            if (a == text) return text;
        }
    }
    std::string list;
    for (auto a : allowed) list += (list.empty() ? "'" : ", '") + std::string(a) + "'";
    throw std::runtime_error(std::string("its requires.") + key + " is not one of " + list);
}

inline library::Requires parse_requires(const nlohmann::json& j, library::Kind kind) {
    if (!j.is_object()) throw std::runtime_error("its 'requires' is not an object");
    library::Requires needs;
    for (const auto& [key, value] : j.items()) {
        if (key == "extension") {
            needs.extensions = one_or_many(value, "extension");
        } else if (key == "rom") {
            needs.roms = one_or_many(value, "rom");
        } else if (key == "econet") {
            if (!value.is_boolean() || !value.get<bool>()) {
                throw std::runtime_error("its requires.econet is not true");
            }
            needs.econet = true;
        } else if (key == "coprocessor_family") {
            if (!value.is_string() || value.get<std::string>().empty()) {
                throw std::runtime_error("its requires.coprocessor_family is not a CPU family");
            }
            needs.coprocessor_family = value.get<std::string>();
        } else if (kind == library::Kind::FloppyDisc && key == "recording") {
            needs.recording = one_of(value, "recording", {"fm", "mfm"});
        } else if (kind == library::Kind::FloppyDisc && key == "filing_system") {
            needs.filing_system = one_of(value, "filing_system", {"dfs", "adfs"});
        } else if (kind == library::Kind::Rom && key == "socket") {
            needs.socket = one_of(value, "socket", {"mos", "sideways", "phrom", "cartridge"});
        } else if (kind == library::Kind::Rom && key == "fdc_chip") {
            needs.fdc_chip = one_of(value, "fdc_chip", {"8271", "WD1770"});
        } else if (kind == library::Kind::Rom && key == "mos") {
            if (!value.is_string()) throw std::runtime_error("its requires.mos is not a name");
            needs.mos = value.get<std::string>();
        } else {
            throw std::runtime_error("its requires has the key '" + key + "', which a " +
                                     std::string(library::kind_name(kind)) +
                                     " does not take");
        }
    }
    return needs;
}

// An address as the manifests write one, "&0D5E".
inline uint32_t parse_address(const nlohmann::json& value) {
    const auto text = value.is_string() ? value.get<std::string>() : std::string();
    if (text.size() < 2 || text.size() > 5 || text[0] != '&' ||
        text.find_first_not_of("0123456789ABCDEFabcdef", 1) != std::string::npos) {
        throw std::runtime_error("its pointer has an address that is not text like '&0D5E'");
    }
    return static_cast<uint32_t>(std::stoul(text.substr(1), nullptr, 16));
}

// Whether `text` is an address space: "main", "shadow" or "sideways:<slot>".
inline bool is_address_space(const std::string& text) {
    if (text == "main" || text == "shadow") return true;
    for (int slot = 0; slot < 16; ++slot) {
        if (text == "sideways:" + std::to_string(slot)) return true;
    }
    return false;
}

// An offset in a PALPROM's window as a sidecar writes one, "&3FE0".
inline std::optional<uint16_t> parse_palprom_offset(const nlohmann::json& value) {
    const auto text = value.is_string() ? value.get<std::string>() : std::string();
    if (text.size() < 2 || text.size() > 5 || text[0] != '&' ||
        text.find_first_not_of("0123456789ABCDEFabcdef", 1) != std::string::npos) {
        return std::nullopt;
    }
    return static_cast<uint16_t>(std::stoul(text.substr(1), nullptr, 16));
}

// A ROM's "palprom" block (#335), as written: the ranges against the image
// are compile_palprom's, when the image is known.
inline PalpromSpec parse_palprom(const nlohmann::json& j) {
    if (!j.is_object() || !j.contains("window") || !j.contains("triggers")) {
        throw std::runtime_error("its 'palprom' is not an object with a 'window' and 'triggers'");
    }
    for (const auto& [key, value] : j.items()) {
        if (key != "window" && key != "triggers") {
            throw std::runtime_error("its palprom has the key '" + key +
                                     "', which a palprom block does not take");
        }
    }
    PalpromSpec spec;
    const auto& window = j.at("window");
    if (window == "16k") {
        spec.window = PalpromWindow::Full16K;
    } else if (window == "upper-8k") {
        spec.window = PalpromWindow::Upper8K;
    } else {
        throw std::runtime_error("its palprom.window is not one of '16k', 'upper-8k'");
    }
    const auto& triggers = j.at("triggers");
    if (!triggers.is_array() || triggers.empty()) {
        throw std::runtime_error("its palprom.triggers is not a list of one or more triggers");
    }
    for (const auto& t : triggers) {
        const std::string which = "its palprom trigger " + std::to_string(spec.triggers.size() + 1);
        if (!t.is_object()) throw std::runtime_error(which + " is not an object");
        for (const auto& [key, value] : t.items()) {
            if (key != "mask" && key != "match" && key != "bank" && key != "when_bank") {
                throw std::runtime_error(which + " has the key '" + key +
                                         "', which a trigger does not take");
            }
        }
        PalpromTrigger trigger;
        for (const char* key : {"mask", "match"}) {
            const auto offset = t.contains(key) ? parse_palprom_offset(t.at(key)) : std::nullopt;
            if (!offset) {
                throw std::runtime_error(which + "'s " + key + " is not an offset like '&3FE0'");
            }
            (std::string_view(key) == "mask" ? trigger.mask : trigger.match) = *offset;
        }
        const auto bank = t.find("bank");
        const auto bank_error = [&] {
            return std::runtime_error(which + "'s bank is not a bank number or 'address-bits:N'");
        };
        if (bank == t.end()) throw bank_error();
        if (bank->is_number_unsigned() && bank->get<unsigned>() < 256) {
            trigger.bank = static_cast<uint8_t>(bank->get<unsigned>());
        } else if (bank->is_string()) {
            static constexpr std::string_view PREFIX = "address-bits:";
            const auto text = bank->get<std::string>();
            const auto digits = text.substr(std::min(text.size(), PREFIX.size()));
            if (!text.starts_with(PREFIX) || digits.empty() || digits.size() > 1 ||
                digits.find_first_not_of("0123456789") != std::string::npos) {
                throw bank_error();
            }
            trigger.address_bits = static_cast<uint8_t>(std::stoul(digits));
        } else {
            throw bank_error();
        }
        if (const auto when = t.find("when_bank"); when != t.end()) {
            if (!when->is_number_unsigned() || when->get<unsigned>() >= 256) {
                throw std::runtime_error(which + "'s when_bank is not a bank number");
            }
            trigger.when_bank = static_cast<uint8_t>(when->get<unsigned>());
        }
        spec.triggers.push_back(trigger);
    }
    return spec;
}

inline library::PointerDescriptor parse_pointer(const nlohmann::json& j) {
    if (!j.is_object()) throw std::runtime_error("its 'pointers' has an entry that is not an object");
    static constexpr std::string_view KEYS[] = {"x",      "y",             "gain",  "units",
                                                "ranges", "address_space", "notes", "program"};
    for (const auto& [key, value] : j.items()) {
        if (std::find(std::begin(KEYS), std::end(KEYS), key) == std::end(KEYS)) {
            throw std::runtime_error("its pointer has the key '" + key +
                                     "', which a pointer does not take");
        }
    }
    const auto units = optional_string(j, "units");
    const auto coordinate = [&](const char* axis) {
        const auto at = j.find(axis);
        if (at == j.end() || !at->is_object() || at->size() != 2 || !at->contains("address") ||
            !at->contains("width") || (at->at("width") != 1 && at->at("width") != 2)) {
            throw std::runtime_error(std::string("its pointer's ") + axis +
                                     " is not an address and a width of 1 or 2");
        }
        const auto ranges = j.find("ranges");
        const bool ranged = ranges != j.end() && ranges->is_object() && ranges->contains(axis);
        const auto range = ranged ? ranges->at(axis) : nlohmann::json();
        if (!range.is_array() || range.size() != 2 || !range[0].is_number_integer() ||
            !range[1].is_number_integer() || range[0] == range[1] ||
            (units != "pixels" && range[0].get<int>() > range[1].get<int>())) {
            throw std::runtime_error(std::string("its pointer has no range for ") + axis +
                                     ", two values");
        }
        return library::PointerDescriptor::Coordinate{parse_address(at->at("address")),
                                                      at->at("width").get<int>(),
                                                      range[0].get<int>(), range[1].get<int>()};
    };
    library::PointerDescriptor pointer{coordinate("x"), coordinate("y"), 0,
                                       units,
                                       optional_string(j, "address_space"),
                                       optional_string(j, "program")};
    const auto gain = j.find("gain");
    if (gain == j.end() || !gain->is_number_integer() || gain->get<int>() < 1) {
        throw std::runtime_error("its pointer's gain is not a number of units");
    }
    pointer.gain = gain->get<int>();
    if (pointer.units != "graphics" && pointer.units != "pixels") {
        throw std::runtime_error("its pointer's units are not one of 'graphics', 'pixels'");
    }
    if (pointer.address_space.empty()) pointer.address_space = "main";
    if (!is_address_space(pointer.address_space)) {
        throw std::runtime_error("its pointer's address_space is not one of 'main', 'shadow', "
                                 "'sideways:<slot>'");
    }
    return pointer;
}

}  // namespace library_detail

namespace library_detail {

inline nlohmann::json parse_sidecar(std::istream& in) {
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(in);
    } catch (const nlohmann::json::parse_error&) {
        throw std::runtime_error("it is not valid JSON");
    }
    if (!j.is_object()) throw std::runtime_error("it is not a JSON object");
    return j;
}

inline nlohmann::json read_sidecar_json(const std::filesystem::path& sidecar_filepath) {
    std::ifstream in(sidecar_filepath);
    if (!in) throw std::runtime_error("it cannot be read");
    return parse_sidecar(in);
}

// The kind a sidecar says it is, for a directory that may hold any.
inline library::Kind sidecar_kind(const nlohmann::json& j) {
    const auto it = j.find("kind");
    const auto kind = it != j.end() && it->is_string() ? library::parse_kind(it->get<std::string>())
                                                       : std::nullopt;
    if (!kind) throw std::runtime_error("its kind is not one of 'rom', 'floppy-disc', 'tape'");
    return *kind;
}

}  // namespace library_detail

// The item the sidecar `j` for the id `id` describes, as a `kind`, with its
// payloads in `dirpath`; checked against them when `check_payloads`, and
// otherwise taken at its word. Throws std::runtime_error with a clause
// saying what is wrong ("its sha1 is not its payload's").
inline library::Item library_item_from_sidecar(const nlohmann::json& j, const std::string& id,
                                               library::Kind kind,
                                               const std::filesystem::path& dirpath,
                                               bool check_payloads = true) {
    using namespace library_detail;
    static constexpr std::string_view KEYS[] = {
        "schema",  "kind",     "filename", "sha1",     "parts",  "title",  "publisher",
        "version", "date",     "description", "keywords", "source", "licence",
        "requires", "provides", "models",   "notes",    "pointers", "palprom"};
    for (const auto& [key, value] : j.items()) {
        if (std::find(std::begin(KEYS), std::end(KEYS), key) == std::end(KEYS)) {
            throw std::runtime_error("it has the key '" + key + "', which a sidecar does not take");
        }
    }
    const auto schema = j.find("schema");
    if (schema == j.end() || !schema->is_number_integer() || schema->get<int>() != 1) {
        throw std::runtime_error("its 'schema' is not 1");
    }
    library::Item item;
    item.id = id;
    const auto kind_text = required_string(j, "kind");
    if (library::parse_kind(kind_text) != kind) {
        throw std::runtime_error("its kind is '" + kind_text + "', not '" +
                                 std::string(library::kind_name(kind)) + "'");
    }
    item.kind = kind;
    if (const auto parts = j.find("parts"); parts != j.end()) {
        // A ROM set: its parts in place of the flat filename and sha1.
        if (kind != library::Kind::Rom) {
            throw std::runtime_error("it has 'parts', which only a rom takes");
        }
        if (j.contains("filename") || j.contains("sha1")) {
            throw std::runtime_error("it has 'parts' and a 'filename' or 'sha1', which a set "
                                     "does not take");
        }
        if (!parts->is_array() || parts->size() < 2) {
            throw std::runtime_error("its 'parts' is not a list of two or more parts");
        }
        for (const auto& element : *parts) {
            const auto number = std::to_string(item.parts.size() + 1);
            if (!element.is_object() || element.size() != 2) {
                throw std::runtime_error("its part " + number + " is not a filename and a sha1");
            }
            library::Part part;
            part.filename = required_string(element, "filename");
            part.sha1 = required_string(element, "sha1");
            if (part.filename != item.id + "." + number + ".rom") {
                throw std::runtime_error("its part " + number + "'s filename '" + part.filename +
                                         "' is not " + item.id + "." + number + ".rom");
            }
            part.payload_filepath = dirpath / part.filename;
            item.parts.push_back(std::move(part));
        }
    } else {
        item.filename = required_string(j, "filename");
        if (std::filesystem::path(item.filename).stem().string() != item.id ||
            std::filesystem::path(item.filename).has_parent_path()) {
            throw std::runtime_error("its filename '" + item.filename + "' is not " + item.id +
                                     " with an extension");
        }
        item.sha1 = required_string(j, "sha1");
    }
    item.title = required_string(j, "title");
    item.publisher = required_string(j, "publisher");
    item.version = optional_string(j, "version");
    item.date = optional_string(j, "date");
    item.description = required_string(j, "description");
    if (const auto keywords = j.find("keywords"); keywords != j.end()) {
        item.keywords = one_or_many(*keywords, "keywords");
    }
    item.source = required_string(j, "source");
    item.licence = required_string(j, "licence");
    const auto needs = j.find("requires");
    if (needs == j.end()) throw std::runtime_error("it has no 'requires'");
    item.requires_ = parse_requires(*needs, kind);
    if (const auto models = j.find("models"); models != j.end()) {
        if (!models->is_array()) throw std::runtime_error("its 'models' is not a list");
        for (const auto& model : *models) {
            if (!model.is_string() || !beebium::machine_models::find(model.get<std::string>())) {
                throw std::runtime_error("its 'models' names " + model.dump() +
                                         ", which is not a model");
            }
            item.models.push_back(model.get<std::string>());
        }
    }
    if (const auto provides = j.find("provides"); provides != j.end()) {
        if (kind != library::Kind::Rom) {
            throw std::runtime_error("it has a 'provides' block, which only a rom takes");
        }
        if (!provides->is_object()) throw std::runtime_error("its 'provides' is not an object");
        for (const auto& [key, value] : provides->items()) {
            if (key != "filing_system") {
                throw std::runtime_error("its provides has the key '" + key +
                                         "', which a rom does not take");
            }
            if (!value.is_string() ||
                (value.get<std::string>() != "dfs" && value.get<std::string>() != "adfs")) {
                throw std::runtime_error("its provides.filing_system is not one of 'dfs', 'adfs'");
            }
            item.provides_filing_system = value.get<std::string>();
        }
    }
    if (kind == library::Kind::Rom) {
        if (item.requires_.socket.empty()) {
            throw std::runtime_error("its requires has no 'socket'");
        }
        if (item.models.empty()) {
            throw std::runtime_error("it names no 'models', which a rom must");
        }
    }
    item.notes = optional_string(j, "notes");
    if (const auto pointers = j.find("pointers"); pointers != j.end()) {
        if (kind == library::Kind::Tape) {
            throw std::runtime_error("it has a 'pointers' list, which a tape does not take");
        }
        if (!pointers->is_array() || pointers->empty()) {
            throw std::runtime_error("its 'pointers' is not a list of one or more pointers");
        }
        for (const auto& pointer : *pointers) item.pointers.push_back(parse_pointer(pointer));
    }
    if (const auto palprom = j.find("palprom"); palprom != j.end()) {
        if (kind != library::Kind::Rom) {
            throw std::runtime_error("it has a 'palprom' block, which only a rom takes");
        }
        if (item.is_set()) {
            throw std::runtime_error("it has 'palprom' and 'parts', which a set does not take");
        }
        item.palprom = parse_palprom(*palprom);
    }
    if (!item.is_set()) item.payload_filepath = dirpath / item.filename;
    if (!check_payloads) return item;
    std::error_code ec;
    for (std::size_t i = 0; i < item.parts.size(); ++i) {
        const auto& part = item.parts[i];
        if (!std::filesystem::is_regular_file(part.payload_filepath, ec)) {
            throw std::runtime_error("its payload " + part.filename + " is not there");
        }
        if (beebium::sha1_hex(read_bytes(part.payload_filepath)) != part.sha1) {
            throw std::runtime_error("its part " + std::to_string(i + 1) +
                                     "'s sha1 is not its payload's");
        }
    }
    if (!item.is_set()) {
        if (!std::filesystem::is_regular_file(item.payload_filepath, ec)) {
            throw std::runtime_error("its payload " + item.filename + " is not there");
        }
        const auto payload = read_bytes(item.payload_filepath);
        if (beebium::sha1_hex(payload) != item.sha1) {
            throw std::runtime_error("its sha1 is not its payload's");
        }
        if (item.palprom) {
            try {
                compile_palprom(*item.palprom, payload.size());
            } catch (const std::invalid_argument& e) {
                throw std::runtime_error(e.what());
            }
        }
    }
    switch (kind) {
        case library::Kind::FloppyDisc:
            item.payload_writable = true;
            break;
        case library::Kind::Tape:
            // The deck's judgement: it records on a plain UEF only.
            try {
                item.payload_writable = beebium::open_tape_file(item.payload_filepath)->recordable();
            } catch (const std::exception&) {
                throw std::runtime_error("its payload " + item.filename +
                                         " is not a tape Beebium can read");
            }
            break;
        case library::Kind::Rom:
            item.payload_writable = false;
            break;
    }
    return item;
}

// The item the sidecar at `sidecar_filepath` describes, in a directory of
// `kind`. Throws std::runtime_error with a clause saying what is wrong ("its
// sha1 is not its payload's"), for read_library_dirpath to report.
inline library::Item read_library_sidecar(const std::filesystem::path& sidecar_filepath,
                                          library::Kind kind) {
    return library_item_from_sidecar(library_detail::read_sidecar_json(sidecar_filepath),
                                     sidecar_filepath.stem().string(), kind,
                                     sidecar_filepath.parent_path());
}

namespace library_detail {

// Every item the sidecars in `dirpath` describe, in file name order: of
// `kind`, or, given none, of whatever kind each says it is. A sidecar that
// cannot be an item is reported on `complaints`, once, and left out.
inline std::vector<library::Item> read_items(const std::filesystem::path& dirpath,
                                             std::optional<library::Kind> kind,
                                             std::ostream& complaints) {
    std::vector<std::filesystem::path> sidecar_filepaths;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dirpath, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            sidecar_filepaths.push_back(entry.path());
        }
    }
    std::sort(sidecar_filepaths.begin(), sidecar_filepaths.end());
    std::vector<library::Item> items;
    for (const auto& filepath : sidecar_filepaths) {
        try {
            const auto j = read_sidecar_json(filepath);
            items.push_back(library_item_from_sidecar(j, filepath.stem().string(),
                                                      kind ? *kind : sidecar_kind(j),
                                                      filepath.parent_path()));
        } catch (const std::exception& e) {
            complaints << "Warning: the library item " << filepath.stem().string()
                       << " is not listed, because " << e.what() << ".\n";
        }
    }
    return items;
}

}  // namespace library_detail

// Every item of `kind` the sidecars in `dirpath` describe, in file name
// order. A sidecar that cannot be an item is reported on `complaints`, once,
// and left out.
inline std::vector<library::Item> read_library_dirpath(const std::filesystem::path& dirpath,
                                                       library::Kind kind,
                                                       std::ostream& complaints = std::cerr) {
    return library_detail::read_items(dirpath, kind, complaints);
}

// Every item of a machine's library, `dirpath` (<machine dir>/library/),
// of whatever kind each sidecar says, in file name order; none when there
// is no such directory. Reported as read_library_dirpath reports.
inline std::vector<library::Item> read_machine_library_dirpath(
    const std::filesystem::path& dirpath, std::ostream& complaints = std::cerr) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dirpath, ec)) return {};
    return library_detail::read_items(dirpath, std::nullopt, complaints);
}

// The ROM the library of the preset in `container` holds as `reference`,
// with its payloads where the container has them, or nullopt when its
// library has no such item or it is not a ROM. Throws std::runtime_error, as
// read_library_sidecar does, when the sidecar cannot be an item.
inline std::optional<library::Item> preset_library_rom_named(
    const std::string& reference, const ReferenceContainer* container) {
    if (!is_preset_library_id(container, reference)) return std::nullopt;
    const auto dirpath = container->dirpath() / PRESET_LIBRARY_DIRNAME;
    const auto bytes = container->read_file(dirpath / (reference + ".json"));
    std::istringstream in(std::string(bytes.begin(), bytes.end()));
    const auto j = library_detail::parse_sidecar(in);
    if (library_detail::sidecar_kind(j) != library::Kind::Rom) return std::nullopt;
    auto item = library_item_from_sidecar(j, reference, library::Kind::Rom, dirpath,
                                          /*check_payloads=*/false);
    item.origin = library::Origin::Preset;
    return item;
}

// The floppy disc library this server ships, with this user's working copies.
inline library::Library load_floppy_library(std::ostream& complaints = std::cerr) {
    std::vector<library::Item> items;
    if (const auto dirpath = find_floppy_library_dirpath()) {
        items = read_library_dirpath(*dirpath, library::Kind::FloppyDisc, complaints);
    }
    return library::Library(std::move(items), floppy_library_working_copies_dirpath());
}

// The tape library this server ships, with this user's working copies.
inline library::Library load_tape_library(std::ostream& complaints = std::cerr) {
    std::vector<library::Item> items;
    if (const auto dirpath = find_tape_library_dirpath()) {
        items = read_library_dirpath(*dirpath, library::Kind::Tape, complaints);
    }
    return library::Library(std::move(items), tape_library_working_copies_dirpath());
}

// The ROM library: the rom sidecars in the server's ROM directory and in
// each plugin's roms/ directory (`plugin_dirpaths`, the directories their
// manifests are in). The first item of an id wins. A ROM has no working
// copy: it is fitted from where it is.
inline library::Library load_rom_library(const std::vector<std::filesystem::path>& plugin_dirpaths,
                                         std::ostream& complaints = std::cerr) {
    std::vector<std::filesystem::path> dirpaths;
    if (auto rom_dirpath = RomPaths::find_rom_directory()) dirpaths.push_back(*rom_dirpath);
    for (const auto& dirpath : plugin_dirpaths) dirpaths.push_back(dirpath / "roms");
    std::vector<library::Item> items;
    std::set<std::string> ids;
    for (const auto& dirpath : dirpaths) {
        std::error_code ec;
        if (!std::filesystem::is_directory(dirpath, ec)) continue;
        for (auto& item : read_library_dirpath(dirpath, library::Kind::Rom, complaints)) {
            if (ids.insert(item.id).second) items.push_back(std::move(item));
        }
    }
    return library::Library(std::move(items), {});
}

// The ROM library item `reference` names by its id: a bare name with no
// extension that a ROM sidecar in `rom_dirpath` describes, or nullopt for
// any other reference (a file name, a path) or when there is no ROM
// directory. Throws std::runtime_error, as read_library_sidecar does, when
// the sidecar cannot be an item.
inline std::optional<library::Item> rom_library_item_named(
    const std::string& reference, const std::optional<std::filesystem::path>& rom_dirpath) {
    if (!rom_dirpath || !is_bare_reference(reference) ||
        std::filesystem::path(reference).has_extension()) {
        return std::nullopt;
    }
    const auto sidecar_filepath = *rom_dirpath / (reference + ".json");
    std::error_code ec;
    if (!std::filesystem::is_regular_file(sidecar_filepath, ec)) return std::nullopt;
    return read_library_sidecar(sidecar_filepath, library::Kind::Rom);
}

// The title of the ROM image with SHA-1 `sha1` by its sidecar in
// `rom_dirpath`, or empty when no sidecar there describes it.
inline std::string rom_library_title(std::string_view sha1,
                                     const std::optional<std::filesystem::path>& rom_dirpath) {
    if (!rom_dirpath) return {};
    std::ostringstream complaints;  // a listing's business, not a title's
    for (const auto& item : read_library_dirpath(*rom_dirpath, library::Kind::Rom, complaints)) {
        if (item.sha1 == sha1) return item.title;
    }
    return {};
}

// The filing systems a ROM image provides, by its SHA-1: the DFS releases
// DfsRomManifest knows and those the Master fits, and the ADFS releases the
// server ships. This stands until the ROM sidecars say it.
inline std::string filing_system_of_rom(std::string_view sha1) {
    for (const auto& rom : DFS_ROMS) {
        if (rom.sha1 == sha1) return "dfs";
    }
    static constexpr std::string_view MORE_DFS[] = {
        "cff80460954b3b9f75c83bd6a301c45d24d118a6",  // Acorn DFS 2.24 (Master MOS 3.20)
        "0a1cc8747e49390ae0d80458649ab1df0fbd8372",  // Acorn DFS 2.45 (Master MOS 3.50)
    };
    static constexpr std::string_view ADFS[] = {
        "301fd05c475a629c4bec70510d4507256a5b00d8",  // Acorn ADFS 1.30
        "7557e99be10d81c0395df2dc6c2f8e2f95896c29",  // Acorn ADFS 1.50
        "c81cf13f11d9783efbebebc63f5525f4373f7cd7",  // Acorn ADFS 2.03
    };
    for (auto s : MORE_DFS) {
        if (s == sha1) return "dfs";
    }
    for (auto s : ADFS) {
        if (s == sha1) return "adfs";
    }
    return {};
}

// The filing systems the fitted ROMs (by SHA-1) provide: a ROM with a
// sidecar in `rom_library` provides what its "provides" says, and only a
// ROM with no sidecar falls back to the SHA-1 list (filing_system_of_rom).
inline std::set<std::string> fitted_filing_systems(const std::set<std::string>& fitted_rom_sha1s,
                                                   const library::Library& rom_library) {
    std::set<std::string> filing_systems;
    for (const auto& sha1 : fitted_rom_sha1s) {
        const library::Item* described = nullptr;
        for (const auto& rom : rom_library.items()) {
            if (rom.sha1 == sha1) {
                described = &rom;
                break;
            }
        }
        const auto filing_system =
            described ? described->provides_filing_system : filing_system_of_rom(sha1);
        if (!filing_system.empty()) filing_systems.insert(filing_system);
    }
    return filing_systems;
}

// The ROMs the items' `requires.rom` and `requires.mos` name, by SHA-1 and
// title. A ROM with a sidecar in `rom_library` is known by its sidecar; a ROM
// without one by its file `<id>.rom` in `extra_dirpaths` (the floppy library,
// where a bundled disc's ROMs are extracted beside it) or the server's ROM
// directory, titled by its id.
inline std::map<std::string, library::KnownRom> known_library_roms(
    const library::Library& library, const std::vector<std::filesystem::path>& extra_dirpaths,
    const library::Library* rom_library = nullptr) {
    std::vector<std::filesystem::path> dirpaths = extra_dirpaths;
    if (auto rom_dirpath = RomPaths::find_rom_directory()) dirpaths.push_back(*rom_dirpath);
    std::map<std::string, library::KnownRom> known;
    // A ROM with a sidecar is known by its sidecar: its SHA-1 and title.
    if (rom_library) {
        for (const auto& rom : rom_library->items()) {
            library::KnownRom entry{rom.sha1, rom.title, {}};
            for (const auto& part : rom.parts) entry.part_sha1s.push_back(part.sha1);
            known[rom.id] = std::move(entry);
        }
    }
    for (const auto& item : library.items()) {
        auto named = item.requires_.roms;
        if (!item.requires_.mos.empty()) named.push_back(item.requires_.mos);
        for (const auto& rom_id : named) {
            if (known.contains(rom_id)) continue;
            for (const auto& dirpath : dirpaths) {
                const auto filepath = dirpath / (rom_id + ".rom");
                std::error_code ec;
                if (!std::filesystem::is_regular_file(filepath, ec)) continue;
                try {
                    known[rom_id] = {beebium::sha1_hex(library_detail::read_bytes(filepath)),
                                     rom_id, {}};
                } catch (const std::exception&) {
                }
                break;
            }
        }
    }
    return known;
}

}  // namespace beebium::server

#endif  // BEEBIUM_SERVER_LIBRARY_LOADER_HPP
