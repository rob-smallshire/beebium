// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

// The vocabularies of the non-volatile configuration stores
// (beebium/NonvolatileStore.hpp): for each firmware Beebium knows, a table of
// its *CONFIGURE options, each with the bits of the store it occupies and how
// its values are encoded there. The table is the one statement of them:
// encoding, decoding, the command line's --configure, the preset's
// nvram.configure, resolve-preset, describe-preset-schema, NonvolatileService
// and every error sentence are driven by it.
//
// Every bit belongs to at most one option, so a store decodes in one way.
//
// An option's value is JSON as a preset writes it (true, 13, "floppy",
// [0, 1]) or text (true, 13, floppy, 0,1) as NonvolatileService carries it.

#pragma once

#include "beebium/NonvolatileStore.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace beebium::server {

// Adjacent bits of one byte of the store.
struct NvramField {
    std::uint8_t byte;
    std::uint8_t lowest_bit;
    std::uint8_t width;

    std::uint8_t mask() const {
        return static_cast<std::uint8_t>(((1u << width) - 1u) << lowest_bit);
    }
    std::uint8_t of(std::uint8_t value) const {
        return static_cast<std::uint8_t>((value & mask()) >> lowest_bit);
    }
    NvramBits holding(std::uint8_t bits) const {
        return {mask(), static_cast<std::uint8_t>((bits << lowest_bit) & mask())};
    }
};

// The numbers `min` to `max`, held in a field as `bits_at_min` upwards.
struct NvramRange {
    int min;
    int max;
    std::uint8_t bits_at_min;
};

// A number in a field. `name` is what one of several is called ("x").
struct NvramNumber {
    NvramField field;
    std::vector<NvramRange> ranges;
    std::string_view name{};
};

// One value of a flag or choice: the *CONFIGURE word for it, the value as
// text, the field's bits for it and, for a named value, what a user reads for
// it (a flag's is a switch, which needs no words).
struct NvramChoice {
    std::string_view word;
    std::string_view value;
    std::uint8_t bits;
    std::string_view label{};
};

// NvramOption::refers_to for a number that is a sideways slot's.
inline constexpr std::string_view SIDEWAYS_SLOT = "sideways_slot";

struct NvramOption {
    enum class Kind {
        Flag,     // true or false: two choices
        Choice,   // one of several names
        Number,   // a number; with `none`, or the lack of one
        Numbers,  // several numbers; with `one_for_all`, one sets them all
        Banks,    // the list of ROM banks whose bits are clear
    };

    std::string_view key;
    Kind kind;
    std::string_view label;
    std::string_view description;
    std::string_view word{};           // Number, Numbers: the *CONFIGURE word
    NvramField field{};                // Flag, Choice
    std::vector<NvramChoice> choices{};
    std::vector<NvramNumber> numbers{};
    bool one_for_all = false;
    // Numbers: what stands between them in *CONFIGURE's text. Those of a
    // separator of their own are one argument, and one number alone is the
    // last of them, the others 0: FS 254 is FS 0.254. A preset writes them as
    // an array all the same.
    char separator = ',';
    bool has_own_separator() const { return separator != ','; }
    // Number: what a user reads for each value of its ranges, in their order;
    // empty when the numbers speak for themselves.
    std::vector<std::string_view> value_labels{};
    // Number, Numbers: what the numbers are numbers of, where that is a thing
    // the machine has: SIDEWAYS_SLOT, or "" for plain numbers.
    std::string_view refers_to{};
    // Number: the choice of no number at all, a flag bit of its own.
    std::optional<NvramChoice> none{};
    NvramField none_field{};
    // Banks: the bytes holding them, eight banks each from bank 0, and the
    // words that set and clear a bank's bit.
    std::vector<std::uint8_t> bank_bytes{};
    std::string_view set_word{};
    std::string_view clear_word{};
    // The preset key that gives this instead of nvram ("" for none), and so
    // the option's place in a preset and a client's configurator.
    std::string_view preset_key{};
    // Choice: *CONFIGURE has no word for this option, but takes its choices'
    // letters after the number of the option with this key: FILE 15N.
    std::string_view suffix_of{};
    // Flag: *CONFIGURE has no word for this option, but takes its choices'
    // words, numbers, as a second number after that of the option with this
    // key: TV 0,1. Without the second it takes `second_if_absent`, or refuses
    // when that is empty.
    std::string_view second_of{};
    std::string_view second_if_absent{};
};

// Bytes no option covers, which only the byte form reaches.
struct NvramUndefinedBytes {
    std::uint8_t first;
    std::uint8_t last;
    std::string_view label;
};

struct NvramVocabulary {
    std::string_view name;
    std::vector<NvramOption> options;
    std::vector<NvramUndefinedBytes> undefined_bytes;

    const NvramOption* find(std::string_view key) const {
        for (const auto& option : options) {
            if (option.key == key) return &option;
        }
        return nullptr;
    }
};

// What a user reads for the values of the options both firmwares number alike.
// A position above 0 is a later vertical sync, and so a higher picture.
inline const std::vector<std::string_view> TV_POSITION_LABELS{
    "4 lines down", "3 lines down", "2 lines down", "1 line down",
    "Not moved",    "1 line up",    "2 lines up",   "3 lines up"};
// As *FX7 and *FX8 number them.
inline const std::vector<std::string_view> BAUD_LABELS{
    "75 baud",   "150 baud",  "300 baud",  "1200 baud",
    "2400 baud", "4800 baud", "9600 baud", "19200 baud"};
// As *FX5 numbers them.
inline const std::vector<std::string_view> PRINTER_LABELS{
    "None", "Parallel port", "Serial port", "User routine", "Network printer"};
// Bits 2 to 4 of the 6850's control register, as *FX156 takes them.
inline const std::vector<std::string_view> SERIAL_DATA_LABELS{
    "7 bits, even parity, 2 stop bits", "7 bits, odd parity, 2 stop bits",
    "7 bits, even parity, 1 stop bit",  "7 bits, odd parity, 1 stop bit",
    "8 bits, no parity, 2 stop bits",   "8 bits, no parity, 1 stop bit",
    "8 bits, even parity, 1 stop bit",  "8 bits, odd parity, 1 stop bit"};

