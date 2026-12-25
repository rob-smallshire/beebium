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

#ifndef BEEBIUM_SERVICE_DISC_SERVICE_HPP
#define BEEBIUM_SERVICE_DISC_SERVICE_HPP

#include "disc.grpc.pb.h"
#include "beebium/disc/BlankDiscs.hpp"
#include "beebium/disc/BlankHardDiscs.hpp"
#include "beebium/disc/DiscConcepts.hpp"
#include "beebium/disc/DiscDrive.hpp"
#include "beebium/disc/DiscLoader.hpp"
#include "beebium/library/Library.hpp"

#include <grpcpp/grpcpp.h>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace beebium::service {

// Import concepts from beebium namespace
using beebium::HasDiscDrives;
using beebium::HasDiscControllerSocket;
using beebium::HasOptionalDiscController;
using beebium::disc_controller_present;

// Map a loader-level failure classification (from DiscLoadResult) to its wire
// enum value. Service-level failures -- no controller, bad drive number, an
// occupied drive -- are classified directly at their branch and do not pass
// through here.
inline beebium::DiscErrorKind to_wire_error_kind(beebium::DiscLoadErrorKind kind) {
    switch (kind) {
        case beebium::DiscLoadErrorKind::None:         return beebium::DISC_ERROR_KIND_UNSPECIFIED;
        case beebium::DiscLoadErrorKind::CannotOpen:   return beebium::DISC_ERROR_KIND_CANNOT_OPEN;
        case beebium::DiscLoadErrorKind::Empty:        return beebium::DISC_ERROR_KIND_EMPTY;
        case beebium::DiscLoadErrorKind::ReadError:    return beebium::DISC_ERROR_KIND_READ_ERROR;
        case beebium::DiscLoadErrorKind::Unrecognised: return beebium::DISC_ERROR_KIND_UNRECOGNISED;
        case beebium::DiscLoadErrorKind::LoadFailed:   return beebium::DISC_ERROR_KIND_LOAD_FAILED;
    }
    return beebium::DISC_ERROR_KIND_UNSPECIFIED;
}

// Map a blank disc copy failure to its wire enum value.
inline beebium::CreateDiscErrorKind to_wire_error_kind(beebium::CreateBlankDiscErrorKind kind) {
    switch (kind) {
        case beebium::CreateBlankDiscErrorKind::None:
            return beebium::CREATE_DISC_ERROR_KIND_UNSPECIFIED;
        case beebium::CreateBlankDiscErrorKind::UnknownLabel:
            return beebium::CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL;
        case beebium::CreateBlankDiscErrorKind::DestinationExists:
            return beebium::CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS;
        case beebium::CreateBlankDiscErrorKind::WriteFailed:
            return beebium::CREATE_DISC_ERROR_KIND_WRITE_FAILED;
        case beebium::CreateBlankDiscErrorKind::WrongExtension:
            return beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION;
    }
    return beebium::CREATE_DISC_ERROR_KIND_UNSPECIFIED;
}

// gRPC service implementation for DiscService
template<typename MachineType>
class DiscServiceImpl final : public DiscService::Service {
public:
    explicit DiscServiceImpl(MachineType& machine)
        : machine_(machine)
    {
        attach_observers();
    }

    ~DiscServiceImpl() override {
        // The drives outlive this service, so stop them calling into a
        // half-destroyed object.
        if constexpr (HasDiscDrives<typename MachineType::Memory>) {
            for (uint32_t n : {0u, 1u}) {
                if (auto* drive = drive_at(n)) drive->set_observer(nullptr);
            }
        }
        broker_.close();
    }

    // Non-copyable
    DiscServiceImpl(const DiscServiceImpl&) = delete;
    DiscServiceImpl& operator=(const DiscServiceImpl&) = delete;

