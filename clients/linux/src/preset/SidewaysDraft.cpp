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

#include "preset/SidewaysDraft.hpp"

#include "preset/ExtensionsDraft.hpp"

#include <algorithm>

namespace beebium::linux_client {

using nlohmann::ordered_json;

namespace {

const char* SLOTS = "/sideways_bank/slots";

bool from_mos(const ordered_json& entry) {
    return entry.is_object() && entry.value("source", ordered_json()) == ordered_json("mos");
}

bool answers(const SchemaSocket& socket, const ordered_json& entry) {
    if (!entry.is_object() || !entry.contains("slot") || !entry["slot"].is_number_integer()) {
        return false;
    }
    const int slot = entry["slot"].get<int>();
    return std::find(socket.slots.begin(), socket.slots.end(), slot) != socket.slots.end();
}

}  // namespace

SidewaysDraft::SidewaysDraft(MachineDraft& draft, std::vector<SchemaSocket> sockets)
    : draft_(draft), sockets_(std::move(sockets)) {
    std::stable_sort(sockets_.begin(), sockets_.end(),
                     [](const SchemaSocket& a, const SchemaSocket& b) {
                         return a.priority() > b.priority();
                     });
}

SocketContent SidewaysDraft::read(const ordered_json& slots, std::size_t socket) const {
    // Unnamed, a socket holds what it can hold: nothing where it may be
    // empty, else its RAM (a Master's banks 4 to 7) or its ROM.
    SocketContent content;
    const SchemaSocket& schema = sockets_[socket];
    if (!schema.can("empty")) {
        content.type = schema.can("ram") && !schema.can("rom") ? "ram" : "rom";
    }
    if (!slots.is_array()) {
        return content;
    }
    for (const auto& entry : slots) {
        if (answers(sockets_[socket], entry)) {
            content.type = entry.value("type", std::string("empty"));
            const auto uri = entry.value("image_uri", ordered_json());
            content.image_uri = uri.is_string() ? uri.get<std::string>() : std::string();
            content.write_protected = entry.value("write_protected", false);
            content.from_mos = from_mos(entry);
            break;
        }
    }
    return content;
}

SocketContent SidewaysDraft::content(std::size_t socket) const {
    return read(draft_.get(SLOTS).value_or(ordered_json::array()), socket);
}

SocketContent SidewaysDraft::resolved(std::size_t socket) const {
    const ordered_json::json_pointer path(SLOTS);
    const ordered_json& baseline = draft_.baseline();
    return read(baseline.contains(path) ? baseline.at(path) : ordered_json::array(), socket);
}

std::optional<int> SidewaysDraft::entry_slot(std::size_t socket) const {
    const auto slots = draft_.get(SLOTS);
    if (slots && slots->is_array()) {
        for (const auto& entry : *slots) {
            if (answers(sockets_[socket], entry)) {
                return entry["slot"].get<int>();
            }
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> SidewaysDraft::entry_index(std::size_t socket) const {
    const auto slots = draft_.get(SLOTS);
    if (slots && slots->is_array()) {
        for (std::size_t i = 0; i < slots->size(); ++i) {
            if (answers(sockets_[socket], (*slots)[i])) {
                return i;
            }
        }
    }
    return std::nullopt;
}

void SidewaysDraft::set(std::size_t socket, const SocketContent& content) {
    const int slot = this->slot(socket);
    ordered_json slots = draft_.get(SLOTS).value_or(ordered_json::array());
    if (!slots.is_array()) {
        slots = ordered_json::array();
    }
    ordered_json entry{{"slot", slot}, {"type", content.type}};
    if (content.type != "empty") {
        entry["image_uri"] = content.image_uri.empty() ? ordered_json() : ordered_json(content.image_uri);
    }
    if (content.type == "ram") {
        entry["write_protected"] = content.write_protected;
    }
    if (content.from_mos) {
        entry["source"] = "mos";
    }
    // In the entry's place, or after the rest; the socket's other slots go.
    bool placed = false;
    ordered_json out = ordered_json::array();
    for (const auto& existing : slots) {
        if (answers(sockets_[socket], existing)) {
            if (!placed) {
                out.push_back(entry);
                placed = true;
            }
            continue;
        }
        out.push_back(existing);
    }
    if (!placed) {
        out.push_back(entry);
    }
    draft_.set(SLOTS, out);
}

void SidewaysDraft::remove(std::size_t socket) {
    ordered_json slots = draft_.get(SLOTS).value_or(ordered_json::array());
    if (!slots.is_array()) {
        return;
    }
    ordered_json out = ordered_json::array();
    for (const auto& existing : slots) {
        if (!answers(sockets_[socket], existing)) {
            out.push_back(existing);
        }
    }
    if (out.size() != slots.size()) {
        draft_.set(SLOTS, out);
    }
}

void SidewaysDraft::swap(std::size_t a, std::size_t b) {
    // Moved, an image is the user's choice: the MOS marks only its own bank.
    SocketContent first = content(a);
    SocketContent second = content(b);
    first.from_mos = false;
    second.from_mos = false;
    set(a, second);
    set(b, first);
}

bool follow_mos_banks(MachineDraft& draft, const ordered_json& resolved) {
    auto slots = draft.get(SLOTS);
    const ordered_json::json_pointer path(SLOTS);
    if (!slots || !slots->is_array() || !resolved.contains(path) || !resolved.at(path).is_array()) {
        return false;
    }
    const ordered_json& derived = resolved.at(path);
    bool changed = false;
    for (auto& entry : *slots) {
        if (!from_mos(entry)) {
            continue;
        }
        for (const auto& answer : derived) {
            if (from_mos(answer) && answer.value("slot", -1) == entry.value("slot", -2)) {
                if (answer != entry) {
                    entry = answer;
                    changed = true;
                }
                break;
            }
        }
    }
    if (changed) {
        draft.set(SLOTS, *slots);
    }
    return changed;
}

std::vector<DraftSocket> draft_sockets(const PresetSchema& schema, MachineDraft& draft) {
    const ExtensionsDraft extensions(draft, schema);
    const auto points = extensions.model_points();
    std::vector<DraftSocket> out;
    for (const SchemaSocket& socket : schema.sockets()) {
        DraftSocket made{socket, {}, {}};
        const auto point = std::find_if(points.begin(), points.end(), [&](const SchemaAttachmentPoint& p) {
            return p.id == socket.provided_by_point;
        });
        if (!socket.provided_by_point.empty()) {
            made.point_name = point == points.end() || point->display_name.empty()
                                  ? socket.provided_by_point
                                  : point->display_name;
        }
        if (point != points.end()) {
            for (const ExtensionInstance& instance : extensions.attached(*point)) {
                const auto extension = schema.extension(instance.name);
                if (extension && extension->provides_sideways) {
                    made.provider = extensions.display_name(instance.name);
                    made.socket.capabilities = extension->provides_sideways->bank_capabilities;
                    break;
                }
            }
        }
        out.push_back(std::move(made));
    }
    return out;
}

}  // namespace beebium::linux_client