// Acorn MOS 3.20 and 3.50 on the Master 128: the New Advanced User Guide's
// 19.5, with the encodings settled against MOS 3.20's *STATUS
// (docs/master-128.md, "The seed").
inline const NvramVocabulary& acorn_mos_3_vocabulary() {
    using Kind = NvramOption::Kind;
    static const NvramVocabulary vocabulary{
        "acorn-mos-3",
        {
            {.key = "station", .kind = Kind::Number, .label = "Econet station",
             .description = "The Econet station number the filing system takes as it starts.",
             .numbers = {{{0, 0, 8}, {{0, 254, 0}}}},
             .preset_key = "econet.station"},
            // ANFS's words, not the MOS's: they reach it by service calls &28
            // and &29.
            {.key = "fs", .kind = Kind::Numbers, .label = "File server",
             .description = "The Econet file server the machine logs on to when ANFS starts: its "
                            "network, then its station. Network 0 is the machine's own.",
             .word = "FS",
             .numbers = {{{2, 0, 8}, {{0, 255, 0}}, "network"},
                         {{1, 0, 8}, {{0, 254, 0}}, "station"}},
             .separator = '.'},
            {.key = "ps", .kind = Kind::Numbers, .label = "Printer server",
             .description = "The Econet printer server ANFS sends *PRINT output to: its network, "
                            "then its station.",
             .word = "PS",
             .numbers = {{{4, 0, 8}, {{0, 255, 0}}, "network"},
                         {{3, 0, 8}, {{0, 254, 0}}, "station"}},
             .separator = '.'},
            {.key = "file", .kind = Kind::Number, .label = "Filing system ROM",
             .description = "The ROM slot whose filing system the machine starts in.",
             .word = "FILE", .numbers = {{{5, 0, 4}, {{0, 15, 0}}}},
             .refers_to = SIDEWAYS_SLOT},
            {.key = "lang", .kind = Kind::Number, .label = "Language ROM",
             .description = "The ROM slot whose language the machine starts in.",
             .word = "LANG", .numbers = {{{5, 4, 4}, {{0, 15, 0}}}},
             .refers_to = SIDEWAYS_SLOT},
            {.key = "unplug", .kind = Kind::Banks, .label = "Unplugged ROMs",
             .description = "The ROM slots the MOS passes over as if their sockets were empty.",
             .bank_bytes = {6, 7}, .set_word = "INSERT", .clear_word = "UNPLUG"},
            {.key = "mode", .kind = Kind::Number, .label = "Screen mode",
             .description = "The screen mode after a reset; 128 to 135 are the shadow modes.",
             .word = "MODE", .numbers = {{{10, 0, 4}, {{0, 7, 0}, {128, 135, 8}}}}},
            {.key = "tv_position", .kind = Kind::Number, .label = "TV position",
             .description = "How far the picture is moved up or down the screen.",
             .word = "TV", .numbers = {{{10, 5, 3}, {{-4, -1, 4}, {0, 3, 0}}}},
             .value_labels = TV_POSITION_LABELS},
            {.key = "tv_interlace", .kind = Kind::Flag, .label = "Interlace",
             .description = "Whether the display is interlaced.",
             .field = {10, 4, 1}, .choices = {{"0", "true", 0}, {"1", "false", 1}},
             .second_of = "tv_position", .second_if_absent = "0"},
            {.key = "fdrive", .kind = Kind::Number, .label = "Floppy drive timing",
             .description = "How fast the floppy drives step from track to track; each filing "
                            "system reads the number in its own way.",
             .word = "FDRIVE", .numbers = {{{11, 0, 3}, {{0, 7, 0}}}}},
            {.key = "caps", .kind = Kind::Choice, .label = "Caps Lock",
             .description = "The keyboard's lock after a reset: Caps Lock, none, or Caps Lock "
                            "reversed by SHIFT.",
             .field = {11, 3, 3},
             .choices = {{"CAPS", "lock", 4, "Caps Lock on"},
                         {"NOCAPS", "none", 2, "Caps Lock off"},
                         {"SHCAPS", "shift", 1, "Shift reverses Caps Lock"}}},
            {.key = "dir", .kind = Kind::Flag, .label = "Load the directory",
             .description = "Whether ADFS reads the disc's directory as it starts.",
             .field = {11, 6, 1}, .choices = {{"DIR", "true", 0}, {"NODIR", "false", 1}}},
            {.key = "drive", .kind = Kind::Choice, .label = "ADFS drive",
             .description = "Whether ADFS starts on the hard disc or the floppy disc.",
             .field = {11, 7, 1},
             .choices = {{"HARD", "hard", 0, "Hard disc"}, {"FLOPPY", "floppy", 1, "Floppy disc"}}},
            {.key = "delay", .kind = Kind::Number, .label = "Keyboard repeat delay",
             .description = "How long a key is held before it repeats, in hundredths of a second.",
             .word = "DELAY", .numbers = {{{12, 0, 8}, {{0, 255, 0}}}}},
            {.key = "repeat", .kind = Kind::Number, .label = "Keyboard repeat rate",
             .description = "The time between repeats of a held key, in hundredths of a second.",
             .word = "REPEAT", .numbers = {{{13, 0, 8}, {{0, 255, 0}}}}},
            {.key = "ignore", .kind = Kind::Number, .label = "Printer ignore character",
             .description = "The code of the character not sent to the printer, or none.",
             .word = "IGNORE", .numbers = {{{14, 0, 8}, {{0, 255, 0}}}},
             .none = NvramChoice{"NOIGNORE", "none", 1, "None"}, .none_field = {15, 1, 1}},
            {.key = "tube", .kind = Kind::Flag, .label = "Use the Tube",
             .description = "Whether a coprocessor on the Tube is used.",
             .field = {15, 0, 1}, .choices = {{"TUBE", "true", 1}, {"NOTUBE", "false", 0}}},
            {.key = "baud", .kind = Kind::Number, .label = "Serial speed",
             .description = "The serial port's receive and transmit speed.",
             .word = "BAUD", .numbers = {{{15, 2, 3}, {{1, 8, 0}}}},
             .value_labels = BAUD_LABELS},
            {.key = "print", .kind = Kind::Number, .label = "Printer",
             .description = "Where printed output goes.",
             .word = "PRINT", .numbers = {{{15, 5, 3}, {{0, 4, 0}}}},
             .value_labels = PRINTER_LABELS},
            {.key = "loud", .kind = Kind::Flag, .label = "Loud bell",
             .description = "Whether the bell (VDU 7) is loud.",
             .field = {16, 1, 1}, .choices = {{"LOUD", "true", 1}, {"QUIET", "false", 0}}},
            {.key = "tube_location", .kind = Kind::Choice, .label = "Which Tube",
             .description = "The Tube the MOS uses when both the internal and the external one "
                            "have a coprocessor.",
             .field = {16, 2, 1},
             .choices = {{"INTUBE", "internal", 0, "Internal Tube"},
                         {"EXTUBE", "external", 1, "External Tube"}}},
            {.key = "scroll", .kind = Kind::Flag, .label = "Scroll",
             .description = "Whether the screen scrolls when the last character position is "
                            "written.",
             .field = {16, 3, 1}, .choices = {{"SCROLL", "true", 0}, {"NOSCROLL", "false", 1}}},
            {.key = "boot", .kind = Kind::Flag, .label = "Auto-boot",
             .description = "Whether a reset or Break boots the disc and with SHIFT does not, "
                            "the reverse of usual.",
             .field = {16, 4, 1}, .choices = {{"BOOT", "true", 1}, {"NOBOOT", "false", 0}}},
            {.key = "data", .kind = Kind::Number, .label = "Serial data format",
             .description = "The serial port's word length, parity and stop bits.",
             .word = "DATA", .numbers = {{{16, 5, 3}, {{0, 7, 0}}}},
             .value_labels = SERIAL_DATA_LABELS},
        },
        {
            {8, 8, "Edit"},
            {9, 9, "Telecommunications"},
            {17, 17, "ANFS"},
            {18, 18, "Master Compact joystick"},
            {19, 29, "Reserved"},
            {30, 45, "Sideways ROMs 0 to 15, one byte each"},
            {46, 49, "User"},
        }};
    return vocabulary;
}