    grpc::Status InsertDisc(
        grpc::ServerContext* context,
        const InsertDiscRequest* request,
        InsertDiscResponse* response) override
    {
        (void)context;
        std::lock_guard<std::mutex> lock(mutex_);

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            response->set_success(false);
            response->set_error(NO_CONTROLLER_SENTENCE);
            response->set_kind(beebium::DISC_ERROR_KIND_NO_CONTROLLER);
            return grpc::Status::OK;
        } else {
            // Check if controller is present (Model B+ always, Model B via socket)
            if (!disc_controller_present(machine_.state().memory)) {
                response->set_success(false);
                response->set_error(NO_CONTROLLER_SENTENCE);
                response->set_kind(beebium::DISC_ERROR_KIND_NO_CONTROLLER);
                return grpc::Status::OK;
            }

            uint32_t drive_num = request->drive();
            if (drive_num > 1) {
                response->set_success(false);
                response->set_error("Invalid drive number (must be 0 or 1)");
                response->set_kind(beebium::DISC_ERROR_KIND_INVALID_DRIVE);
                return grpc::Status::OK;
            }

            DiscDrive& drive = *drive_at(drive_num);

            // Loading into an occupied drive is refused rather than made to
            // work. Doing it for the caller would mean ejecting the disc
            // that is there, and the only eject available synchronously is
            // the immediate one, which skips the quiescence wait and so can
            // pull a disc out from under a spinning motor mid-command.
            // Removing a disc is the user's decision and needs the safe
            // eject path, so it has to be a separate, deliberate request.
            if (drive.state() != DriveState::Empty) {
                response->set_success(false);
                response->set_error("Drive " + std::to_string(drive_num) +
                                    " already holds a disc; eject it first");
                response->set_kind(beebium::DISC_ERROR_KIND_DRIVE_OCCUPIED);
                return grpc::Status::OK;
            }

            // A bare name is a library id: the disc opened is this user's
            // working copy of it, and the drive records the id, so that the
            // status names the disc borrowed and not the copy's path.
            std::string open_url = request->url();
            const library::Item* borrowed = nullptr;
            if (is_library_reference(request->url())) {
                borrowed = floppy_library_
                    ? floppy_library_->find(request->url(), library::Kind::FloppyDisc)
                    : nullptr;
                if (!borrowed) {
                    response->set_success(false);
                    response->set_error("There is no library disc called '" + request->url() +
                                        "'.");
                    response->set_kind(beebium::DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC);
                    return grpc::Status::OK;
                }
                const uint32_t other_num = 1 - drive_num;
                if (const DiscDrive* other = drive_at(other_num);
                    other && other->state() != DriveState::Empty &&
                    other->source_url() == borrowed->id) {
                    response->set_success(false);
                    response->set_error(borrowed->title + " is already in drive " +
                                        std::to_string(other_num) + ".");
                    response->set_kind(beebium::DISC_ERROR_KIND_LIBRARY_DISC_IN_OTHER_DRIVE);
                    return grpc::Status::OK;
                }
                try {
                    open_url = floppy_library_->working_copy(*borrowed).string();
                } catch (const std::exception& e) {
                    response->set_success(false);
                    response->set_error("Your copy of " + borrowed->title +
                                        " cannot be made: " + e.what() + ".");
                    response->set_kind(beebium::DISC_ERROR_KIND_CANNOT_OPEN);
                    return grpc::Status::OK;
                }
            }

            // Load disc from URL
            auto result = load_disc_from_url_or_filepath(open_url);
            if (!result) {
                response->set_success(false);
                response->set_error(result.error);
                response->set_kind(to_wire_error_kind(result.kind));
                return grpc::Status::OK;
            }

            // Apply write protection override if requested
            if (request->write_protect_override()) {
                result.disc->set_write_protected(true);
            }

            // Fill metadata before inserting (since insert moves the disc)
            fill_disc_metadata(response->mutable_disc(), result.disc.get());
            if (borrowed) response->mutable_disc()->set_name(borrowed->title);

            // Park the emulation loop first. This runs on an RPC thread, and
            // the disc controller reads pulses out of the drive from the
            // emulation thread; swapping the drive's disc underneath it is a
            // data race on a pointer that is about to be freed.
            machine_.with_emulation_paused([&] {
                drive.insert(std::move(result.disc), request->url());
            });

            response->set_success(true);
            return grpc::Status::OK;
        }
    }

    grpc::Status EjectDisc(
        grpc::ServerContext* context,
        const EjectDiscRequest* request,
        EjectDiscResponse* response) override
    {
        (void)context;
        std::lock_guard<std::mutex> lock(mutex_);

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            response->set_accepted(false);
            response->set_error(NO_DRIVES_SENTENCE);
            response->set_kind(beebium::DISC_ERROR_KIND_NO_CONTROLLER);
            return grpc::Status::OK;
        } else {
            if (!disc_controller_present(machine_.state().memory)) {
                response->set_accepted(false);
                response->set_error(NO_DRIVES_SENTENCE);
                response->set_kind(beebium::DISC_ERROR_KIND_NO_CONTROLLER);
                return grpc::Status::OK;
            }

            uint32_t drive_num = request->drive();
            if (drive_num > 1) {
                response->set_accepted(false);
                response->set_error("Invalid drive number (must be 0 or 1)");
                response->set_kind(beebium::DISC_ERROR_KIND_INVALID_DRIVE);
                return grpc::Status::OK;
            }

            DiscDrive& drive = *drive_at(drive_num);

            if (drive.state() == DriveState::Empty) {
                response->set_accepted(false);
                response->set_error("Drive is empty");
                return grpc::Status::OK;
            }

            if (request->immediate()) {
                // Forcing is the caller's decision, and this is where it is
                // taken: the disc leaves whatever the drive is doing. Park
                // the emulation loop, since completing the eject frees the
                // disc the controller may be reading (see InsertDisc).
                machine_.with_emulation_paused([&] {
                    const std::string name = displayed_name(drive);
                    const auto disc = drive.eject_immediate();
                    if (disc && !disc->write_failure().empty()) {
                        response->set_write_failure(
                            "The disc image " + name + " could not be written: " +
                            disc->write_failure() + ". The changes to " + name +
                            " since the last successful write were not saved.");
                    }
                });
                response->set_accepted(true);
            } else {
                // Safe eject: ask, then let the emulation loop finish it once
                // the drive falls quiet. It waits indefinitely; the server
                // never decides on the caller's behalf to force.
                EjectOptions opts;
                if (request->quiescence_ms() > 0) {
                    opts.quiescence_duration = std::chrono::milliseconds(request->quiescence_ms());
                }

                bool accepted = false;
                std::string write_failure;
                machine_.with_emulation_paused([&] {
                    // Changes the image would not take are tried once more,
                    // and keep the disc in if it still will not. A first
                    // failure while the eject waits cancels it instead.
                    if (drive.disc() && !drive.disc()->write_failure().empty()) {
                        drive.flush_if_dirty();
                        write_failure = write_failure_sentence(drive);
                        if (!write_failure.empty()) return;
                    }
                    accepted = drive.request_eject(opts);
                });
                if (!write_failure.empty()) {
                    response->set_accepted(false);
                    response->set_error(write_failure);
                    response->set_kind(beebium::DISC_ERROR_KIND_WRITE_FAILED);
                    return grpc::Status::OK;
                }
                response->set_accepted(accepted);
                if (!accepted) {
                    response->set_error("Eject already in progress");
                }
            }

            return grpc::Status::OK;
        }
    }

    grpc::Status CancelEject(
        grpc::ServerContext* context,
        const CancelEjectRequest* request,
        CancelEjectResponse* response) override
    {
        (void)context;
        std::lock_guard<std::mutex> lock(mutex_);

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            response->set_cancelled(false);
            response->set_error(NO_DRIVES_SENTENCE);
            response->set_kind(beebium::DISC_ERROR_KIND_NO_CONTROLLER);
            return grpc::Status::OK;
        } else {
            if (!disc_controller_present(machine_.state().memory)) {
                response->set_cancelled(false);
                response->set_error(NO_DRIVES_SENTENCE);
                response->set_kind(beebium::DISC_ERROR_KIND_NO_CONTROLLER);
                return grpc::Status::OK;
            }

            uint32_t drive_num = request->drive();
            if (drive_num > 1) {
                response->set_cancelled(false);
                response->set_error("Invalid drive number (must be 0 or 1)");
                response->set_kind(beebium::DISC_ERROR_KIND_INVALID_DRIVE);
                return grpc::Status::OK;
            }

            DiscDrive& drive = *drive_at(drive_num);

            // Only touches the drive's state word, but it shares a thread
            // with everything else that does, so it is serialised the same
            // way. See InsertDisc for why.
            bool cancelled = false;
            machine_.with_emulation_paused([&] {
                cancelled = drive.cancel_eject();
            });

            response->set_cancelled(cancelled);
            if (!cancelled) {
                response->set_error("No eject pending");
            }
            return grpc::Status::OK;
        }
    }

    grpc::Status GetDriveStatus(
        grpc::ServerContext* context,
        const GetDriveStatusRequest* request,
        GetDriveStatusResponse* response) override
    {
        (void)context;
        (void)request;
        std::lock_guard<std::mutex> lock(mutex_);

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            response->set_has_disc_controller(false);
            response->set_controller_type("");
            response->set_is_socketed(false);
            response->set_installed_controller_id("");
            return grpc::Status::OK;
        } else {
            using Memory = typename MachineType::Memory;

            // Check if machine has a socket (Model B) or built-in controller (Model B+)
            constexpr bool is_socketed = HasOptionalDiscController<Memory>;
            response->set_is_socketed(is_socketed);

            // Snapshot the controller and drive state with the emulation thread
            // parked. The emulation loop mutates this state -- and, crucially,
            // completes a safe eject from tick_disc_drives, which frees the
            // Disc that fill_drive_status dereferences via drive.disc(). Reading
            // it unpaused is a use-after-free race against that autonomous eject.
            machine_.with_emulation_paused([&] {
                // Check if controller is present (Model B+ always, Model B via socket)
                bool has_controller = disc_controller_present(machine_.state().memory);
                response->set_has_disc_controller(has_controller);

                if (has_controller) {
                    if constexpr (is_socketed) {
                        // Model B with socket - report installed controller
                        if (auto* ctrl = machine_.state().memory.disc_socket.controller()) {
                            response->set_controller_type(std::string(ctrl->name()));
                            response->set_installed_controller_id(
                                std::string(machine_.state().memory.installed_controller_id()));
                        }
                    } else {
                        // Model B+ with built-in controller
                        response->set_controller_type("WD1770");
                        response->set_installed_controller_id("");  // Built-in, not from registry
                    }

                    // The two drives the controller brings
                    fill_drive_status(response->add_drives(), 0, *drive_at(0));
                    fill_drive_status(response->add_drives(), 1, *drive_at(1));
                } else {
                    response->set_controller_type("");
                    response->set_installed_controller_id("");
                    // No controller, so no drives (#292)
                }
            });

            return grpc::Status::OK;
        }
    }

    grpc::Status SubscribeDiscEvents(
        grpc::ServerContext* context,
        const SubscribeDiscEventsRequest* request,
        grpc::ServerWriter<DiscEvent>* writer) override
    {
        (void)request;

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            // No disc controller - nothing will ever happen
            return grpc::Status::OK;
        } else {
            auto subscriber = broker_.subscribe();

            // Events arrive from the drives themselves, so nothing here
            // samples drive state and nothing here can miss a change that
            // began and ended between two looks. The wait has a timeout only
            // because a cancelled RPC cannot wake a condition variable.
            std::vector<DiscEvent> batch;
            while (!context->IsCancelled()) {
                subscriber->wait_for_events(std::chrono::milliseconds(100), batch);
                for (const auto& event : batch) {
                    if (!writer->Write(event)) {
                        broker_.unsubscribe(subscriber);
                        return grpc::Status::OK;
                    }
                }
                batch.clear();
            }

            broker_.unsubscribe(subscriber);
            return grpc::Status::OK;
        }
    }

    grpc::Status SetSpinUpDelay(
        grpc::ServerContext* context,
        const SetSpinUpDelayRequest* request,
        SetSpinUpDelayResponse* response) override
    {
        (void)context;
        std::lock_guard<std::mutex> lock(mutex_);

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            response->set_success(false);
            response->set_error(NO_DRIVES_SENTENCE);
            return grpc::Status::OK;
        } else {
            // The controller reads this flag from the emulation thread; park
            // that thread across the write (see InsertDisc).
            machine_.with_emulation_paused([&] {
                machine_.state().memory.set_spin_up_delay_enabled(request->enabled());
            });
            response->set_success(true);
            return grpc::Status::OK;
        }
    }

    grpc::Status GetSpinUpDelay(
        grpc::ServerContext* context,
        const GetSpinUpDelayRequest* request,
        GetSpinUpDelayResponse* response) override
    {
        (void)context;
        (void)request;
        std::lock_guard<std::mutex> lock(mutex_);

        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            // No disc controller - return false (no delay possible)
            response->set_enabled(false);
            return grpc::Status::OK;
        } else {
            response->set_enabled(machine_.state().memory.spin_up_delay_enabled());
            return grpc::Status::OK;
        }
    }

    // Where the blank disc templates are, found by the server as for the
    // CLI's list-blank-discs. Set before the service is reached; none means
    // no templates.
    void set_blank_discs_dirpath(std::optional<std::filesystem::path> dirpath) {
        blank_discs_dirpath_ = std::move(dirpath);
    }

    // Where the blank hard disc templates are, found by the server as for the
    // CLI's list-blank-hard-discs. Set before the service is reached; none
    // means no templates.
    void set_blank_hard_discs_dirpath(std::optional<std::filesystem::path> dirpath) {
        blank_hard_discs_dirpath_ = std::move(dirpath);
    }

    // The floppy disc library, whose ids InsertDisc takes as its url (#321).
    // None means no library: a bare name is then no disc. It must outlive
    // the service.
    void set_floppy_library(const library::Library* library) { floppy_library_ = library; }

    grpc::Status ListBlankDiscs(
        grpc::ServerContext* context,
        const ListBlankDiscsRequest* request,
        ListBlankDiscsResponse* response) override
    {
        (void)context;
        (void)request;
        for (const auto& disc : beebium::list_blank_discs(blank_discs_dirpath_)) {
            auto* item = response->add_discs();
            item->set_label(disc.label);
            item->set_filename(disc.filename);
            item->set_kind(disc.kind);
            item->set_size_bytes(disc.size_bytes);
        }
        return grpc::Status::OK;
    }

    grpc::Status CreateDisc(
        grpc::ServerContext* context,
        const CreateDiscRequest* request,
        CreateDiscResponse* response) override
    {
        (void)context;
        auto result = beebium::create_blank_disc(
            blank_discs_dirpath_, request->label(),
            std::filesystem::path(request->destination_path()), request->overwrite());
        if (!result) {
            response->set_success(false);
            response->set_error(result.error);
            response->set_kind(to_wire_error_kind(result.kind));
            return grpc::Status::OK;
        }
        response->set_success(true);
        response->set_created_path(result.created_filepath.string());
        return grpc::Status::OK;
    }

    grpc::Status ListBlankHardDiscs(grpc::ServerContext* context,
                                    const ListBlankHardDiscsRequest* request,
                                    ListBlankHardDiscsResponse* response) override {
        (void)context;
        (void)request;
        for (const auto& disc : beebium::list_blank_hard_discs(blank_hard_discs_dirpath_)) {
            auto* item = response->add_discs();
            item->set_label(disc.label);
            item->set_size_bytes(disc.size_bytes);
        }
        return grpc::Status::OK;
    }

    grpc::Status CreateHardDisc(grpc::ServerContext* context,
                                const CreateHardDiscRequest* request,
                                CreateHardDiscResponse* response) override {
        (void)context;
        auto result = beebium::create_blank_hard_disc(
            blank_hard_discs_dirpath_, request->label(),
            std::filesystem::path(request->destination_path()), request->overwrite());
        if (!result) {
            response->set_success(false);
            response->set_error(result.error);
            response->set_kind(to_wire_error_kind(result.kind));
            return grpc::Status::OK;
        }
        response->set_success(true);
        response->set_created_path(result.created_filepath.string());
        return grpc::Status::OK;
    }

    grpc::Status SaveDiscCopy(grpc::ServerContext* context, const SaveDiscCopyRequest* request,
                              SaveDiscCopyResponse* response) override {
        (void)context;
        std::lock_guard<std::mutex> lock(mutex_);
        auto fail = [&](beebium::DiscErrorKind kind, std::string error) {
            response->set_success(false);
            response->set_error(std::move(error));
            response->set_kind(kind);
            return grpc::Status::OK;
        };
        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            (void)request;
            return fail(beebium::DISC_ERROR_KIND_NO_CONTROLLER, NO_DRIVES_SENTENCE);
        } else {
            const library::Item* borrowed = nullptr;
            DiscDrive* drive = nullptr;
            if (auto refusal = borrowed_for_action(request->drive(), drive, borrowed)) {
                return fail(refusal->first, refusal->second);
            }
            if (!borrowed->writable()) {
                return fail(beebium::DISC_ERROR_KIND_READ_ONLY_ITEM,
                            borrowed->title + " is read-only: it has no copy of yours to save.");
            }
            // The working copy, as the guest left it: dirty tracks written
            // out with the emulation parked, since the controller writes
            // them from the emulation thread.
            beebium::CreateBlankDiscResult result;
            std::string write_failure;
            machine_.with_emulation_paused([&] {
                drive->flush_if_dirty();
                write_failure = write_failure_sentence(*drive);
                // A copy of the file would lack the changes it did not take.
                if (!write_failure.empty()) return;
                const auto& copy_filepath = drive->disc()->source_filepath();
                std::error_code ec;
                const auto size = std::filesystem::file_size(copy_filepath, ec);
                result = beebium::copy_blank_template(
                    copy_filepath, ec ? 0 : size, std::filesystem::path(request->destination_path()),
                    request->overwrite(), "disc");
            });
            if (!write_failure.empty()) {
                return fail(beebium::DISC_ERROR_KIND_WRITE_FAILED, write_failure);
            }
            if (!result) {
                const auto kind =
                    result.kind == beebium::CreateBlankDiscErrorKind::DestinationExists
                        ? beebium::DISC_ERROR_KIND_DESTINATION_EXISTS
                    : result.kind == beebium::CreateBlankDiscErrorKind::WrongExtension
                        ? beebium::DISC_ERROR_KIND_WRONG_EXTENSION
                        : beebium::DISC_ERROR_KIND_WRITE_FAILED;
                return fail(kind, "The copy of " + borrowed->title + " cannot be saved: " +
                                      result.error + ".");
            }
            response->set_success(true);
            response->set_created_path(result.created_filepath.string());
            return grpc::Status::OK;
        }
    }

    grpc::Status RestoreOriginalDisc(grpc::ServerContext* context,
                                     const RestoreOriginalDiscRequest* request,
                                     RestoreOriginalDiscResponse* response) override {
        (void)context;
        std::lock_guard<std::mutex> lock(mutex_);
        auto fail = [&](beebium::DiscErrorKind kind, std::string error) {
            response->set_success(false);
            response->set_error(std::move(error));
            response->set_kind(kind);
            return grpc::Status::OK;
        };
        if constexpr (!HasDiscDrives<typename MachineType::Memory>) {
            (void)request;
            return fail(beebium::DISC_ERROR_KIND_NO_CONTROLLER, NO_DRIVES_SENTENCE);
        } else {
            const library::Item* borrowed = nullptr;
            DiscDrive* drive = nullptr;
            if (auto refusal = borrowed_for_action(request->drive(), drive, borrowed)) {
                return fail(refusal->first, refusal->second);
            }
            if (!borrowed->writable()) {
                return fail(beebium::DISC_ERROR_KIND_READ_ONLY_ITEM,
                            borrowed->title + " is read-only: it is always the original.");
            }
            const bool write_protected = drive->disc()->is_write_protected();
            std::string error;
            beebium::DiscErrorKind kind = beebium::DISC_ERROR_KIND_UNSPECIFIED;
            // Out with the working copy and in with a fresh one, with the
            // emulation parked across both (see InsertDisc).
            machine_.with_emulation_paused([&] {
                drive->eject_immediate();
                try {
                    floppy_library_->discard_working_copy(*borrowed);
                    const auto copy_filepath = floppy_library_->working_copy(*borrowed);
                    auto result = load_disc_from_url_or_filepath(copy_filepath.string());
                    if (!result) {
                        error = result.error;
                        kind = to_wire_error_kind(result.kind);
                        return;
                    }
                    if (write_protected) result.disc->set_write_protected(true);
                    fill_disc_metadata(response->mutable_disc(), result.disc.get());
                    response->mutable_disc()->set_name(borrowed->title);
                    drive->insert(std::move(result.disc), borrowed->id);
                } catch (const std::exception& e) {
                    error = "The original of " + borrowed->title + " cannot be restored: " +
                            e.what() + ".";
                    kind = beebium::DISC_ERROR_KIND_WRITE_FAILED;
                }
            });
            if (!error.empty()) return fail(kind, error);
            response->set_success(true);
            return grpc::Status::OK;
        }
    }

