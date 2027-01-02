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

#ifndef BEEBIUM_LINUX_PRESET_NVRAM_SCHEMA_HPP
#define BEEBIUM_LINUX_PRESET_NVRAM_SCHEMA_HPP

#include "preset/PresetSchema.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

namespace beebium::linux_client {

// The values a number takes: whole numbers from min to max.
struct NvramRange {
    int min = 0;
    int max = 0;
};

bool ranges_accept(const std::vector<NvramRange>& ranges, int value);
// The whole number the text gives when it lies in the ranges.
std::optional<int> parse_in_ranges(const std::vector<NvramRange>& ranges, const std::string& text);
// "from 0 to 7, or from 128 to 135".
std::string ranges_phrase(const std::vector<NvramRange>& ranges);
// Why an entry was refused for the number called name.
std::string ranges_refusal(const std::vector<NvramRange>& ranges, const std::string& entry,
                           const std::string& name);

// One option of the firmware's vocabulary, as the `nvram` section of
// describe-preset-schema gives it (docs/preset-schema.md).
struct NvramOption {
    // How an option is edited. A kind this client does not know is shown by
    // its label and a sentence, so a newer server's option is never missing
    // without a word.
    enum class Kind { flag, choice, number, numbers, banks, unknown };

    struct Choice {
        nlohmann::ordered_json value;
        std::string label;
        // What the user reads: the label, else the value.
        std::string display_name() const;
    };
    // One number of a `numbers` option.
    struct Part {
        std::string name;
        std::vector<NvramRange> ranges;
        std::string display_name() const;  // the name, its underscores as spaces
    };

    std::string key;
    std::string label;
    Kind kind = Kind::unknown;
    std::string kind_name;  // as the schema writes it
    // What the memory holds before anything is written; a seed resolved for
    // the machine being built comes before this.
    nlohmann::ordered_json default_value;
    std::string description;
    std::vector<NvramRange> ranges;  // a number's values, or the banks listed
    std::vector<Part> numbers;
    std::vector<Choice> choices;
    // A number's every value by name, in order (the serial speed's "9600
    // baud"); empty for a number whose values have none.
    std::vector<Choice> values;
    std::optional<Choice> none;  // the word a number takes in place of one
    std::string preset_key;      // another key owns it; empty when none does
    // What the option's numbers name: "sideways_slot" for a slot (the
    // filing system and language ROMs); empty for a plain number.
    std::string refers_to;

    bool names_slot() const { return refers_to == "sideways_slot"; }

    // The value as the numbers of a `numbers` option; one number fills all.
    std::vector<int> integers(const nlohmann::ordered_json& value) const;
    // The banks a `banks` option can list.
    std::vector<int> all_banks() const;
};

// The `nvram` section: present on a model whose start-up options are in
// battery-backed memory (the Master 128, the Integra-B). Everything the
// Configuration section shows comes from here.
struct NvramSchema {
    std::string label;
    std::vector<NvramOption> options;  // in the schema's order

    static std::optional<NvramSchema> from_schema(const PresetSchema& schema);
    // The options this section edits: not one another key owns (the Econet
    // station), which is edited where that key is.
    std::vector<const NvramOption*> editable_options() const;
};

// The banks a `banks` value lists, in order.
std::vector<int> listed_banks(const nlohmann::ordered_json& value);
// The value with a bank listed or not, in bank order.
nlohmann::ordered_json with_bank(const nlohmann::ordered_json& value, int bank, bool listed);

// The configuration a draft's `nvram` describes over the seed of the machine
// being built (client specification 5.11). Only options that differ from the
// seed are kept in the draft, so an option left alone goes on following the
// seed when the hardware changes.
class NvramConfiguration {
public:
    NvramConfiguration() = default;
    // The seed by option key, as resolve-preset fills nvram.configure in.
    explicit NvramConfiguration(nlohmann::ordered_json seed);

    const nlohmann::ordered_json& seed() const { return seed_; }
    nlohmann::ordered_json seed_value(const NvramOption& option) const;
    // The value in force: the draft's, else the seed's.
    nlohmann::ordered_json value(const NvramOption& option, const nlohmann::ordered_json& nvram) const;
    // nvram with the option set: recorded when it differs from the seed,
    // removed when it does not. Null when nothing is left.
    nlohmann::ordered_json setting(const NvramOption& option, const nlohmann::ordered_json& value,
                                   nlohmann::ordered_json nvram) const;
    // A resolved document's nvram with only what differs from the seed;
    // resolve-preset writes every option, which would fix the seed's values
    // in the preset. Null when nothing is left.
    nlohmann::ordered_json reducing(nlohmann::ordered_json nvram) const;

private:
    nlohmann::ordered_json seed_ = nlohmann::ordered_json::object();
};

// The seed in a resolution of a draft without its nvram: its
// nvram.configure, or nothing when it has none.
std::optional<nlohmann::ordered_json> nvram_seed_of(const nlohmann::ordered_json& resolved);
// A document without its nvram, to resolve for the seed.
nlohmann::ordered_json without_nvram(nlohmann::ordered_json document);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_PRESET_NVRAM_SCHEMA_HPP