// IBOS on the Computech Integra-B, measured against IBOS 1.26: each option's
// *CONFIGURE was typed and the store compared. The ranges are what it takes:
// FDRIVE to 7 where the user guide says 3, and the guide's OSMODE 5, which
// IBOS 1.26's own help leaves out.
inline const NvramVocabulary& integra_b_ibos_vocabulary() {
    using Kind = NvramOption::Kind;
    static const NvramVocabulary vocabulary{
        "integra-b-ibos",
        {
            {.key = "file", .kind = Kind::Number, .label = "Filing system ROM",
             .description = "The ROM slot whose filing system the machine starts in.",
             .word = "FILE", .numbers = {{{17, 0, 4}, {{0, 15, 0}}}},
             .refers_to = SIDEWAYS_SLOT},
            {.key = "dnfs", .kind = Kind::Choice, .label = "DNFS filing system",
             .description = "Which of its filing systems an Acorn DNFS ROM starts in, when it is "
                            "the filing system ROM.",
             .field = {16, 0, 1}, .choices = {{"D", "dfs", 1, "DFS"}, {"N", "nfs", 0, "NFS"}},
             .suffix_of = "file"},
            {.key = "lang", .kind = Kind::Numbers, .label = "Language ROM",
             .description = "The ROM slot whose language the machine starts in: without a "
                            "coprocessor, and with one.",
             .word = "LANG",
             .numbers = {{{5, 0, 4}, {{0, 15, 0}}, "alone"},
                         {{5, 4, 4}, {{0, 15, 0}}, "with_coprocessor"}},
             .one_for_all = true,
             .refers_to = SIDEWAYS_SLOT},
            {.key = "unplug", .kind = Kind::Banks, .label = "Unplugged ROMs",
             .description = "The ROM slots IBOS passes over as if their sockets were empty, as "
                            "its *INSERT and *UNPLUG set them.",
             .bank_bytes = {6, 7}, .set_word = "INSERT", .clear_word = "UNPLUG"},
            {.key = "mode", .kind = Kind::Number, .label = "Screen mode",
             .description = "The screen mode after a reset; 128 to 135 are the shadow modes.",
             .word = "MODE", .numbers = {{{10, 0, 4}, {{0, 7, 0}, {128, 135, 8}}}}},
            {.key = "tv_position", .kind = Kind::Number, .label = "TV position",
             .description = "How far the picture is moved up or down the screen.",
             .word = "TV", .numbers = {{{10, 5, 3}, {{-4, -1, 4}, {0, 3, 0}}}},
             .value_labels = TV_POSITION_LABELS},
            {.key = "tv_interlace", .kind = Kind::Flag, .label = "Interlace",
             .description = "Whether the display is interlaced.",
             .field = {10, 4, 1}, .choices = {{"0", "true", 0}, {"1", "false", 1}},
             .second_of = "tv_position"},
            {.key = "fdrive", .kind = Kind::Number, .label = "Floppy drive timing",
             .description = "How fast the floppy drives step from track to track; each filing "
                            "system reads the number in its own way.",
             .word = "FDRIVE", .numbers = {{{11, 0, 3}, {{0, 7, 0}}}}},
            {.key = "caps", .kind = Kind::Choice, .label = "Caps Lock",
             .description = "The keyboard's lock after a reset: Caps Lock, none, or Caps Lock "
                            "reversed by SHIFT.",
             .field = {11, 3, 3},
             .choices = {{"CAPS", "lock", 4, "Caps Lock on"},
                         {"NOCAPS", "none", 2, "Caps Lock off"},
                         {"SHCAPS", "shift", 1, "Shift reverses Caps Lock"}}},
            {.key = "delay", .kind = Kind::Number, .label = "Keyboard repeat delay",
             .description = "How long a key is held before it repeats, in hundredths of a second.",
             .word = "DELAY", .numbers = {{{12, 0, 8}, {{0, 255, 0}}}}},
            {.key = "repeat", .kind = Kind::Number, .label = "Keyboard repeat rate",
             .description = "The time between repeats of a held key, in hundredths of a second.",
             .word = "REPEAT", .numbers = {{{13, 0, 8}, {{0, 255, 0}}}}},
            {.key = "ignore", .kind = Kind::Number, .label = "Printer ignore character",
             .description = "The code of the character not sent to the printer.",
             .word = "IGNORE", .numbers = {{{14, 0, 8}, {{0, 255, 0}}}}},
            {.key = "tube", .kind = Kind::Flag, .label = "Use the Tube",
             .description = "Whether a coprocessor on the Tube is used.",
             .field = {15, 0, 1}, .choices = {{"TUBE", "true", 0}, {"NOTUBE", "false", 1}}},
            {.key = "baud", .kind = Kind::Number, .label = "Serial speed",
             .description = "The serial port's receive and transmit speed.",
             .word = "BAUD", .numbers = {{{15, 2, 3}, {{1, 8, 0}}}},
             .value_labels = BAUD_LABELS},
            {.key = "printer", .kind = Kind::Number, .label = "Printer",
             .description = "Where printed output goes.",
             .word = "PRINTER", .numbers = {{{15, 5, 3}, {{0, 4, 0}}}},
             .value_labels = PRINTER_LABELS},
            {.key = "boot", .kind = Kind::Flag, .label = "Auto-boot",
             .description = "Whether a reset or Break boots the disc and with SHIFT does not, "
                            "the reverse of usual.",
             .field = {16, 4, 1}, .choices = {{"BOOT", "true", 1}, {"NOBOOT", "false", 0}}},
            {.key = "data", .kind = Kind::Number, .label = "Serial data format",
             .description = "The serial port's word length, parity and stop bits.",
             .word = "DATA", .numbers = {{{16, 5, 3}, {{0, 7, 0}}}},
             .value_labels = SERIAL_DATA_LABELS},
            {.key = "osmode", .kind = Kind::Number, .label = "Operating system mode",
             .description = "The machine IBOS presents itself as.",
             .word = "OSMODE", .numbers = {{{50, 0, 3}, {{0, 5, 0}}}},
             .value_labels = {"Model B", "Model B with shadow RAM", "Model B+ 128K", "Master 128",
                              "Model B+", "Master Compact"}},
            {.key = "shx", .kind = Kind::Flag, .label = "Shadow memory exchange",
             .description = "Whether main memory is copied to shadow memory, and back, when the "
                            "screen mode changes between a shadow mode and another.",
             .field = {50, 3, 1}, .choices = {{"SHX", "true", 1}, {"NOSHX", "false", 0}}},
            {.key = "alarm", .kind = Kind::Number, .label = "Alarm sound",
             .description = "The alarm's periods, pitch and volume, as the bits of one number in "
                            "the IBOS user guide.",
             .word = "ALARM", .numbers = {{{51, 0, 6}, {{0, 63, 0}}}}},
        },
        {
            {0, 4, "No *CONFIGURE option"},
            {8, 9, "No *CONFIGURE option"},
            {18, 49, "No *CONFIGURE option"},
            {52, 126, "No *CONFIGURE option"},
            {127, 127, "Sideways RAM fitted: a bit for each pair of banks from bank 0"},
        }};
    return vocabulary;
}

