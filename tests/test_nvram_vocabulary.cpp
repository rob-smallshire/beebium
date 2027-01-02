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

// The non-volatile configuration vocabularies (NvramVocabulary.hpp): that the
// Master's seed decodes to what MOS 3.20's *STATUS prints, that every option
// encodes into its own bits and decodes back, and the command line's forms.

#include <beebium/Machines.hpp>
#include <beebium/server/NvramVocabulary.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <map>
#include <set>
#include <string>
#include <vector>

using namespace beebium;
using namespace beebium::server;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
using ojson = nlohmann::ordered_json;

namespace {

const NvramModel& master() { return *nvram_model<Master128Hardware>(); }
const NvramVocabulary& words() { return *master().vocabulary; }

ojson decoded(const std::vector<std::uint8_t>& store, const char* key) {
    const auto value = decode_nvram_option(*words().find(key), store);
    REQUIRE(value.has_value());
    return *value;
}

// Every setting of `store` as MOS 3.20's *STATUS prints it, in its order.
std::vector<std::string> status(const std::vector<std::uint8_t>& store) {
    auto line_of = [](std::string line, const std::string& value) {
        line.resize(9, ' ');
        return line + value;
    };
    auto named = [&](const char* name, const char* key) {
        return line_of(name, nvram_value_to_text(decoded(store, key)));
    };
    auto flag = [&](const char* key, const char* on, const char* off) {
        return std::string(decoded(store, key).get<bool>() ? on : off);
    };
    auto choice = [&](const char* key, std::map<std::string, std::string> names) {
        return names.at(decoded(store, key).get<std::string>());
    };
    return {named("Baud", "baud"),
            flag("boot", "Boot", "No Boot"),
            choice("caps", {{"lock", "Caps"}, {"none", "No Caps"}, {"shift", "Sh Caps"}}),
            named("Data", "data"),
            named("Delay", "delay"),
            flag("dir", "Directory", "No Directory"),
            choice("tube_location", {{"internal", "Internal Tube"}, {"external", "External Tube"}}),
            named("FDrive", "fdrive"),
            named("File", "file"),
            choice("drive", {{"hard", "Hard"}, {"floppy", "Floppy"}}),
            named("Ignore", "ignore"),
            named("Lang", "lang"),
            named("Mode", "mode"),
            flag("tube", "Tube", "No Tube"),
            flag("loud", "Loud", "Quiet"),
            named("Print", "print"),
            named("Repeat", "repeat"),
            flag("scroll", "Scroll", "No Scroll"),
            line_of("TV", nvram_value_to_text(decoded(store, "tv_position")) +
                              (decoded(store, "tv_interlace").get<bool>() ? ",0" : ",1"))};
}

std::vector<std::uint8_t> configured(const std::string& text) {
    const auto encoded = parse_configure_words(words(), text);
    INFO(encoded.error);
    REQUIRE(encoded.ok());
    return nvram_image(master(), encoded.bits);
}

std::string refusal(const std::string& text) {
    return parse_configure_words(words(), text).error;
}

}  // namespace

TEST_CASE("the Welcome Guide seed decodes to the text MOS 3.20's *STATUS prints",
          "[nvram][vocabulary]") {
    // docs/master-128.md, "The seed".
    CHECK(status(master().seed) ==
          std::vector<std::string>{"Baud     4", "No Boot", "Caps", "Data     4", "Delay    50",
                                   "No Directory", "Internal Tube", "FDrive   3", "File     13",
                                   "Floppy", "Ignore   10", "Lang     12", "Mode     7", "Tube",
                                   "Loud", "Print    1", "Repeat   10", "Scroll", "TV       0,1"});
}

