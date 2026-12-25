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

// The library (#321): the curated images the server ships, each a payload
// with a sidecar manifest beside it (docs/library-manifest.md). This header
// holds what the manifests say, once read, and the server's verdict on an
// item for a machine; reading the manifests is the server's (LibraryLoader).

#ifndef BEEBIUM_LIBRARY_LIBRARY_HPP
#define BEEBIUM_LIBRARY_LIBRARY_HPP

#include "beebium/devices/PalpromCarrier.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace beebium::library {

// The kinds of library item, by the directory an item lives in.
enum class Kind { Rom, FloppyDisc, Tape };

// The manifest's name for `kind`: "rom", "floppy-disc", "tape".
inline std::string_view kind_name(Kind kind) {
    switch (kind) {
        case Kind::Rom: return "rom";
        case Kind::FloppyDisc: return "floppy-disc";
        case Kind::Tape: return "tape";
    }
    return "rom";
}

inline std::optional<Kind> parse_kind(std::string_view name) {
    for (Kind kind : {Kind::Rom, Kind::FloppyDisc, Kind::Tape}) {
        if (kind_name(kind) == name) return kind;
    }
    return std::nullopt;
}

// Where an item comes from: the built-in library Beebium ships, or the
// machine's own library, copied from the preset it was made from.
enum class Origin { Preset, Builtin };

// The wire and listing name for `origin`: "preset", "builtin".
inline std::string_view origin_name(Origin origin) {
    return origin == Origin::Preset ? "preset" : "builtin";
}

// What an item needs from a machine, in the owning subsystem's vocabulary.
// Every field is optional; an empty one asks for nothing.
struct Requires {
    // Common to every kind.
    std::vector<std::string> extensions;  // plugin manifest names, all needed
    std::vector<std::string> roms;        // library ROM ids, all needed
    bool econet = false;
    // The CPU family of the Tube coprocessor, as its CpuDescriptor names it
    // ("6502", "arm1", "ns32016"), for software that runs in any coprocessor of it.
    std::string coprocessor_family;
    // A floppy disc's.
    std::string recording;      // "fm" or "mfm"
    std::string filing_system;  // "dfs" or "adfs"
    // A ROM's.
    std::string socket;    // "mos", "sideways", "phrom", "cartridge"
    std::string fdc_chip;  // "8271" or "WD1770"
    std::string mos;       // a MOS ROM id
};

// One ROM of a set (a ROM sidecar's `parts`): its file, its SHA-1 and
// where it is.
struct Part {
    std::string filename;
    std::string sha1;
    std::filesystem::path payload_filepath;
};

// Where a ROM's or a disc's software keeps its mouse pointer (an entry of a
// sidecar's "pointers" list), in the manifest's terms.
struct PointerDescriptor {
    struct Coordinate {
        uint32_t address;
        int width;  // in bytes
        // In graphics units, the lowest and highest values. In pixels, those at
        // the left and right edges of the display, or at its top and bottom.
        int first;
        int last;
    };
    Coordinate x;
    Coordinate y;
    int gain;                   // units a count of the mouse adds
    std::string units;          // "graphics" or "pixels"
    std::string address_space;  // "main", "shadow" or "sideways:<slot>"
    // The program that keeps it, for people: the server cannot tell which
    // program is running, so it tries every entry.
    std::string program;
};

// One library item: its manifest, and where its payload is.
struct Item {
    std::string id;  // the payload's file stem
    Kind kind = Kind::FloppyDisc;
    Origin origin = Origin::Builtin;
    std::string filename;  // empty for a ROM set, whose parts have theirs
    std::string sha1;      // likewise
    // A ROM set's parts, part 1 first: several sideways ROMs fitted
    // together into adjacent banks, part 1 highest. Empty for any other
    // item.
    std::vector<Part> parts;
    std::string title;
    std::string publisher;
    std::string version;
    std::string date;
    std::string description;
    std::vector<std::string> keywords;
    std::string source;
    std::string licence;
    Requires requires_;
    // What a ROM offers a machine (its "provides" block): the filing system
    // it provides, "dfs" or "adfs", or empty (an ANFS, a language).
    std::string provides_filing_system;
    // The models it is offered on, the curator's judgement of where it is
    // useful, not a claim of compatibility. Empty: any model (a ROM's is
    // never empty).
    std::vector<std::string> models;
    std::string notes;
    // Where its software keeps the mouse pointer, one entry for each
    // program that keeps one its own way.
    std::vector<PointerDescriptor> pointers;
    // How a PALPROM's carrier switches its banks (its "palprom" block): a
    // ROM fitted from the library with one is a carrier in one sideways
    // socket, its image 32K to 128K (#335). Empty for any other item.
    std::optional<PalpromSpec> palprom;
    std::filesystem::path payload_filepath;  // the read-only master; empty for a set
    // Whether the guest may write it, so that borrowing it gives a working
    // copy, as the loader judges the payload: a floppy disc yes, a ROM no, a
    // tape when the deck can record on its format (a plain UEF, not a CSW, a
    // WAV or a UEF whose base frequency changes).
    bool payload_writable = false;