// The vocabulary of `model`'s firmware, or nullptr for a model whose store
// Beebium knows only as bytes, or that has none.
inline const NvramVocabulary* nvram_vocabulary_of(std::string_view model) {
    if (model == "master-128") return &acorn_mos_3_vocabulary();
    if (model == "model-b-integra-b") return &integra_b_ibos_vocabulary();
    return nullptr;
}

// A model's store and the vocabulary over it.
struct NvramModel {
    int size = 0;
    std::vector<std::uint8_t> seed;
    const NvramVocabulary* vocabulary = nullptr;  // null: bytes only
};

// `Memory`'s, or nullptr when it has no store. Its seed is that of a machine
// with a coprocessor on its Tube when `tube_coprocessor` and the seed depends
// on it (the Integra-B's).
template <typename Memory>
const NvramModel* nvram_model(bool tube_coprocessor = false) {
    if constexpr (HasNonvolatileStore<Memory>) {
        auto made = [](const auto& seed) {
            return NvramModel{Memory::NVRAM_SIZE, {seed.begin(), seed.end()},
                              nvram_vocabulary_of(Memory::MACHINE_TYPE)};
        };
        if constexpr (requires { Memory::nvram_seed(true); }) {
            static const NvramModel with_coprocessor = made(Memory::nvram_seed(true));
            if (tube_coprocessor) return &with_coprocessor;
        }
        static const NvramModel model = made(Memory::nvram_seed());
        return &model;
    } else {
        return nullptr;
    }
}

// Configuration a launch is given: words (and, once merged, whatever lies
// beneath them), then bytes over them.
struct NvramConfiguration {
    NvramOverlay words;
    NvramOverlay bytes;

    bool empty() const { return words.empty() && bytes.empty(); }
    NvramOverlay overlay() const {
        auto all = words;
        lay_over(all, bytes);
        return all;
    }
    // Put `lower`, all of it, beneath this.
    void lay_over_baseline(const NvramOverlay& lower) {
        auto merged = lower;
        lay_over(merged, words);
        words = std::move(merged);
    }
};

inline constexpr std::string_view NO_NVRAM_MESSAGE =
    "This model keeps no non-volatile configuration.";

// An encoded value, or why it is not one, as a sentence.
struct NvramEncoding {
    NvramOverlay bits;
    std::string error;

    bool ok() const { return error.empty(); }
};

namespace nvram_vocabulary_detail {

// "a, b or c".
inline std::string either(const std::vector<std::string>& items) {
    std::string text;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) text += i + 1 == items.size() ? " or " : ", ";
        text += items[i];
    }
    return text;
}

// The ranges in order, those that run on from one another joined.
inline std::vector<std::pair<int, int>> spans_of(const NvramNumber& number) {
    std::vector<std::pair<int, int>> spans;
    for (const auto& range : number.ranges) {
        if (!spans.empty() && spans.back().second + 1 == range.min) {
            spans.back().second = range.max;
        } else {
            spans.emplace_back(range.min, range.max);
        }
    }
    return spans;
}

inline std::string ranges_text(const NvramNumber& number) {
    std::vector<std::string> spans;
    for (const auto& [min, max] : spans_of(number)) {
        spans.push_back("from " + std::to_string(min) + " to " + std::to_string(max));
    }
    return either(spans);
}

inline std::optional<std::uint8_t> encode_number(const NvramNumber& number, std::int64_t value) {
    for (const auto& range : number.ranges) {
        if (value >= range.min && value <= range.max) {
            return static_cast<std::uint8_t>(range.bits_at_min + (value - range.min));
        }
    }
    return std::nullopt;
}

inline std::optional<int> decode_number(const NvramNumber& number, std::uint8_t byte) {
    const int bits = number.field.of(byte);
    for (const auto& range : number.ranges) {
        if (bits >= range.bits_at_min && bits - range.bits_at_min <= range.max - range.min) {
            return range.min + bits - range.bits_at_min;
        }
    }
    return std::nullopt;
}

