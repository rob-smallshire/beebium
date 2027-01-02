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

#include "preset/NvramSchema.hpp"

#include <algorithm>
#include <charconv>
#include <set>

namespace beebium::linux_client {

using nlohmann::ordered_json;

namespace {

std::string text_of(const ordered_json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::vector<NvramRange> ranges_of(const ordered_json& object) {
    std::vector<NvramRange> ranges;
    const auto found = object.find("ranges");
    if (found == object.end() || !found->is_array()) {
        return ranges;
    }
    for (const auto& range : *found) {
        if (range.is_object() && range.value("min", ordered_json()).is_number_integer() &&
            range.value("max", ordered_json()).is_number_integer()) {
            ranges.push_back({range["min"].get<int>(), range["max"].get<int>()});
        }
    }
    return ranges;
}

NvramOption::Choice choice_of(const ordered_json& object) {
    NvramOption::Choice choice;
    choice.value = object.value("value", ordered_json());
    choice.label = text_of(object, "label");
    return choice;
}

NvramOption::Kind kind_of(const std::string& name) {
    if (name == "flag") return NvramOption::Kind::flag;
    if (name == "choice") return NvramOption::Kind::choice;
    if (name == "number") return NvramOption::Kind::number;
    if (name == "numbers") return NvramOption::Kind::numbers;
    if (name == "banks") return NvramOption::Kind::banks;
    return NvramOption::Kind::unknown;
}

}  // namespace

bool ranges_accept(const std::vector<NvramRange>& ranges, int value) {
    return std::any_of(ranges.begin(), ranges.end(),
                       [value](const NvramRange& r) { return r.min <= value && value <= r.max; });
}

std::optional<int> parse_in_ranges(const std::vector<NvramRange>& ranges, const std::string& text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return std::nullopt;
    }
    const auto last = text.find_last_not_of(" \t");
    const std::string trimmed = text.substr(first, last - first + 1);
    // from_chars takes no leading '+'.
    const char* begin = trimmed.data();
    const char* end = begin + trimmed.size();
    if (*begin == '+') {
        ++begin;
    }
    int value = 0;
    const auto [stop, error] = std::from_chars(begin, end, value);
    if (error != std::errc() || stop != end || !ranges_accept(ranges, value)) {
        return std::nullopt;
    }
    return value;
}

std::string ranges_phrase(const std::vector<NvramRange>& ranges) {
    std::string phrase;
    for (const auto& range : ranges) {
        if (!phrase.empty()) {
            phrase += ", or ";
        }
        phrase += range.min == range.max
                      ? std::to_string(range.min)
                      : "from " + std::to_string(range.min) + " to " + std::to_string(range.max);
    }
    return phrase;
}

std::string ranges_refusal(const std::vector<NvramRange>& ranges, const std::string& entry,
                           const std::string& name) {
    return name + " must be a whole number " + ranges_phrase(ranges) + ", so \u201C" + entry +
           "\u201D was not accepted.";
}

std::string NvramOption::Choice::display_name() const {
    if (!label.empty()) {
        return label;
    }
    return value.is_string() ? value.get<std::string>() : value.dump();
}

std::string NvramOption::Part::display_name() const {
    std::string shown = name;
    std::replace(shown.begin(), shown.end(), '_', ' ');
    return shown;
}

std::vector<int> NvramOption::integers(const ordered_json& value) const {
    const std::size_t count = numbers.size();
    if (value.is_number_integer()) {
        return std::vector<int>(count, value.get<int>());
    }
    std::vector<int> values;
    if (value.is_array()) {
        for (const auto& item : value) {
            if (item.is_number_integer()) {
                values.push_back(item.get<int>());
            }
        }
    }
    if (values.size() == count) {
        return values;
    }
    return std::vector<int>(count, values.empty() ? 0 : values.front());
}

std::vector<int> NvramOption::all_banks() const {
    std::vector<int> banks;
    for (const auto& range : ranges) {
        for (int bank = range.min; bank <= range.max; ++bank) {
            banks.push_back(bank);
        }
    }
    return banks;
}

std::optional<NvramSchema> NvramSchema::from_schema(const PresetSchema& schema) {
    const ordered_json* section = schema.section("nvram");
    if (!section) {
        return std::nullopt;
    }
    NvramSchema result;
    result.label = text_of(*section, "label");
    if (result.label.empty()) {
        result.label = "Configuration";
    }
    const auto options = section->find("options");
    if (options == section->end() || !options->is_array()) {
        return result;
    }
    for (const auto& item : *options) {
        if (!item.is_object() || text_of(item, "key").empty()) {
            continue;
        }
        NvramOption option;
        option.key = text_of(item, "key");
        option.label = text_of(item, "label");
        if (option.label.empty()) {
            option.label = option.key;
        }
        option.kind_name = text_of(item, "kind");
        option.kind = kind_of(option.kind_name);
        option.default_value = item.value("default", ordered_json());
        option.description = text_of(item, "description");
        option.ranges = ranges_of(item);
        if (const auto parts = item.find("numbers"); parts != item.end() && parts->is_array()) {
            for (const auto& part : *parts) {
                if (part.is_object()) {
                    option.numbers.push_back({text_of(part, "name"), ranges_of(part)});
                }
            }
        }
        if (const auto choices = item.find("choices"); choices != item.end() && choices->is_array()) {
            for (const auto& choice : *choices) {
                if (choice.is_object()) {
                    option.choices.push_back(choice_of(choice));
                }
            }
        }
        if (const auto values = item.find("values"); values != item.end() && values->is_array()) {
            for (const auto& named : *values) {
                if (named.is_object() && named.contains("value")) {
                    option.values.push_back(choice_of(named));
                }
            }
        }
        if (const auto none = item.find("none"); none != item.end() && none->is_object()) {
            option.none = choice_of(*none);
        }
        option.preset_key = text_of(item, "preset_key");
        option.refers_to = text_of(item, "refers_to");
        result.options.push_back(std::move(option));
    }
    return result;
}

std::vector<const NvramOption*> NvramSchema::editable_options() const {
    std::vector<const NvramOption*> editable;
    for (const auto& option : options) {
        if (option.preset_key.empty()) {
            editable.push_back(&option);
        }
    }
    return editable;
}

std::vector<int> listed_banks(const ordered_json& value) {
    std::vector<int> banks;
    if (value.is_array()) {
        for (const auto& item : value) {
            if (item.is_number_integer()) {
                banks.push_back(item.get<int>());
            }
        }
    }
    return banks;
}

ordered_json with_bank(const ordered_json& value, int bank, bool listed) {
    const std::vector<int> before = listed_banks(value);
    std::set<int> banks(before.begin(), before.end());
    if (listed) {
        banks.insert(bank);
    } else {
        banks.erase(bank);
    }
    ordered_json result = ordered_json::array();
    for (int b : banks) {
        result.push_back(b);
    }
    return result;
}

NvramConfiguration::NvramConfiguration(ordered_json seed)
    : seed_(seed.is_object() ? std::move(seed) : ordered_json::object()) {}

ordered_json NvramConfiguration::seed_value(const NvramOption& option) const {
    const auto found = seed_.find(option.key);
    return found != seed_.end() ? *found : option.default_value;
}

ordered_json NvramConfiguration::value(const NvramOption& option, const ordered_json& nvram) const {
    if (nvram.is_object()) {
        const auto configure = nvram.find("configure");
        if (configure != nvram.end() && configure->is_object()) {
            const auto found = configure->find(option.key);
            if (found != configure->end() && !found->is_null()) {
                return *found;
            }
        }
    }
    return seed_value(option);
}

ordered_json NvramConfiguration::setting(const NvramOption& option, const ordered_json& value,
                                         ordered_json nvram) const {
    if (!nvram.is_object()) {
        nvram = ordered_json::object();
    }
    ordered_json& configure = nvram["configure"];
    if (!configure.is_object()) {
        configure = ordered_json::object();
    }
    if (value == seed_value(option)) {
        configure.erase(option.key);
    } else {
        configure[option.key] = value;
    }
    if (configure.empty()) {
        nvram.erase("configure");
    }
    return nvram.empty() ? ordered_json() : nvram;
}

ordered_json NvramConfiguration::reducing(ordered_json nvram) const {
    if (!nvram.is_object()) {
        return ordered_json();
    }
    if (auto configure = nvram.find("configure"); configure != nvram.end()) {
        if (configure->is_object()) {
            for (auto it = configure->begin(); it != configure->end();) {
                const auto seeded = seed_.find(it.key());
                if (seeded != seed_.end() && *seeded == it.value()) {
                    it = configure->erase(it);
                } else {
                    ++it;
                }
            }
        }
        if (!configure->is_object() || configure->empty()) {
            nvram.erase("configure");
        }
    }
    if (auto bytes = nvram.find("bytes"); bytes != nvram.end() && (bytes->is_null() || bytes->empty())) {
        nvram.erase("bytes");
    }
    return nvram.empty() ? ordered_json() : nvram;
}

std::optional<ordered_json> nvram_seed_of(const ordered_json& resolved) {
    if (!resolved.is_object()) {
        return std::nullopt;
    }
    const auto nvram = resolved.find("nvram");
    if (nvram == resolved.end() || !nvram->is_object()) {
        return std::nullopt;
    }
    const auto configure = nvram->find("configure");
    if (configure == nvram->end() || !configure->is_object()) {
        return std::nullopt;
    }
    return std::optional<ordered_json>(std::in_place, *configure);
}

ordered_json without_nvram(ordered_json document) {
    if (document.is_object()) {
        document.erase("nvram");
    }
    return document;
}

}  // namespace beebium::linux_client