    bool writable() const { return payload_writable; }
    bool is_set() const { return !parts.empty(); }
};

// A ROM a `requires.rom` names, as the server knows it.
struct KnownRom {
    std::string sha1;  // empty for a set
    std::string title;
    std::vector<std::string> part_sha1s;  // a set's, part 1 first; empty otherwise
};

// What the server knows of a machine, for judging items against it.
struct MachineFacts {
    std::string model_id;           // "model-b", "master-128", ...
    std::string model_display_name; // "BBC Master 128"
    bool has_disc_controller = false;
    std::string fdc_chip;           // "8271", "WD1770", or empty
    std::set<std::string> fitted_rom_sha1s;
    std::string mos_sha1;           // the fitted MOS's
    std::set<std::string> filing_systems;  // "dfs", "adfs": those the fitted ROMs provide
    std::set<std::string> attached_extensions;  // plugin manifest names
    std::map<std::string, std::string> extension_display_names;  // name -> display name
    std::map<std::string, KnownRom> known_roms;  // library ROM id -> its SHA-1 and title
    bool econet_enabled = false;
    // The CPU family of the attached Tube coprocessor ("6502", "arm1", "ns32016"), or
    // empty when none is attached.
    std::string coprocessor_family;
    // The sideways sockets that can take a ROM and hold nothing, or nullopt
    // when the machine's sockets are not known.
    std::optional<int> free_sideways_sockets;
};

struct Verdict {
    bool usable = true;
    std::string reason;  // a sentence; empty when usable
    // Whether the item is unusable only for want of something the machine
    // being built could still gain (an extension, a coprocessor, a disc
    // controller, a filing system or other ROM, a MOS, Econet), as against
    // being ruled out by the model, by what is already fitted or by a lack
    // of free sockets. False when usable.
    bool could_fit = false;
};

namespace detail {
// A coprocessor family as a sentence names it, with its article: "a 6502",
// "an ARM1", "a 32016". The NS32016's family is named for National's part,
// which Acorn sold as the 32016 Second Processor, so a sentence says that.
inline std::string coprocessor_family_article_name(std::string_view family) {
    if (family == "ns32016") return "a 32016";
    std::string name(family);
    for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const bool vowel = !name.empty() && std::string_view("AEIOU").find(name[0]) != std::string_view::npos;
    return (vowel ? "an " : "a ") + name;
}

inline std::string filing_system_article_name(std::string_view filing_system) {
    if (filing_system == "adfs") return "an ADFS";
    if (filing_system == "dfs") return "a DFS";
    return "a " + std::string(filing_system);
}

// `n` in words, "none" for zero, as a sentence counts sockets; digits from
// seventeen, which no machine has.
inline std::string count_in_words(int n) {
    static constexpr std::string_view WORDS[] = {
        "none", "one", "two", "three", "four", "five", "six", "seven", "eight",
        "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen"};
    if (n >= 0 && n < static_cast<int>(std::size(WORDS))) return std::string(WORDS[n]);
    return std::to_string(n);
}

// Whether every image in `sha1s` is among the fitted.
inline bool all_fitted(const std::vector<std::string>& sha1s, const MachineFacts& facts) {
    return !sha1s.empty() && std::all_of(sha1s.begin(), sha1s.end(), [&](const auto& sha1) {
        return facts.fitted_rom_sha1s.contains(sha1);
    });
}
}  // namespace detail