inline std::optional<std::int64_t> whole_number(std::string_view text) {
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

// A number on the command line, read as the MOS reads one: digits alone are
// decimal, and a token with a letter A-F, or after & or 0x, is hexadecimal.
inline std::optional<std::int64_t> mos_number(std::string_view text) {
    int base = 10;
    if (text.starts_with("&")) {
        text.remove_prefix(1);
        base = 16;
    } else if (text.starts_with("0x") || text.starts_with("0X")) {
        text.remove_prefix(2);
        base = 16;
    } else if (!text.starts_with("-") &&
               std::any_of(text.begin(), text.end(),
                           [](unsigned char c) { return std::isxdigit(c) && !std::isdigit(c); })) {
        base = 16;
    }
    if (base == 16 && text.starts_with("-")) return std::nullopt;
    std::int64_t value = 0;
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (text.empty() || error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

inline std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

inline std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    for (;;) {
        const auto at = text.find(separator);
        parts.push_back(trimmed(text.substr(0, at)));
        if (at == std::string_view::npos) return parts;
        text.remove_prefix(at + 1);
    }
}

inline std::string upper(std::string_view text) {
    std::string out(text);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// How numbers with a separator of their own are written: <network>.<station>.
inline std::string separated_names(const NvramOption& option) {
    std::string text;
    for (const auto& number : option.numbers) {
        if (!text.empty()) text += option.separator;
        text += "<" + std::string(number.name) + ">";
    }
    return text;
}

inline void clear_bank(const NvramOption& option, int bank, bool clear, NvramOverlay& bits) {
    const auto bit = static_cast<std::uint8_t>(1u << (bank % 8));
    lay_over(bits, option.bank_bytes[static_cast<std::size_t>(bank / 8)],
             {bit, clear ? std::uint8_t{0} : bit});
}

inline int bank_count(const NvramOption& option) {
    return static_cast<int>(option.bank_bytes.size()) * 8;
}

}  // namespace nvram_vocabulary_detail

// What `option` takes, to follow "must be".
inline std::string nvram_value_text(const NvramOption& option) {
    using namespace nvram_vocabulary_detail;
    switch (option.kind) {
        case NvramOption::Kind::Flag:
            return "true or false";
        case NvramOption::Kind::Choice: {
            std::vector<std::string> values;
            for (const auto& choice : option.choices) {
                values.push_back("\"" + std::string(choice.value) + "\"");
            }
            return either(values);
        }
        case NvramOption::Kind::Number: {
            auto text = "a number " + ranges_text(option.numbers.front());
            if (option.none) text += ", or \"" + std::string(option.none->value) + "\"";
            return text;
        }
        case NvramOption::Kind::Numbers: {
            std::string names;
            std::string ranges;
            for (const auto& number : option.numbers) {
                if (!names.empty()) {
                    names += ", ";
                    ranges += " and ";
                }
                names += number.name;
                ranges += std::string(number.name) + " " + ranges_text(number);
            }
            if (option.has_own_separator()) {
                return separated_names(option) + " (in a preset, [" + names + "]), " + ranges;
            }
            return "the numbers [" + names + "], " + ranges +
                   (option.one_for_all ? ", or one number for them all" : "");
        }
        case NvramOption::Kind::Banks:
            return "a list of ROM slots, each from 0 to " +
                   std::to_string(bank_count(option) - 1);
    }
    return {};
}

// The bits `option` occupies.
inline NvramOverlay nvram_bits_of(const NvramOption& option) {
    NvramOverlay bits;
    auto add = [&](const NvramField& field) { lay_over(bits, field.byte, {field.mask(), 0}); };
    if (!option.choices.empty()) add(option.field);
    for (const auto& number : option.numbers) add(number.field);
    if (option.none) add(option.none_field);
    for (const auto byte : option.bank_bytes) lay_over(bits, byte, {0xFF, 0});
    return bits;
}

// Whether `overlay` sets any bit of `option`'s.
inline bool nvram_touches(const NvramOverlay& overlay, const NvramOption& option) {
    for (const auto& [address, bits] : nvram_bits_of(option)) {
        const auto it = overlay.find(address);
        if (it != overlay.end() && (it->second.mask & bits.mask) != 0) return true;
    }
    return false;
}

// `value` as `option` holds it.
inline NvramEncoding encode_nvram_option(const NvramOption& option, const nlohmann::json& value) {
    using namespace nvram_vocabulary_detail;
    NvramEncoding result;
    auto refused = [&] {
        return NvramEncoding{{}, "'" + std::string(option.key) + "' must be " +
                                     nvram_value_text(option) + "."};
    };
    auto number = [&](const NvramNumber& n, const nlohmann::json& v) {
        if (!v.is_number_integer()) return false;
        const auto bits = encode_number(n, v.get<std::int64_t>());
        if (bits) lay_over(result.bits, n.field.byte, n.field.holding(*bits));
        return bits.has_value();
    };
    switch (option.kind) {
        case NvramOption::Kind::Flag:
        case NvramOption::Kind::Choice: {
            const bool flag = option.kind == NvramOption::Kind::Flag;
            if (flag ? !value.is_boolean() : !value.is_string()) return refused();
            const std::string text =
                flag ? (value.get<bool>() ? "true" : "false") : value.get<std::string>();
            for (const auto& choice : option.choices) {
                if (choice.value != text) continue;
                lay_over(result.bits, option.field.byte, option.field.holding(choice.bits));
                return result;
            }
            return refused();
        }
        case NvramOption::Kind::Number: {
            const bool none =
                option.none && value.is_string() && value.get<std::string>() == option.none->value;
            if (!none && !number(option.numbers.front(), value)) return refused();
            if (option.none) {
                const auto bits = static_cast<std::uint8_t>(none ? option.none->bits
                                                                 : option.none->bits ^ 1);
                lay_over(result.bits, option.none_field.byte, option.none_field.holding(bits));
            }
            return result;
        }
        case NvramOption::Kind::Numbers:
            if (option.one_for_all && !value.is_array()) {
                for (const auto& each : option.numbers) {
                    if (!number(each, value)) return refused();
                }
                return result;
            }
            if (option.has_own_separator() && value.is_number_integer()) {
                for (std::size_t i = 0; i < option.numbers.size(); ++i) {
                    const bool last = i + 1 == option.numbers.size();
                    if (!number(option.numbers[i], last ? value : nlohmann::json(0))) {
                        return refused();
                    }
                }
                return result;
            }
            if (!value.is_array() || value.size() != option.numbers.size()) return refused();
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (!number(option.numbers[i], value[i])) return refused();
            }
            return result;
        case NvramOption::Kind::Banks:
            if (!value.is_array()) return refused();
            for (const auto byte : option.bank_bytes) lay_over(result.bits, byte, {0xFF, 0xFF});
            for (const auto& bank : value) {
                if (!bank.is_number_integer() || bank.get<std::int64_t>() < 0 ||
                    bank.get<std::int64_t>() >= bank_count(option)) {
                    return refused();
                }
                clear_bank(option, bank.get<int>(), true, result.bits);
            }
            return result;
    }
    return refused();
}

// `option`'s value in the whole store `store`; nullopt when its bits are not
// one of its values.
inline std::optional<nlohmann::ordered_json> decode_nvram_option(
    const NvramOption& option, std::span<const std::uint8_t> store) {
    using namespace nvram_vocabulary_detail;
    using ojson = nlohmann::ordered_json;
    switch (option.kind) {
        case NvramOption::Kind::Flag:
        case NvramOption::Kind::Choice:
            for (const auto& choice : option.choices) {
                if (choice.bits != option.field.of(store[option.field.byte])) continue;
                if (option.kind == NvramOption::Kind::Flag) return ojson(choice.value == "true");
                return ojson(std::string(choice.value));
            }
            return std::nullopt;
        case NvramOption::Kind::Number: {
            if (option.none &&
                option.none_field.of(store[option.none_field.byte]) == option.none->bits) {
                return ojson(std::string(option.none->value));
            }
            const auto& number = option.numbers.front();
            const auto value = decode_number(number, store[number.field.byte]);
            return value ? std::optional<ojson>(*value) : std::nullopt;
        }
        case NvramOption::Kind::Numbers: {
            ojson values = ojson::array();
            for (const auto& number : option.numbers) {
                const auto value = decode_number(number, store[number.field.byte]);
                if (!value) return std::nullopt;
                values.push_back(*value);
            }
            return values;
        }
        case NvramOption::Kind::Banks: {
            ojson banks = ojson::array();
            for (int bank = 0; bank < bank_count(option); ++bank) {
                const auto byte = store[option.bank_bytes[static_cast<std::size_t>(bank / 8)]];
                if ((byte & (1u << (bank % 8))) == 0) banks.push_back(bank);
            }
            return banks;
        }
    }
    return std::nullopt;
}

// An option's JSON value as text: true, 13, floppy, 0,1.
inline std::string nvram_value_to_text(const nlohmann::ordered_json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (!value.is_array()) return value.dump();
    std::string text;
    for (const auto& item : value) {
        if (!text.empty()) text += ",";
        text += item.dump();
    }
    return text;
}

// The JSON value `text` is for `option`. Text that is not one comes back as a
// string, which encode_nvram_option refuses.
inline nlohmann::json nvram_value_from_text(const NvramOption& option, std::string_view text) {
    using namespace nvram_vocabulary_detail;
    text = trimmed(text);
    switch (option.kind) {
        case NvramOption::Kind::Flag:
            if (text == "true") return true;
            if (text == "false") return false;
            break;
        case NvramOption::Kind::Choice:
            break;
        case NvramOption::Kind::Number:
            if (const auto number = whole_number(text)) return *number;
            break;
        case NvramOption::Kind::Numbers:
        case NvramOption::Kind::Banks: {
            auto values = nlohmann::json::array();
            if (text.empty()) return values;
            for (const auto part : split(text, ',')) {
                const auto number = whole_number(part);
                if (!number) return std::string(text);
                values.push_back(*number);
            }
            if ((option.one_for_all || option.has_own_separator()) && values.size() == 1) {
                return values.front();
            }
            return values;
        }
    }
    return std::string(text);
}

// Why `key` is not an option of `vocabulary`'s, as a sentence. The options
// another preset key gives are listed only when `all` is given.
inline std::string unknown_nvram_option(const NvramVocabulary& vocabulary, std::string_view key,
                                        bool all = false) {
    std::string keys;
    for (const auto& option : vocabulary.options) {
        if (!all && !option.preset_key.empty()) continue;
        if (!keys.empty()) keys += ", ";
        keys += option.key;
    }
    return "'" + std::string(key) + "' is not one of this model's configuration options, which are " +
           keys + ".";
}

// The *CONFIGURE words, each with what follows it, as the MOS spells them.
inline std::vector<std::string> nvram_configure_words(const NvramVocabulary& vocabulary,
                                                      const NvramOption& option) {
    std::vector<std::string> words;
    for (const auto& choice : option.choices) {
        if (!option.suffix_of.empty()) {
            words.push_back(nvram_vocabulary_detail::upper(option.suffix_of) + " n" +
                            std::string(choice.word));
        } else if (!option.second_of.empty()) {
            words.push_back(std::string(vocabulary.find(option.second_of)->word) + " n," +
                            std::string(choice.word));
        } else {
            words.emplace_back(choice.word);
        }
    }
    if (!option.word.empty()) {
        std::string word(option.word);
        if (option.numbers.size() == 1) word += " n";
        for (std::size_t i = 0; option.numbers.size() > 1 && i < option.numbers.size(); ++i) {
            word += i == 0 ? ' ' : option.separator;
            word += option.numbers[i].name;
        }
        for (const auto& other : vocabulary.options) {
            if (other.second_of == option.key && other.second_if_absent.empty()) word += ",y";
        }
        words.push_back(std::move(word));
    }
    if (option.none) words.emplace_back(option.none->word);
    if (!option.set_word.empty()) {
        words.push_back(std::string(option.set_word) + " n");
        words.push_back(std::string(option.clear_word) + " n");
    }
    return words;
}

// *CONFIGURE's argument text, one option or several separated by commas:
// "BOOT, FILE 13, TV 0,1", in capitals or not, its numbers as mos_number
// reads them. A later one wins.
inline NvramEncoding parse_configure_words(const NvramVocabulary& vocabulary,
                                           std::string_view text) {
    using namespace nvram_vocabulary_detail;
    NvramEncoding result;
    auto failed = [](std::string message) { return NvramEncoding{{}, std::move(message)}; };
    const auto parts = split(text, ',');
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto part = parts[i];
        const auto word_end = part.find_first_of(" \t");
        const std::string word = upper(part.substr(0, word_end));
        auto argument = word_end == std::string_view::npos ? std::string_view{}
                                                           : trimmed(part.substr(word_end));
        if (word.empty()) return failed("A *CONFIGURE option is missing in '" + std::string(text) + "'.");

        bool found = false;
        for (const auto& option : vocabulary.options) {
            auto takes_no_value = [&] {
                return failed(word + " takes no value, so '" + std::string(part) + "' is not one.");
            };
            for (const auto& choice : option.choices) {
                if (choice.word != word || !option.suffix_of.empty() ||
                    !option.second_of.empty()) {
                    continue;
                }
                if (!argument.empty()) return takes_no_value();
                lay_over(result.bits, option.field.byte, option.field.holding(choice.bits));
                found = true;
            }
            if (option.none && option.none->word == word) {
                if (!argument.empty()) return takes_no_value();
                lay_over(result.bits, encode_nvram_option(option, std::string(option.none->value)).bits);
                found = true;
            }
            if (!option.clear_word.empty() &&
                (option.set_word == word || option.clear_word == word)) {
                const auto bank = mos_number(argument);
                if (!bank || *bank < 0 || *bank >= bank_count(option)) {
                    return failed(word + " needs a ROM slot from 0 to " +
                                  std::to_string(bank_count(option) - 1) + ".");
                }
                clear_bank(option, static_cast<int>(*bank), option.clear_word == word, result.bits);
                found = true;
            }
            if (!option.word.empty() && option.word == word) {
                // A letter after the number is another option's value, and so
                // not a hexadecimal digit here.
                for (const auto& other : vocabulary.options) {
                    if (other.suffix_of != option.key || argument.size() < 2) continue;
                    for (const auto& choice : other.choices) {
                        if (upper(argument.substr(argument.size() - 1)) != choice.word) continue;
                        lay_over(result.bits, other.field.byte, other.field.holding(choice.bits));
                        argument = trimmed(argument.substr(0, argument.size() - 1));
                        break;
                    }
                }
                // Several numbers are themselves separated by commas, unless
                // they have a separator of their own.
                const bool own_separator = option.has_own_separator();
                auto pieces = own_separator ? split(argument, option.separator)
                                            : std::vector<std::string_view>{};
                if (pieces.size() == 1) pieces.insert(pieces.begin(), option.numbers.size() - 1, "0");
                auto values = nlohmann::json::array();
                std::string ranges;
                bool good = !own_separator || pieces.size() == option.numbers.size();
                for (std::size_t n = 0; n < option.numbers.size(); ++n) {
                    const auto& number = option.numbers[n];
                    if (own_separator) {
                        argument = n < pieces.size() ? pieces[n] : std::string_view{};
                    } else if (n > 0) {
                        argument = i + 1 < parts.size() ? parts[i + 1] : std::string_view{};
                    }
                    auto value = mos_number(argument);
                    if (n > 0 && option.one_for_all && !value) {
                        values.push_back(values.front());
                        continue;
                    }
                    // A negative number as the MOS takes it, 255 for -1.
                    if (value && *value > 127 && *value < 256 && number.ranges.front().min < 0) {
                        *value -= 256;
                    }
                    if (n > 0 && value && !own_separator) ++i;
                    good = good && value && encode_number(number, *value).has_value();
                    values.push_back(value.value_or(0));
                    if (n > 0) ranges += " and ";
                    if (!number.name.empty()) ranges += std::string(number.name) + " ";
                    ranges += ranges_text(number);
                }
                // A second number is another option's value.
                for (const auto& other : vocabulary.options) {
                    if (other.second_of != option.key) continue;
                    auto second = std::string(other.second_if_absent);
                    if (i + 1 < parts.size()) {
                        if (const auto given = mos_number(parts[i + 1])) {
                            second = std::to_string(*given);
                            ++i;
                        }
                    }
                    std::vector<std::string> takes;
                    bool known = false;
                    for (const auto& choice : other.choices) {
                        takes.emplace_back(choice.word);
                        if (choice.word != second) continue;
                        lay_over(result.bits, other.field.byte, other.field.holding(choice.bits));
                        known = true;
                    }
                    good = good && known;
                    ranges += (other.second_if_absent.empty() ? ", and a second, "
                                                              : ", and takes a second, ") +
                              either(takes);
                }
                if (!good) {
                    std::string needs = option.numbers.size() == 1 ? "a number " : "numbers, ";
                    if (own_separator) needs = separated_names(option) + ", ";
                    return failed(word + " needs " + needs + ranges + ".");
                }
                const auto encoded = encode_nvram_option(
                    option, option.numbers.size() == 1 ? values.front() : values);
                lay_over(result.bits, encoded.bits);
                found = true;
            }
            if (found) break;
        }
        if (!found) {
            std::string words;
            for (const auto& option : vocabulary.options) {
                for (const auto& known : nvram_configure_words(vocabulary, option)) {
                    if (!words.empty()) words += ", ";
                    words += known;
                }
            }
            return failed("'" + std::string(part) +
                          "' is not a *CONFIGURE option of this model; they are " + words + ".");
        }
    }
    return result;
}

