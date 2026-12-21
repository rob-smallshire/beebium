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

#ifndef BEEBIUM_LINUX_PRESET_PRESET_SCHEMA_HPP
#define BEEBIUM_LINUX_PRESET_PRESET_SCHEMA_HPP

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace beebium::linux_client {

// What a preset for one model may hold (client specification 5.2, 12.2;
// docs/preset-schema.md, describe-preset-schema): the editor's capabilities,
// all the server's, read once per model. Nothing here knows an extension.

struct SchemaChoice {
    std::string value;
    std::string label;
    std::string description;
};

// One part of a structured list item (its manifest's item_format names it).
struct SchemaField {
    std::string key;
    std::string label;
    std::string description;
    std::string type;  // "string", "integer" or "boolean"
    bool required = false;
    std::string default_value;
    std::optional<std::int64_t> min;
    std::optional<std::int64_t> max;
    std::vector<SchemaChoice> choices;
};

// One manifest parameter of an extension or transport.
struct SchemaParameter {
    std::string key;
    std::string label;
    std::string description;
    std::string type;  // "string", "integer", "boolean", "filepath", "dirpath"
    bool required = false;
    bool is_list = false;
    std::string default_value;
    std::string effective_default;
    std::optional<std::int64_t> min;
    std::optional<std::int64_t> max;
    std::vector<SchemaChoice> choices;
    std::string choices_from;
    std::vector<std::string> excludes;
    std::string bundled;  // a bundled image kind this may name
    std::string media;
    std::string access;   // "read" or "write" for a filepath; empty otherwise
    bool unique = false;
    // The parameters this one is unique together with: the tuple must be
    // unique, not this value alone.
    std::vector<std::string> unique_with;
    std::string provider_of;
    std::string item_format;
    std::vector<SchemaField> fields;
};

// Parameters that are alternatives to one another: one picker, its "none"
// meaning none of them is given.
struct SchemaParameterGroup {
    std::string key;
    std::string label;
    std::string description;
    std::vector<std::string> parameters;  // member keys, in display order
    std::string none_label;
    std::string none_description;
};

// The sideways sockets an extension brings to the point it is fitted to
// (a cartridge's banks; client specification 5.9).
struct SchemaSidewaysProvision {
    int banks = 0;
    std::vector<std::string> bank_capabilities;
};

struct SchemaExtension {
    std::string name;
    std::string display_name;
    std::string description;
    std::string kind;
    // The points an instance naming no `at` attaches to, the first
    // alternative among them.
    std::vector<std::string> attaches_to;
    // Points of which an instance attaches to exactly one, beside the rest
    // of attaches_to: the one its framework key `at` names, else the first
    // (docs/preset-schema.md, Attachment).
    std::vector<std::string> attaches_to_one_of;
    std::vector<std::string> provides;
    std::optional<SchemaSidewaysProvision> provides_sideways;
    std::vector<SchemaParameter> parameters;
    std::vector<SchemaParameterGroup> groups;
};

struct SchemaAttachmentPoint {
    std::string id;
    std::string display_name;
    std::string description;
    int min_occupancy = 0;
    std::optional<int> max_occupancy;  // none: unbounded
    // Null for one of the model's own connectors.
    std::optional<std::vector<std::string>> provided_by;
    std::vector<std::string> extensions;  // the names that attach here
};

// An image the server ships, which a bundled parameter may name.
struct SchemaBundledImage {
    std::string image;
    std::string display_name;
    std::string extension;  // the extension it belongs to; empty for any
};

// A physical sideways socket and the slots that answer to it.
struct SchemaSocket {
    std::string label;
    std::vector<int> slots;
    std::vector<std::string> capabilities;  // "rom", "ram", "empty", "write_protect"
    bool runtime_configurable = false;
    // The attachment point whose extension brings this socket (a cartridge
    // slot); empty for one of the model's own. Without that extension the
    // socket's only capability is "empty".
    std::string provided_by_point;

    bool can(std::string_view capability) const {
        for (const auto& c : capabilities) {
            if (c == capability) {
                return true;
            }
        }
        return false;
    }
    // The MOS looks from slot 15 down: a socket ranks by its highest slot.
    int priority() const {
        int highest = -1;
        for (int slot : slots) {
            highest = slot > highest ? slot : highest;
        }
        return highest;
    }
};

struct SchemaFdcOption {
    std::string id;
    std::string label;
    std::string description;
};

struct SchemaStation {
    std::uint32_t min = 1;
    std::uint32_t max = 254;
    bool automatic = false;
    std::uint32_t auto_low = 1;
    std::uint32_t auto_high = 253;
};

class PresetSchema {
public:
    // The schema, or nothing when the text is not one.
    static std::optional<PresetSchema> parse(std::string_view text);

    const std::string& model_id() const { return model_id_; }
    const std::string& model_name() const { return model_name_; }
    // A section by its preset key, in the server's words; null when absent.
    const nlohmann::ordered_json* section(std::string_view type) const;
    // The section's label, what a user calls it.
    std::string section_label(std::string_view type) const;

    std::vector<SchemaFdcOption> fdc_options() const;
    // The sideways sockets, in the server's order, and whether any answers
    // at several slots.
    std::vector<SchemaSocket> sockets() const;
    bool has_aliasing() const;
    std::optional<SchemaStation> station() const;
    std::vector<SchemaAttachmentPoint> attachment_points() const;
    // Every extension and transport the model can take.
    std::vector<SchemaExtension> catalogue() const;
    std::optional<SchemaExtension> extension(std::string_view name) const;
    // The bundled images of a kind ("rom", "hard-disc").
    std::vector<SchemaBundledImage> bundled_images(std::string_view kind) const;

private:
    nlohmann::ordered_json json_;
    std::string model_id_;
    std::string model_name_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_PRESET_PRESET_SCHEMA_HPP