// Whether `item` is usable on the machine `facts` describes and, when it is
// not, why: the first requirement it fails, as a sentence.
inline Verdict evaluate(const Item& item, const MachineFacts& facts) {
    const Requires& needs = item.requires_;
    // Refused outright: the model, or what is already fitted, rules it out.
    auto refuse = [](std::string reason) { return Verdict{false, std::move(reason), false}; };
    // Withheld for want of hardware or configuration the machine could gain.
    auto withhold = [](std::string reason) { return Verdict{false, std::move(reason), true}; };

    // The models list is decisive, so it is judged first: an item is not
    // offered on another model, whatever else that machine has fitted.
    if (!item.models.empty() &&
        std::find(item.models.begin(), item.models.end(), facts.model_id) == item.models.end()) {
        const std::string& model =
            facts.model_display_name.empty() ? facts.model_id : facts.model_display_name;
        return refuse("Not offered on the " + model + ".");
    }
    if (item.kind == Kind::FloppyDisc) {
        if (!facts.has_disc_controller) {
            return withhold("This machine has no disc controller.");
        }
        if (needs.recording == "mfm" && facts.fdc_chip == "8271") {
            return withhold("Needs a double-density controller; this machine has the 8271.");
        }
        if (!needs.filing_system.empty() &&
            !facts.filing_systems.contains(needs.filing_system)) {
            return withhold("Needs " + detail::filing_system_article_name(needs.filing_system) +
                            " ROM; this machine has none.");
        }
    }
    if (item.kind == Kind::Rom) {
        // What the machine already has, judged on the machine, not the
        // sidecar: the same image in any socket, the MOS's included, every
        // part of a set (half a set is no use, so the set is still offered),
        // or a filing system a fitted ROM already provides.
        if (item.is_set()) {
            std::vector<std::string> part_sha1s;
            for (const auto& part : item.parts) part_sha1s.push_back(part.sha1);
            if (detail::all_fitted(part_sha1s, facts)) return refuse("Already fitted.");
        } else if (facts.fitted_rom_sha1s.contains(item.sha1) ||
                   (!facts.mos_sha1.empty() && facts.mos_sha1 == item.sha1)) {
            return refuse("Already fitted.");
        }
        if (!item.provides_filing_system.empty() &&
            facts.filing_systems.contains(item.provides_filing_system)) {
            return refuse("This machine already has " +
                          detail::filing_system_article_name(item.provides_filing_system) + ".");
        }
        // A sideways ROM needs a free sideways socket, and a set, fitted
        // whole, one for every part.
        const int sockets_needed = item.is_set() ? static_cast<int>(item.parts.size())
                                   : needs.socket == "sideways" ? 1
                                                                : 0;
        if (facts.free_sideways_sockets && *facts.free_sideways_sockets < sockets_needed) {
            const auto has = detail::count_in_words(*facts.free_sideways_sockets);
            return refuse(sockets_needed == 1
                              ? "Needs a free sideways socket; this machine has " + has + "."
                              : "Needs " + detail::count_in_words(sockets_needed) +
                                    " free sideways sockets; this machine has " + has + ".");
        }
        if (!needs.fdc_chip.empty() && needs.fdc_chip != facts.fdc_chip) {
            return withhold("Needs the " + needs.fdc_chip +
                            " disc controller; this machine has " +
                            (facts.fdc_chip.empty() ? std::string("none")
                                                    : "the " + facts.fdc_chip) +
                            ".");
        }
        if (!needs.mos.empty()) {
            const auto known = facts.known_roms.find(needs.mos);
            const bool fitted =
                known != facts.known_roms.end() && known->second.sha1 == facts.mos_sha1;
            if (!fitted) {
                const std::string title =
                    known != facts.known_roms.end() && !known->second.title.empty()
                        ? known->second.title
                        : needs.mos;
                return withhold("Needs " + title + " as the MOS.");
            }
        }
    }
    for (const auto& extension : needs.extensions) {
        if (facts.attached_extensions.contains(extension)) continue;
        const auto named = facts.extension_display_names.find(extension);
        const std::string& display =
            named != facts.extension_display_names.end() ? named->second : extension;
        return withhold("Needs the " + display + " fitted.");
    }
    if (!needs.coprocessor_family.empty() &&
        needs.coprocessor_family != facts.coprocessor_family) {
        return withhold("Needs " +
                        detail::coprocessor_family_article_name(needs.coprocessor_family) +
                        " second processor fitted.");
    }
    for (const auto& rom_id : needs.roms) {
        const auto known = facts.known_roms.find(rom_id);
        if (known != facts.known_roms.end() &&
            (known->second.part_sha1s.empty()
                 ? facts.fitted_rom_sha1s.contains(known->second.sha1)
                 : detail::all_fitted(known->second.part_sha1s, facts))) {
            continue;
        }
        const std::string title = known != facts.known_roms.end() && !known->second.title.empty()
                                      ? known->second.title
                                      : rom_id;
        return withhold("Needs the " + title + " ROM.");
    }
    if (needs.econet && !facts.econet_enabled) {
        return withhold("Needs Econet enabled.");
    }
    return {};
}