// --nvram-byte's <address>=<value>, each as mos_number reads it.
inline NvramEncoding parse_nvram_byte(const NvramModel& model, std::string_view text) {
    using nvram_vocabulary_detail::mos_number;
    const auto equals = text.find('=');
    const auto address = mos_number(text.substr(0, equals));
    const auto value = equals == std::string_view::npos ? std::nullopt
                                                        : mos_number(text.substr(equals + 1));
    if (!address || !value || *value < 0 || *value > 255) {
        return {{}, "'" + std::string(text) +
                        "' is not <address>=<value>, a byte's address and its value from 0 to 255."};
    }
    if (*address < 0 || *address >= model.size) {
        return {{}, "Byte " + std::to_string(*address) +
                        " is beyond this model's non-volatile store, which is bytes 0 to " +
                        std::to_string(model.size - 1) + "."};
    }
    NvramEncoding result;
    result.bits[static_cast<std::uint8_t>(*address)] = {0xFF, static_cast<std::uint8_t>(*value)};
    return result;
}

// The whole store: `overlay` over `model`'s seed.
inline std::vector<std::uint8_t> nvram_image(const NvramModel& model, const NvramOverlay& overlay) {
    auto image = model.seed;
    for (const auto& [address, bits] : overlay) {
        if (address < image.size()) image[address] = bits.over(image[address]);
    }
    return image;
}