TEST_CASE("no bit belongs to two options, and every byte is an option's or labelled",
          "[nvram][vocabulary]") {
    const auto& model = *GENERATE(nvram_model<Master128Hardware>(),
                                  nvram_model<ModelBIntegraBHardware>());
    const auto& vocabulary = *model.vocabulary;
    INFO(vocabulary.name);
    NvramOverlay taken;
    for (const auto& option : vocabulary.options) {
        INFO(option.key);
        for (const auto& [address, bits] : nvram_bits_of(option)) {
            REQUIRE(address < model.size);
            CHECK((taken[address].mask & bits.mask) == 0);
            taken[address].mask |= bits.mask;
        }
    }
    for (const auto& bytes : vocabulary.undefined_bytes) {
        for (int address = bytes.first; address <= bytes.last; ++address) {
            INFO(address);
            CHECK_FALSE(taken.contains(static_cast<std::uint8_t>(address)));
            taken[static_cast<std::uint8_t>(address)].mask = 0xFF;
        }
    }
    CHECK(taken.size() == static_cast<std::size_t>(model.size));
}

TEST_CASE("every value of every option encodes into its bits and decodes back",
          "[nvram][vocabulary]") {
    const auto& model = *GENERATE(nvram_model<Master128Hardware>(),
                                  nvram_model<ModelBIntegraBHardware>());
    const auto& vocabulary = *model.vocabulary;
    INFO(vocabulary.name);
    for (const auto& option : vocabulary.options) {
        INFO(option.key);
        std::vector<json> values;
        for (const auto& choice : option.choices) {
            values.push_back(nvram_value_from_text(option, choice.value));
        }
        if (option.none) values.push_back(std::string(option.none->value));
        if (option.kind == NvramOption::Kind::Number) {
            for (const auto& range : option.numbers.front().ranges) {
                for (int n = range.min; n <= range.max; ++n) values.push_back(n);
            }
        }
        if (option.kind == NvramOption::Kind::Numbers) {
            for (const auto& first : option.numbers[0].ranges) {
                for (const auto& second : option.numbers[1].ranges) {
                    values.push_back({first.min, second.max});
                    values.push_back({first.max, second.min});
                }
            }
        }
        if (option.kind == NvramOption::Kind::Banks) {
            values = {json::array(), {0}, {4, 5}, {7, 8, 15}};
        }
        REQUIRE(values.size() > 1);
        for (const auto& value : values) {
            INFO(value.dump());
            const auto encoded = encode_nvram_option(option, value);
            REQUIRE(encoded.ok());
            for (const auto& [address, bits] : encoded.bits) {
                CHECK((bits.mask & ~nvram_bits_of(option).at(address).mask) == 0);
            }
            const auto back = decode_nvram_option(option, nvram_image(model, encoded.bits));
            REQUIRE(back.has_value());
            CHECK(json(*back) == value);
            CHECK(nvram_value_from_text(option, nvram_value_to_text(*back)) == value);
        }
    }
}

TEST_CASE("every named value has a label a user reads", "[nvram][vocabulary]") {
    for (const auto* vocabulary : {&acorn_mos_3_vocabulary(), &integra_b_ibos_vocabulary()}) {
        for (const auto& option : vocabulary->options) {
            INFO(vocabulary->name << " " << option.key);
            auto named = option.kind == NvramOption::Kind::Choice ? option.choices
                                                                  : std::vector<NvramChoice>{};
            if (option.none) named.push_back(*option.none);
            for (const auto& choice : named) {
                INFO(choice.value);
                REQUIRE_FALSE(choice.label.empty());
                CHECK(choice.label != choice.value);
                CHECK(choice.label.back() != '.');
            }
        }
    }
}