// The library as read: its items, the machine's own first and then the
// built-in ones, each sorted by title, and where a user's working copies of
// the writable ones are kept.
class Library {
public:
    Library() = default;
    Library(std::vector<Item> items, std::filesystem::path working_copies_dirpath)
        : items_(std::move(items)), working_copies_dirpath_(std::move(working_copies_dirpath)) {
        sort();
    }

    const std::vector<Item>& items() const { return items_; }

    // The machine's own `items` (origin Preset), with their working copies
    // kept in `machine_working_copies_dirpath`, listed before the built-in
    // ones. One with a built-in item's id takes its place, and a line on
    // `notices` names both.
    template<typename Notices>
    void add_machine_items(std::vector<Item> items,
                           std::filesystem::path machine_working_copies_dirpath,
                           Notices& notices) {
        machine_working_copies_dirpath_ = std::move(machine_working_copies_dirpath);
        for (auto& item : items) {
            item.origin = Origin::Preset;
            const auto shadowed = std::find_if(items_.begin(), items_.end(), [&](const Item& b) {
                return b.origin == Origin::Builtin && b.id == item.id;
            });
            if (shadowed != items_.end()) {
                notices << "Note: the machine's library item " << item.id << " (" << item.title
                        << ") takes the place of the built-in " << shadowed->title << ".\n";
                items_.erase(shadowed);
            }
            items_.push_back(std::move(item));
        }
        sort();
    }

    // Leave the built-in items of `kind` out of what is listed (listed()),
    // as a preset's library.hide_builtin asks. They can still be found.
    void hide_builtin(Kind kind) { hidden_builtin_kinds_.insert(kind); }

    // Whether `item` is offered in a listing: every item of the machine's,
    // and a built-in one unless its kind is hidden.
    bool listed(const Item& item) const {
        return item.origin == Origin::Preset || !hidden_builtin_kinds_.contains(item.kind);
    }

    const Item* find(std::string_view id, std::optional<Kind> kind = std::nullopt) const {
        for (const auto& item : items_) {
            if (item.id == id && (!kind || item.kind == *kind)) return &item;
        }
        return nullptr;
    }

    // Where the working copies of the built-in items are kept.
    const std::filesystem::path& working_copies_dirpath() const {
        return working_copies_dirpath_;
    }

    // Where the working copy of `item` is kept: the user's, for a built-in
    // item, or the machine's, for one of the machine's own.
    const std::filesystem::path& working_copies_dirpath(const Item& item) const {
        return item.origin == Origin::Preset ? machine_working_copies_dirpath_
                                             : working_copies_dirpath_;
    }

    // The working copy of the writable `item`: copied from the master on
    // first use and made writable, then kept, across eject and relaunch,
    // until it is discarded. The master is only ever read. Throws
    // std::filesystem::filesystem_error when the copy cannot be made.
    std::filesystem::path working_copy(const Item& item) const {
        const auto& dirpath = working_copies_dirpath(item);
        const auto copy_filepath = dirpath / item.filename;
        std::error_code ec;
        if (!std::filesystem::exists(copy_filepath, ec)) {
            std::filesystem::create_directories(dirpath);
            std::filesystem::copy_file(item.payload_filepath, copy_filepath);
            std::filesystem::permissions(copy_filepath, std::filesystem::perms::owner_write,
                                         std::filesystem::perm_options::add);
        }
        return copy_filepath;
    }

    // Discard the working copy of `item`, so that the next working_copy()
    // is a fresh copy of the master. Throws
    // std::filesystem::filesystem_error when the copy cannot be removed.
    void discard_working_copy(const Item& item) const {
        std::filesystem::remove(working_copies_dirpath(item) / item.filename);
    }

private:
    void sort() {
        std::stable_sort(items_.begin(), items_.end(), [](const Item& a, const Item& b) {
            if (a.origin != b.origin) return a.origin < b.origin;
            return a.title < b.title;
        });
    }

    std::vector<Item> items_;
    std::filesystem::path working_copies_dirpath_;
    std::filesystem::path machine_working_copies_dirpath_;
    std::set<Kind> hidden_builtin_kinds_;
};

}  // namespace beebium::library

#endif  // BEEBIUM_LIBRARY_LIBRARY_HPP