// `overlay` as a preset's nvram key writes it: the options it touches as
// words, and as bytes what the words do not say. With `every`, every option,
// the seed's values filled in, and both objects even when empty. The station
// is the econet key's when `station_given`.
inline nlohmann::ordered_json nvram_document(const NvramModel& model, const NvramOverlay& overlay,
                                             bool every, bool station_given) {
    using ojson = nlohmann::ordered_json;
    const auto image = nvram_image(model, overlay);
    ojson document = ojson::object();
    NvramOverlay said;     // what the words written say
    NvramOverlay defined;  // the bits some option has
    std::optional<std::uint8_t> station_byte;
    if (model.vocabulary) {
        ojson words = ojson::object();
        for (const auto& option : model.vocabulary->options) {
            if (!option.preset_key.empty()) {
                station_byte = option.numbers.front().field.byte;
                continue;
            }
            lay_over(defined, nvram_bits_of(option));
            if (!every && !nvram_touches(overlay, option)) continue;
            const auto value = decode_nvram_option(option, image);
            if (!value) continue;
            lay_over(said, encode_nvram_option(option, nlohmann::json(*value)).bits);
            words[std::string(option.key)] = *value;
        }
        if (every || !words.empty()) document["configure"] = std::move(words);
    }
    const auto as_said = nvram_image(model, said);
    ojson bytes = ojson::object();
    for (const auto& [address, bits] : overlay) {
        if (address >= image.size() || (station_given && address == station_byte)) continue;
        // A byte of no option's is written as it was given, one of an
        // option's only when the words leave it wrong.
        if (defined.contains(address) && image[address] == as_said[address]) continue;
        bytes[std::to_string(address)] = image[address];
    }
    if (every || !bytes.empty()) document["bytes"] = std::move(bytes);
    return document;
}