TEST_CASE("an option's values, where the schema names them, are every value it takes",
          "[nvram][vocabulary][schema]") {
    const auto& model = *GENERATE(nvram_model<Master128Hardware>(),
                                  nvram_model<ModelBIntegraBHardware>());
    INFO(model.vocabulary->name);
    const auto schema = nvram_schema(model);
    std::vector<std::string> named;
    for (const auto& option : schema.at("options")) {
        if (!option.contains("values")) continue;
        INFO(option.at("key"));
        named.push_back(option.at("key"));
        CHECK(option.at("kind") == "number");
        std::vector<int> taken;
        for (const auto& range : option.at("ranges")) {
            for (int n = range.at("min"); n <= range.at("max"); ++n) taken.push_back(n);
        }
        std::vector<int> values;
        std::set<std::string> labels;
        for (const auto& value : option.at("values")) {
            CHECK(value.size() == 2);
            values.push_back(value.at("value"));
            labels.insert(value.at("label").get<std::string>());
        }
        CHECK(values == taken);
        CHECK(labels.size() == values.size());  // no two alike
        CHECK_FALSE(labels.contains(""));
    }
    const auto expected =
        model.size == 50
            ? std::vector<std::string>{"tv_position", "baud", "print", "data"}
            : std::vector<std::string>{"tv_position", "baud", "printer", "data", "osmode"};
    CHECK(named == expected);
}

TEST_CASE("the schema marks the options whose numbers are sideways slots",
          "[nvram][vocabulary][schema]") {
    const auto& model = *GENERATE(nvram_model<Master128Hardware>(),
                                  nvram_model<ModelBIntegraBHardware>());
    INFO(model.vocabulary->name);
    const auto schema = nvram_schema(model);
    std::vector<std::string> marked;
    for (const auto& option : schema.at("options")) {
        if (!option.contains("refers_to")) continue;
        INFO(option.at("key"));
        marked.push_back(option.at("key"));
        CHECK(option.at("refers_to") == "sideways_slot");
        // Every number it takes, of each it holds, is one of the sixteen.
        std::vector<json> ranges;
        if (option.at("kind") == "numbers") {
            for (const auto& number : option.at("numbers")) ranges.push_back(number.at("ranges"));
        } else {
            REQUIRE(option.at("kind") == "number");
            ranges.push_back(option.at("ranges"));
        }
        CHECK_FALSE(ranges.empty());
        for (const auto& number_ranges : ranges) {
            CHECK_FALSE(number_ranges.empty());
            for (const auto& range : number_ranges) {
                CHECK(range.at("min") >= 0);
                CHECK(range.at("max") <= 15);
            }
        }
    }
    CHECK(marked == std::vector<std::string>{"file", "lang"});
}

TEST_CASE("a named value's label is what the firmware makes of the number",
          "[nvram][vocabulary][schema]") {
    const auto& model = *GENERATE(nvram_model<Master128Hardware>(),
                                  nvram_model<ModelBIntegraBHardware>());
    const auto schema = nvram_schema(model);
    auto label = [&](const std::string& key, int value) -> std::string {
        for (const auto& option : schema.at("options")) {
            if (option.at("key") != key) continue;
            for (const auto& named : option.at("values")) {
                if (named.at("value") == value) return named.at("label");
            }
        }
        return {};
    };
    // A greater number is a later vertical sync, and so a higher picture.
    CHECK(label("tv_position", -4) == "4 lines down");
    CHECK(label("tv_position", -1) == "1 line down");
    CHECK(label("tv_position", 0) == "Not moved");
    CHECK(label("tv_position", 3) == "3 lines up");
    CHECK(label("baud", 1) == "75 baud");
    CHECK(label("baud", 4) == "1200 baud");
    CHECK(label("baud", 8) == "19200 baud");
    CHECK(label("data", 0) == "7 bits, even parity, 2 stop bits");
    CHECK(label("data", 4) == "8 bits, no parity, 2 stop bits");
    CHECK(label("data", 7) == "8 bits, odd parity, 1 stop bit");
    const std::string printer = model.size == 50 ? "print" : "printer";
    CHECK(label(printer, 0) == "None");
    CHECK(label(printer, 1) == "Parallel port");
    CHECK(label(printer, 4) == "Network printer");
    if (model.size == 128) {
        CHECK(label("osmode", 0) == "Model B");
        CHECK(label("osmode", 3) == "Master 128");
        CHECK(label("osmode", 5) == "Master Compact");
    }
}