private:
    // The drive `drive_num` and the borrowed library disc in it, for Save a
    // Copy and Restore Original; or why there is none, as a kind and a
    // sentence.
    std::optional<std::pair<beebium::DiscErrorKind, std::string>> borrowed_for_action(
        uint32_t drive_num, DiscDrive*& drive, const library::Item*& borrowed) {
        if (!disc_controller_present(machine_.state().memory)) {
            return std::pair{beebium::DISC_ERROR_KIND_NO_CONTROLLER, std::string(NO_DRIVES_SENTENCE)};
        }
        if (drive_num > 1) {
            return std::pair{beebium::DISC_ERROR_KIND_INVALID_DRIVE,
                             std::string("Invalid drive number (must be 0 or 1)")};
        }
        drive = drive_at(drive_num);
        if (!drive || drive->state() == DriveState::Empty || !drive->disc()) {
            return std::pair{beebium::DISC_ERROR_KIND_NO_DISC,
                             "Drive " + std::to_string(drive_num) + " is empty."};
        }
        borrowed = borrowed_disc(*drive);
        if (!borrowed) {
            return std::pair{beebium::DISC_ERROR_KIND_NOT_BORROWED,
                             "Drive " + std::to_string(drive_num) +
                                 " holds your own file, not a library disc; copy it yourself."};
        }
        return std::nullopt;
    }

    // A url with no scheme and no directory component: a library id.
    static bool is_library_reference(const std::string& url) {
        return !url.empty() && url.find("://") == std::string::npos &&
               url.find('/') == std::string::npos && url.find('\\') == std::string::npos &&
               url.find(':') == std::string::npos;
    }

    // The library disc a drive holds, by the id it records, or nullptr for a
    // disc opened from the user's own file.
    const library::Item* borrowed_disc(const DiscDrive& drive) const {
        if (drive.state() == DriveState::Empty) return nullptr;
        return borrowed_disc(drive.source_url());
    }

    const library::Item* borrowed_disc(const std::string& source_url) const {
        if (!floppy_library_ || !is_library_reference(source_url)) return nullptr;
        return floppy_library_->find(source_url, library::Kind::FloppyDisc);
    }

    // The name a disc is shown by: a borrowed one's title, else its own.
    std::string displayed_name(const std::string& source_url, const std::string& disc_name) const {
        const auto* borrowed = borrowed_disc(source_url);
        return borrowed ? borrowed->title : disc_name;
    }

    std::string displayed_name(const DiscDrive& drive) const {
        return drive.disc() ? displayed_name(drive.source_url(), drive.disc()->name())
                            : std::string();
    }

    // The sentence for an image that cannot be written, or empty for no reason.
    static std::string write_failure_sentence(const std::string& name, const std::string& reason) {
        if (reason.empty()) return {};
        return "The disc image " + name + " could not be written: " + reason +
               ". Changes since then are held in memory.";
    }

    std::string write_failure_sentence(const DiscDrive& drive) const {
        if (!drive.disc()) return {};
        return write_failure_sentence(displayed_name(drive), drive.disc()->write_failure());
    }

    void fill_disc_metadata(DiscMetadata* metadata, const Disc* disc) {
        if (!disc) return;

        metadata->set_name(disc->name());
        metadata->set_sides(disc->is_double_sided() ? 2 : 1);
        metadata->set_write_protected(disc->is_write_protected());
        metadata->set_format(disc->format_name());
    }

    void fill_drive_status(beebium::DriveStatus* status, uint32_t drive_num,
                           const DiscDrive& drive) {
        status->set_drive(drive_num);

        switch (drive.state()) {
            case DriveState::Empty:
                status->set_state(DISC_DRIVE_STATE_EMPTY);
                break;
            case DriveState::Loaded:
                status->set_state(DISC_DRIVE_STATE_LOADED);
                break;
            case DriveState::Ejecting:
                status->set_state(DISC_DRIVE_STATE_EJECTING);
                break;
        }

        if (drive.disc()) {
            status->set_disc_name(drive.disc()->name());
            fill_disc_metadata(status->mutable_disc(), drive.disc());
            if (const auto* borrowed = borrowed_disc(drive)) {
                status->set_library_id(borrowed->id);
                status->set_library_title(borrowed->title);
                status->set_disc_name(borrowed->title);
                status->mutable_disc()->set_name(borrowed->title);
            }
        }

        status->set_disc_url(drive.source_url());
        status->set_motor_on(drive.motor_on());
        status->set_current_track(drive.current_track());
        status->set_write_protected(drive.is_write_protected());
        status->set_write_failure(write_failure_sentence(drive));
    }

    // Fan-out of drive events to the open SubscribeDiscEvents streams.
    //
    // A drive announces a change on whichever thread made it -- the emulation
    // thread for a motor transition or a safe eject completing, an RPC thread
    // for an insert or an immediate eject -- so there are several producers
    // and this cannot be the single-producer queue used elsewhere. Publishing
    // takes a short lock per subscriber to append a small value and signal;
    // it never waits on a subscriber, so a client that stops reading cannot
    // hold up the emulation thread. Such a client loses its oldest events
    // rather than growing the queue without bound.
    class Broker {
    public:
        class Subscription {
        public:
            // Wait for events, then hand over everything queued. Returns
            // having waited at most `timeout`, possibly with nothing.
            void wait_for_events(std::chrono::milliseconds timeout,
                                 std::vector<DiscEvent>& out) {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait_for(lock, timeout, [this] { return !queue_.empty(); });
                while (!queue_.empty()) {
                    out.push_back(std::move(queue_.front()));
                    queue_.pop_front();
                }
            }

            void post(const DiscEvent& event) {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (queue_.size() >= MAX_QUEUED) {
                        queue_.pop_front();
                    }
                    queue_.push_back(event);
                }
                cv_.notify_one();
            }

            void wake() { cv_.notify_all(); }

        private:
            // Deep enough for any burst a drive can produce; a subscriber
            // this far behind is not reading at all.
            static constexpr size_t MAX_QUEUED = 256;

            std::mutex mutex_;
            std::condition_variable cv_;
            std::deque<DiscEvent> queue_;
        };

        std::shared_ptr<Subscription> subscribe() {
            auto sub = std::make_shared<Subscription>();
            std::lock_guard<std::mutex> lock(mutex_);
            subscriptions_.push_back(sub);
            return sub;
        }

        void unsubscribe(const std::shared_ptr<Subscription>& sub) {
            std::lock_guard<std::mutex> lock(mutex_);
            std::erase(subscriptions_, sub);
        }

        void publish(const DiscEvent& event) {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& sub : subscriptions_) {
                sub->post(event);
            }
        }

        // Wake every subscriber so an in-progress stream notices it should
        // wind up, rather than sitting out its timeout.
        void close() {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& sub : subscriptions_) {
                sub->wake();
            }
        }

    private:
        std::mutex mutex_;
        std::vector<std::shared_ptr<Subscription>> subscriptions_;
    };

    // Bridge one drive's changes onto the wire. The drive knows nothing of
    // protobuf or of which drive number it is; both are supplied here.
    static constexpr const char* NO_CONTROLLER_SENTENCE =
        "This machine has no disc controller, so it has no drive to insert a disc into.";
    static constexpr const char* NO_DRIVES_SENTENCE =
        "This machine has no disc controller, so it has no drives.";

    // The drive the machine's controller brings, or nullptr with none fitted.
    DiscDrive* drive_at(uint32_t drive_num) {
        return machine_.state().memory.disc_drive(static_cast<int>(drive_num));
    }

    // Tell the service of every change to each drive there is. The drives
    // come with the controller, which is fitted before the service exists.
    void attach_observers() {
        if constexpr (HasDiscDrives<typename MachineType::Memory>) {
            for (uint32_t n : {0u, 1u}) {
                if (auto* drive = drive_at(n)) attach_observer(*drive, n);
            }
        }
    }

    void attach_observer(DiscDrive& drive, uint32_t drive_num) {
        drive.set_observer([this, drive_num](const DiscDriveEvent& change) {
            DiscEvent event;
            event.set_drive(drive_num);
            event.set_timestamp_cycles(machine_.cycle_count());
            event.set_write_failure(write_failure_sentence(
                displayed_name(change.source_url, change.disc_name), change.write_failure));

            switch (change.type) {
                case DiscDriveEventType::Inserted:
                    event.set_type(DISC_EVENT_INSERTED);
                    event.set_disc_url(change.source_url);
                    event.mutable_disc()->set_name(change.disc_name);
                    event.mutable_disc()->set_sides(change.sides);
                    event.mutable_disc()->set_write_protected(change.write_protected);
                    event.mutable_disc()->set_format(change.format);
                    break;
                case DiscDriveEventType::EjectRequested:
                    event.set_type(DISC_EVENT_EJECT_REQUESTED);
                    break;
                case DiscDriveEventType::EjectCancelled:
                    event.set_type(DISC_EVENT_EJECT_CANCELLED);
                    break;
                case DiscDriveEventType::Ejected:
                    event.set_type(DISC_EVENT_EJECTED);
                    break;
                case DiscDriveEventType::ForceEjected:
                    event.set_type(DISC_EVENT_FORCE_EJECTED);
                    break;
                case DiscDriveEventType::MotorOn:
                    event.set_type(DISC_EVENT_MOTOR_ON);
                    break;
                case DiscDriveEventType::MotorOff:
                    event.set_type(DISC_EVENT_MOTOR_OFF);
                    break;
                case DiscDriveEventType::WriteFailureChanged:
                    event.set_type(DISC_EVENT_WRITE_FAILURE_CHANGED);
                    break;
            }

            broker_.publish(event);
        });
    }

    MachineType& machine_;
    std::mutex mutex_;
    Broker broker_;
    std::optional<std::filesystem::path> blank_discs_dirpath_;
    std::optional<std::filesystem::path> blank_hard_discs_dirpath_;
    const library::Library* floppy_library_ = nullptr;
};

} // namespace beebium::service

#endif // BEEBIUM_SERVICE_DISC_SERVICE_HPP