// describe-preset-schema's nvram section (its label is the key registry's).
inline nlohmann::ordered_json nvram_schema(const NvramModel& model) {
    using ojson = nlohmann::ordered_json;
    ojson section{{"type", "nvram"}, {"size", model.size}};
    section["vocabulary"] = model.vocabulary ? ojson(std::string(model.vocabulary->name)) : ojson(nullptr);
    ojson options = ojson::array();
    ojson undefined = ojson::array();
    auto ranges = [](const NvramNumber& number) {
        ojson out = ojson::array();
        for (const auto& [min, max] : nvram_vocabulary_detail::spans_of(number)) {
            out.push_back({{"min", min}, {"max", max}});
        }
        return out;
    };
    auto values = [](const NvramOption& option) {
        ojson out = ojson::array();
        auto label = option.value_labels.begin();
        for (const auto& range : option.numbers.front().ranges) {
            for (int n = range.min; n <= range.max && label != option.value_labels.end(); ++n) {
                out.push_back({{"value", n}, {"label", std::string(*label++)}});
            }
        }
        return out;
    };
    auto choice_json = [](const NvramOption& option, const NvramChoice& choice) {
        ojson entry{{"value", option.kind == NvramOption::Kind::Flag
                                  ? ojson(choice.value == "true")
                                  : ojson(std::string(choice.value))}};
        if (!choice.label.empty()) entry["label"] = std::string(choice.label);
        entry["configure"] = std::string(choice.word);
        return entry;
    };
    if (model.vocabulary) {
        for (const auto& option : model.vocabulary->options) {
            ojson entry{{"key", std::string(option.key)}, {"label", std::string(option.label)}};
            switch (option.kind) {
                case NvramOption::Kind::Flag:
                case NvramOption::Kind::Choice:
                    entry["kind"] = option.kind == NvramOption::Kind::Flag ? "flag" : "choice";
                    entry["choices"] = ojson::array();
                    for (const auto& choice : option.choices) {
                        entry["choices"].push_back(choice_json(option, choice));
                    }
                    break;
                case NvramOption::Kind::Number:
                    entry["kind"] = "number";
                    entry["ranges"] = ranges(option.numbers.front());
                    if (!option.value_labels.empty()) {
                        entry["values"] = values(option);
                    }
                    if (option.none) entry["none"] = choice_json(option, *option.none);
                    break;
                case NvramOption::Kind::Numbers:
                    entry["kind"] = "numbers";
                    if (option.one_for_all) entry["one_for_all"] = true;
                    if (option.has_own_separator()) {
                        entry["separator"] = std::string(1, option.separator);
                    }
                    entry["numbers"] = ojson::array();
                    for (const auto& number : option.numbers) {
                        entry["numbers"].push_back(
                            {{"name", std::string(number.name)}, {"ranges", ranges(number)}});
                    }
                    break;
                case NvramOption::Kind::Banks:
                    entry["kind"] = "banks";
                    entry["ranges"] = ojson::array(
                        {{{"min", 0}, {"max", nvram_vocabulary_detail::bank_count(option) - 1}}});
                    break;
            }
            if (!option.refers_to.empty()) entry["refers_to"] = std::string(option.refers_to);
            entry["configure"] = nvram_configure_words(*model.vocabulary, option);
            const auto value = decode_nvram_option(option, model.seed);
            entry["default"] = value ? *value : ojson(nullptr);
            ojson occupies = ojson::array();
            for (const auto& [address, bits] : nvram_bits_of(option)) {
                ojson numbers = ojson::array();
                for (int bit = 0; bit < 8; ++bit) {
                    if (bits.mask & (1u << bit)) numbers.push_back(bit);
                }
                occupies.push_back({{"byte", address}, {"bits", numbers}});
            }
            entry["occupies"] = std::move(occupies);
            if (!option.preset_key.empty()) entry["preset_key"] = std::string(option.preset_key);
            entry["description"] = std::string(option.description);
            options.push_back(std::move(entry));
        }
        for (const auto& bytes : model.vocabulary->undefined_bytes) {
            undefined.push_back({{"first", bytes.first}, {"last", bytes.last},
                                 {"label", std::string(bytes.label)}});
        }
    } else if (model.size > 0) {
        undefined.push_back({{"first", 0}, {"last", model.size - 1}, {"label", "Every byte"}});
    }
    section["options"] = std::move(options);
    section["undefined_bytes"] = std::move(undefined);
    section["description"] =
        "The battery-backed memory the firmware reads its start-up options from at a reset. "
        "configure sets options by name; bytes sets whole bytes by address, over them";
    return section;
}

}  // namespace beebium::server