TEST_CASE("the encodings are the New Advanced User Guide's", "[nvram][vocabulary]") {
    CHECK(configured("FILE 9")[5] == 0xC9);
    CHECK(configured("LANG 3")[5] == 0x3D);
    CHECK(configured("UNPLUG 9")[7] == 0xFD);
    CHECK(configured("MODE 0")[10] == 0x10);
    CHECK(configured("MODE 135")[10] == 0x1F);
    CHECK(configured("TV -4,0")[10] == 0x87);
    CHECK(configured("TV 255,1")[10] == 0xF7);
    CHECK(configured("SHCAPS")[11] == 0xCB);
    CHECK(configured("NOCAPS")[11] == 0xD3);
    CHECK(configured("HARD, DIR, FDRIVE 0")[11] == 0x20);
    CHECK(configured("NOIGNORE")[15] == 0x2F);
    CHECK(configured("NOIGNORE, IGNORE 0")[15] == 0x2D);
    CHECK(configured("BAUD 8, NOTUBE")[15] == 0x3C);
    CHECK(configured("BOOT")[16] == 0x92);
    CHECK(configured("QUIET,EXTUBE,NOSCROLL,DATA 0")[16] == 0x0C);
}

TEST_CASE("the configure option takes *CONFIGURE's text, in any case, a later option winning",
          "[nvram][vocabulary][cli]") {
    CHECK(configured("boot, File 13,hard") == configured("HARD,FILE 13,BOOT"));
    CHECK(configured("BOOT,NOBOOT") == master().seed);
    CHECK(configured("TV 1,0, BOOT") == configured("BOOT, TV 1, 0"));
    CHECK(configured("UNPLUG 4, UNPLUG 5, INSERT 4") == configured("UNPLUG 5"));
}

TEST_CASE("TV sets the picture's position and its interlace", "[nvram][vocabulary][cli]") {
    const auto moved = configured("TV -1,1");
    CHECK(decoded(moved, "tv_position") == -1);
    CHECK(decoded(moved, "tv_interlace") == false);
    CHECK(decoded(configured("TV 3,0"), "tv_interlace") == true);
    // MOS 3.20, given no second number, takes it as 0 whatever it was; each
    // byte is what it wrote when the command was typed.
    CHECK(configured("TV 3")[10] == 0x67);
    CHECK(configured("TV 254")[10] == 0xC7);
    CHECK(configured("TV 3, BOOT") == configured("BOOT, TV 3,0"));
}

TEST_CASE("TV's words say whether the firmware takes one number", "[nvram][vocabulary][schema]") {
    auto configure_words = [](const NvramModel& model, const char* key) {
        return nvram_configure_words(*model.vocabulary, *model.vocabulary->find(key));
    };
    using Words = std::vector<std::string>;
    const auto& integra_b = *nvram_model<ModelBIntegraBHardware>();
    CHECK(configure_words(master(), "tv_position") == Words{"TV n"});
    CHECK(configure_words(integra_b, "tv_position") == Words{"TV n,y"});
    for (const auto* model : {&master(), &integra_b}) {
        CHECK(configure_words(*model, "tv_interlace") == Words{"TV n,0", "TV n,1"});
    }
}

