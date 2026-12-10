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

#ifndef BEEBIUM_SERVICE_LIBRARY_SERVICE_HPP
#define BEEBIUM_SERVICE_LIBRARY_SERVICE_HPP

#include "library.grpc.pb.h"
#include "beebium/MachineModels.hpp"
#include "beebium/cassette/CassetteDeck.hpp"
#include "beebium/disc/DiscConcepts.hpp"
#include "beebium/econet/EconetConcepts.hpp"
#include "beebium/econet/EconetSocket.hpp"
#include "beebium/library/Library.hpp"

#include <grpcpp/grpcpp.h>

namespace beebium::service {

// What the machine is now, for judging library items against it: the launch
// facts that a running machine's hardware never changes (its model, ROMs and
// extensions), with what can change while it runs read from the machine (the
// disc controller, for a socket filled before start, and whether Econet is
// enabled).
template<typename MachineType>
library::MachineFacts current_library_facts(MachineType& machine,
                                            library::MachineFacts facts) {
    using Memory = typename MachineType::Memory;
    facts.model_id = std::string(Memory::MACHINE_TYPE);
    facts.model_display_name = std::string(Memory::MACHINE_DISPLAY_NAME);
    auto& memory = machine.state().memory;
    if constexpr (HasDiscDrives<Memory>) {
        facts.has_disc_controller = disc_controller_present(memory);
        if constexpr (HasDiscControllerSocket<Memory>) {
            facts.fdc_chip = memory.disc_socket.fdc_chip();
        } else if (const auto* model = machine_models::find(Memory::MACHINE_TYPE)) {
            facts.fdc_chip = std::string(model->builtin_fdc_chip);
        }
    } else {
        facts.has_disc_controller = false;
        facts.fdc_chip.clear();
    }
    if constexpr (HasEconetSocket<Memory>) {
        facts.econet_enabled = memory.econet_socket.enabled();
    } else {
        facts.econet_enabled = false;
    }
    return facts;
}

inline LibraryItemOrigin to_wire_origin(library::Origin origin) {
    return origin == library::Origin::Preset ? LIBRARY_ITEM_ORIGIN_PRESET
                                             : LIBRARY_ITEM_ORIGIN_BUILTIN;
}

inline LibraryItemKind to_wire_kind(library::Kind kind) {
    switch (kind) {
        case library::Kind::Rom: return LIBRARY_ITEM_KIND_ROM;
        case library::Kind::FloppyDisc: return LIBRARY_ITEM_KIND_FLOPPY_DISC;
        case library::Kind::Tape: return LIBRARY_ITEM_KIND_TAPE;
    }
    return LIBRARY_ITEM_KIND_UNSPECIFIED;
}

// LibraryService: the library's items, each judged against the running
// machine: the machine's own library's first, then the built-in library's,
// less the kinds the machine hides.
template<typename MachineType>
class LibraryServiceImpl final : public LibraryService::Service {
public:
    LibraryServiceImpl(MachineType& machine, const library::Library* floppy_library,
                       library::MachineFacts launch_facts,
                       const library::Library* tape_library = nullptr,
                       const library::Library* rom_library = nullptr)
        : machine_(machine), floppy_library_(floppy_library),
          launch_facts_(std::move(launch_facts)), tape_library_(tape_library),
          rom_library_(rom_library) {}

    grpc::Status ListLibrary(grpc::ServerContext* context, const ListLibraryRequest* request,
                             ListLibraryResponse* response) override {
        (void)context;
        const auto wanted = request->kind();
        const auto facts = current_library_facts(machine_, launch_facts_);
        std::vector<const library::Item*> items;
        auto add = [&items](const library::Library* library) {
            if (!library) return;
            for (const auto& item : library->items()) {
                if (library->listed(item)) items.push_back(&item);
            }
        };
        add(floppy_library_);
        // A machine with no cassette interface has no deck, so no tape is
        // listed for it.
        if (HasCassette<typename MachineType::Memory>) add(tape_library_);
        add(rom_library_);
        // The machine's own items first, then the built-in ones.
        std::stable_sort(items.begin(), items.end(), [](const auto* a, const auto* b) {
            if (a->origin != b->origin) return a->origin < b->origin;
            return a->title < b->title;
        });
        for (const auto* item : items) {
            const auto kind = to_wire_kind(item->kind);
            if (wanted != LIBRARY_ITEM_KIND_UNSPECIFIED && wanted != kind) continue;
            fill_item(*response->add_items(), *item, kind, library::evaluate(*item, facts));
        }
        return grpc::Status::OK;
    }

private:
    static void fill_item(LibraryItem& out, const library::Item& item, LibraryItemKind kind,
                          const library::Verdict& verdict) {
        out.set_id(item.id);
        out.set_kind(kind);
        out.set_filename(item.filename);
        out.set_sha1(item.sha1);
        out.set_title(item.title);
        out.set_publisher(item.publisher);
        out.set_version(item.version);
        out.set_date(item.date);
        out.set_description(item.description);
        for (const auto& keyword : item.keywords) out.add_keywords(keyword);
        out.set_source(item.source);
        out.set_licence(item.licence);
        for (const auto& model : item.models) out.add_models(model);
        out.set_usable(verdict.usable);
        out.set_reason(verdict.reason);
        out.set_could_fit(verdict.could_fit);
        out.set_writable(item.writable());
        out.set_socket(item.requires_.socket);
        out.set_parts(static_cast<uint32_t>(item.parts.size()));
        for (const auto& part : item.parts) out.add_part_filenames(part.filename);
        out.set_origin(to_wire_origin(item.origin));
    }

    MachineType& machine_;
    const library::Library* floppy_library_;
    library::MachineFacts launch_facts_;
    const library::Library* tape_library_;
    const library::Library* rom_library_;
};

}  // namespace beebium::service

#endif  // BEEBIUM_SERVICE_LIBRARY_SERVICE_HPP