TEST_CASE("FS and PS take a network and a station as ANFS does", "[nvram][vocabulary][cli][anfs]") {
    const auto store = configured("FS 3.200, PS 5.17");
    CHECK(std::vector<std::uint8_t>(store.begin() + 1, store.begin() + 5) ==
          std::vector<std::uint8_t>{200, 3, 17, 5});
    CHECK(decoded(store, "fs") == ojson{3, 200});
    CHECK(decoded(store, "ps") == ojson{5, 17});
    // A station alone keeps the network, as ANFS's own *FS does.
    CHECK(configured("FS 3.200, FS 42, BOOT") == configured("BOOT, FS 3.42"));
    CHECK(configured("FS 42") == configured("FS 0.42"));  // the seed's network
    CHECK(configured("PS 5.17, PS 9") == configured("PS 5.9"));
    CHECK(configured("fs &3 . &C8") == configured("FS 3.200"));
    CHECK(configured("PS 254.254")[4] == 254);
    for (const char* text : {"FS", "FS 3.", "FS .200", "FS 1.2.3", "FS 255.1", "FS 256.1", "FS 0.255",
                             "FS 255", "FS 3,200"}) {
        INFO(text);
        CHECK_FALSE(refusal(text).empty());
    }
    CHECK(refusal("PS 1.255") ==
          "PS needs <network>.<station>, network from 0 to 254 and station from 0 to 254.");

    // A preset's value is the array; a number alone is a station again,
    // and the dot is *CONFIGURE's only.
    const auto& fs = *words().find("fs");
    const auto bare = encode_nvram_option(fs, 254);
    REQUIRE(bare.ok());
    CHECK(decoded(nvram_image(master(), bare.bits), "fs") == ojson{0, 254});
    auto over = parse_configure_words(words(), "FS 3.200").bits;
    lay_over(over, bare.bits);
    CHECK(decoded(nvram_image(master(), over), "fs") == ojson{3, 254});
    CHECK(nvram_value_from_text(fs, "254") == 254);
    for (const auto& value : {json("0.254"), json(255), json{1, 255}, json{255, 1}, json{1}, json{1, 2, 3}}) {
        INFO(value.dump());
        CHECK(encode_nvram_option(fs, value).error ==
              "'fs' must be <network>.<station> (in a preset, [network, station]), network from "
              "0 to 254 and station from 0 to 254.");
    }
}

TEST_CASE("the schema gives the separator of numbers a comma does not separate",
          "[nvram][vocabulary][schema][anfs]") {
    const auto& model = *GENERATE(nvram_model<Master128Hardware>(),
                                  nvram_model<ModelBIntegraBHardware>());
    INFO(model.vocabulary->name);
    std::map<std::string, std::string> separators;
    const auto schema = nvram_schema(model);
    for (const auto& option : schema.at("options")) {
        if (!option.contains("separator")) continue;
        CHECK(option.at("kind") == "numbers");
        separators[option.at("key")] = option.at("separator");
    }
    const auto expected = model.size == 50
                              ? std::map<std::string, std::string>{{"fs", "."}, {"ps", "."}}
                              : std::map<std::string, std::string>{};
    CHECK(separators == expected);
    if (model.size == 50) {
        CHECK(nvram_configure_words(words(), *words().find("fs")) ==
              std::vector<std::string>{"FS network.station"});
    }
}

TEST_CASE("the configure option reads a number as the MOS does", "[nvram][vocabulary][cli]") {
    CHECK(configured("UNPLUG 10") == configured("UNPLUG A"));
    CHECK(configured("UNPLUG 10") == configured("UNPLUG &a"));
    CHECK(configured("UNPLUG 10") == configured("UNPLUG 0xA"));
    CHECK(configured("DELAY 50") != configured("DELAY &50"));
    CHECK(configured("DELAY &50")[12] == 0x50);
    CHECK_THAT(refusal("UNPLUG G"), ContainsSubstring("UNPLUG needs a ROM slot from 0 to 15"));
    CHECK_THAT(refusal("FILE 1Z"), ContainsSubstring("FILE needs a number from 0 to 15"));
}

TEST_CASE("the configure option says what is wrong in a sentence", "[nvram][vocabulary][cli]") {
    CHECK_THAT(refusal("BOOTS"), ContainsSubstring("'BOOTS' is not a *CONFIGURE option"));
    CHECK_THAT(refusal("BOOTS"), ContainsSubstring("BOOT, NOBOOT"));
    CHECK_THAT(refusal("BOOT 1"), ContainsSubstring("BOOT takes no value"));
    CHECK(refusal("MODE 8") == "MODE needs a number from 0 to 7 or from 128 to 135.");
    CHECK(refusal("FILE") == "FILE needs a number from 0 to 15.");
    for (const char* text : {"TV", "TV 4", "TV 0,2", "TV 0,-1"}) {
        INFO(text);
        CHECK(refusal(text) == "TV needs a number from -4 to 3, and takes a second, 0 or 1.");
    }
    CHECK_THAT(refusal("0"), ContainsSubstring("'0' is not a *CONFIGURE option"));
    CHECK_THAT(refusal("BOOT,,FILE 9"), ContainsSubstring("option is missing"));
    CHECK_FALSE(refusal("").empty());
}

TEST_CASE("the nvram-byte option reads the three spellings of a byte alike", "[nvram][vocabulary][cli]") {
    const NvramOverlay expected{{16, {0xFF, 12}}};
    for (const char* text : {"16=12", "16=&C", "16=0xC", "16=C", "&10=12", "0x10=0xc"}) {
        INFO(text);
        const auto parsed = parse_nvram_byte(master(), text);
        CHECK(parsed.ok());
        CHECK(parsed.bits == expected);
    }
    for (const char* text : {"16", "16=", "=1", "16=256", "16=-1", "16=G", "1 6=3"}) {
        INFO(text);
        CHECK_THAT(parse_nvram_byte(master(), text).error,
                   ContainsSubstring("is not <address>=<value>"));
    }
    CHECK_THAT(parse_nvram_byte(master(), "50=1").error, ContainsSubstring("bytes 0 to 49"));
}

TEST_CASE("an option's refusal names it and what it takes", "[nvram][vocabulary]") {
    auto error = [](const char* key, const json& value) {
        return encode_nvram_option(*words().find(key), value).error;
    };
    CHECK(error("boot", "yes") == "'boot' must be true or false.");
    CHECK(error("drive", "tape") == "'drive' must be \"hard\" or \"floppy\".");
    CHECK(error("mode", 8) == "'mode' must be a number from 0 to 7 or from 128 to 135.");
    CHECK(error("ignore", 256) == "'ignore' must be a number from 0 to 255, or \"none\".");
    CHECK(error("tv_position", 4) == "'tv_position' must be a number from -4 to 3.");
    CHECK(error("tv_interlace", 1) == "'tv_interlace' must be true or false.");
    CHECK(error("unplug", {16}) == "'unplug' must be a list of ROM slots, each from 0 to 15.");
    CHECK(error("file", 1.5) == "'file' must be a number from 0 to 15.");
}

TEST_CASE("nvram_document writes words for what they say and bytes for the rest",
          "[nvram][vocabulary]") {
    auto document = [](const std::string& configure, std::vector<std::string> bytes,
                       bool every = false) {
        auto overlay = configure.empty() ? NvramOverlay{}
                                         : parse_configure_words(words(), configure).bits;
        for (const auto& byte : bytes) lay_over(overlay, parse_nvram_byte(master(), byte).bits);
        return nvram_document(master(), overlay, every, false);
    };
    CHECK(document("", {}) == ojson::object());
    CHECK(document("BOOT, UNPLUG 5", {"46=255", "30=1"}) ==
          ojson{{"configure", {{"unplug", {5}}, {"boot", true}}},
                {"bytes", {{"30", 1}, {"46", 255}}}});
    // A whole byte the words cover is written as words.
    CHECK(document("", {"5=0x3D"}) == ojson{{"configure", {{"file", 13}, {"lang", 3}}}});
    // Printer 7 is no option's value, so its byte stays a byte; byte 16's
    // unused bit likewise.
    CHECK(document("", {"15=0xEC"}).at("bytes") == ojson{{"15", 0xEC}});
    CHECK(document("", {"16=0x83"}).at("bytes") == ojson{{"16", 0x83}});
    const auto every = document("", {}, true);
    CHECK(every.at("configure").at("tv_position") == 0);
    CHECK(every.at("configure").at("tv_interlace") == false);
    CHECK(every.at("configure").at("unplug") == ojson::array());
    CHECK_FALSE(every.at("configure").contains("station"));
    CHECK(every.at("bytes") == ojson::object());
}

TEST_CASE("a model without a store has none, and the Integra-B has one", "[nvram][vocabulary]") {
    CHECK(nvram_model<ModelBHardware>() == nullptr);
    CHECK(nvram_model<ModelBPlusHardware>() == nullptr);
    REQUIRE(nvram_model<ModelBIntegraBHardware>() != nullptr);
    CHECK(nvram_model<ModelBIntegraBHardware>()->size == 128);
}

TEST_CASE("the Integra-B's encodings are what IBOS 1.26 writes", "[nvram][vocabulary][integra_b]") {
    const auto& model = *nvram_model<ModelBIntegraBHardware>();
    auto byte_after = [&](const std::string& text, std::size_t address) {
        const auto encoded = parse_configure_words(*model.vocabulary, text);
        INFO(text << ": " << encoded.error);
        REQUIRE(encoded.ok());
        return int{nvram_image(model, encoded.bits)[address]};
    };
    // Each as read from the clock after the *CONFIGURE was typed.
    CHECK(byte_after("LANG 1,2", 5) == 0x21);
    CHECK(byte_after("LANG 4", 5) == 0x44);
    CHECK(byte_after("LANG 4, BOOT", 5) == 0x44);
    CHECK(byte_after("UNPLUG 1", 6) == 0xFD);
    CHECK(byte_after("UNPLUG 9", 7) == 0xFD);
    CHECK(byte_after("MODE 0", 10) == 0x10);
    CHECK(byte_after("MODE 135", 10) == 0x1F);
    CHECK(byte_after("TV 252,1", 10) == 0x97);
    CHECK(byte_after("TV 0,0", 10) == 0x07);
    // IBOS, unlike the MOS, refuses TV with one number.
    CHECK(parse_configure_words(*model.vocabulary, "TV 3").error ==
          "TV needs a number from -4 to 3, and a second, 0 or 1.");
    CHECK(byte_after("FDRIVE 7", 11) == 0x27);
    CHECK(byte_after("NOCAPS", 11) == 0x10);
    CHECK(byte_after("SHCAPS", 11) == 0x08);
    CHECK(byte_after("IGNORE 255", 14) == 0xFF);
    CHECK(byte_after("TUBE", 15) == 0x2C);
    CHECK(byte_after("BAUD 1", 15) == 0x21);
    CHECK(byte_after("PRINTER 4", 15) == 0x8D);
    CHECK(byte_after("BOOT", 16) == 0xB1);
    CHECK(byte_after("DATA 7", 16) == 0xE1);
    CHECK(byte_after("FILE 1", 17) == 0xF1);
    CHECK(byte_after("FILE 3N", 17) == 0xF3);
    CHECK(byte_after("FILE 3N", 16) == 0xA0);
    CHECK(byte_after("file 3 n, FILE 15 D", 16) == 0xA1);
    CHECK(byte_after("FILE D", 17) == 0xFD);  // one digit, a bank in hexadecimal
    CHECK(byte_after("OSMODE 1", 50) == 0x01);
    CHECK(byte_after("SHX", 50) == 0x0C);
    CHECK(byte_after("ALARM 63", 51) == 0x3F);

    CHECK(model.size == 128);
    CHECK(model.seed[127] == 0x0F);  // banks 0 to 7, as the start-up banner reads it
    CHECK_FALSE(parse_configure_words(*model.vocabulary, "D").ok());

    const auto& lang = *model.vocabulary->find("lang");
    CHECK(encode_nvram_option(lang, 4).bits == encode_nvram_option(lang, {4, 4}).bits);
    // Fitted with a coprocessor, the board is set up TUBE (#203).
    CHECK(*decode_nvram_option(*model.vocabulary->find("tube"), model.seed) == false);
    CHECK(*decode_nvram_option(*model.vocabulary->find("tube"),
                               nvram_model<ModelBIntegraBHardware>(true)->seed) == true);
}
