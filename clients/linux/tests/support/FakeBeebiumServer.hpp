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

// An in-process stand-in for a Beebium server: the services a machine
// window's session uses, with a status stream the test writes event by event.

#ifndef BEEBIUM_LINUX_TESTS_FAKE_BEEBIUM_SERVER_HPP
#define BEEBIUM_LINUX_TESTS_FAKE_BEEBIUM_SERVER_HPP

#include "app/ApplicationInfo.hpp"

#include "beebium/host_identity/HostFingerprint.hpp"

#include "audio.grpc.pb.h"
#include "cassette.grpc.pb.h"
#include "disc.grpc.pb.h"
#include "econet.grpc.pb.h"
#include "econet_transport.grpc.pb.h"
#include "extension_ui.grpc.pb.h"
#include "indicator.grpc.pb.h"
#include "keyboard.grpc.pb.h"
#include "library.grpc.pb.h"
#include "peripheral_extension.grpc.pb.h"
#include "serial.grpc.pb.h"
#include "sideways.grpc.pb.h"
#include "system.grpc.pb.h"
#include "video.grpc.pb.h"
#include "debugger.grpc.pb.h"

#include "ScriptedPointerService.hpp"
#include "WaitUntil.hpp"

#include <grpcpp/grpcpp.h>

#include <QCoreApplication>
#include <QString>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <utility>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

namespace beebium::linux_client::testing {

using namespace std::chrono_literals;

// A status stream the test writes event by event; nullopt ends it.
class ScriptedSystemService final : public beebium::SystemService::Service {
public:
    std::string protocol_fingerprint{client_protocol_fingerprint()};
    std::string host_fingerprint = beebium::host_identity::host_fingerprint();
    // Which server this is (4.2a): the app's own version unless a test says.
    std::string server_version{client_version()};
    std::string build_id = "d0f1d9bf, 2026-12-05";

    // What the machine-control calls saw, and how they answer.
    std::mutex calls_mutex;
    std::string last_save_destination;
    bool last_save_replace = false;
    std::string last_name;
    std::string shutdown_authority;  // x-beebium-instance-uuid
    int shutdown_requests = 0;
    std::string release_authority;  // x-beebium-instance-uuid
    int release_requests = 0;
    bool save_fails = false;
    int save_requests = 0;
    std::string last_move_destination;
    // The code a move is refused with; OK lets it through.
    grpc::StatusCode move_refusal = grpc::StatusCode::OK;
    std::atomic<int> client_count{1};
    // GetSystemInfo blocks, as a stalled server's would, while this is set,
    // and answers again when it is cleared or the call is cancelled.
    std::atomic<bool> stall_system_info{false};
    std::atomic<int> stalled_calls{0};
    // Answers as a saved machine in this directory, when set (calls_mutex).
    std::string saved_machine_dirpath;

    void push(std::optional<beebium::ServerStatusEvent> event) {
        {
            std::lock_guard lock(mutex_);
            script_.push_back(std::move(event));
        }
        changed_.notify_all();
    }

    // WatchPacingStats: how many watch now, the interval the last asked
    // for, and the samples to send them.
    std::atomic<int> pacing_watchers{0};
    std::atomic<std::uint32_t> last_pacing_interval_ms{0};
    void push_pacing(const beebium::PacingStats& stats) {
        {
            std::lock_guard lock(mutex_);
            pacing_script_.push_back(stats);
        }
        changed_.notify_all();
    }
    // SetSpeedMultiplier: every multiplier asked for, in order (calls_mutex).
    std::vector<double> speed_requests;

    grpc::Status GetSystemInfo(grpc::ServerContext* context, const beebium::GetSystemInfoRequest*,
                               beebium::SystemInfo* info) override {
        info->set_protocol_fingerprint(protocol_fingerprint);
        info->set_host_fingerprint(host_fingerprint);
        info->set_server_version(server_version);
        info->set_build_id(build_id);
        info->mutable_identity()->set_name("Model B #1");
        info->mutable_identity()->set_description("Station 1.254");
        info->mutable_identity()->set_model_name("BBC Model B");
        info->mutable_connections()->set_client_count(client_count);
        {
            std::lock_guard lock(calls_mutex);
            if (!saved_machine_dirpath.empty()) {
                info->set_machine_saved(true);
                info->set_machine_dirpath(saved_machine_dirpath);
            }
        }
        if (stall_system_info) {
            ++stalled_calls;
            while (stall_system_info && !context->IsCancelled()) {
                std::this_thread::sleep_for(5ms);
            }
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
        }
        return grpc::Status::OK;
    }

    grpc::Status SaveMachine(grpc::ServerContext*, const beebium::SaveMachineRequest* request,
                             beebium::SaveMachineResponse* response) override {
        std::lock_guard lock(calls_mutex);
        last_save_destination = request->destination_dirpath();
        ++save_requests;
        last_save_replace = request->replace_existing();
        if (save_fails) {
            return {grpc::StatusCode::ALREADY_EXISTS, "destination exists"};
        }
        response->set_machine_dirpath(request->destination_dirpath().empty()
                                          ? std::string("/m/Saved.beebium-machine")
                                          : request->destination_dirpath());
        return grpc::Status::OK;
    }

    grpc::Status MoveMachine(grpc::ServerContext*, const beebium::MoveMachineRequest* request,
                             beebium::MoveMachineResponse* response) override {
        std::lock_guard lock(calls_mutex);
        last_move_destination = request->destination_dirpath();
        if (move_refusal != grpc::StatusCode::OK) {
            return {move_refusal, "refused by the fake server"};
        }
        response->set_machine_dirpath(request->destination_dirpath());
        return grpc::Status::OK;
    }

    grpc::Status SetMachineName(grpc::ServerContext*, const beebium::SetMachineNameRequest* request,
                                beebium::SetMachineNameResponse*) override {
        std::lock_guard lock(calls_mutex);
        last_name = request->name();
        return grpc::Status::OK;
    }

    grpc::Status ResetBattery(grpc::ServerContext*, const beebium::ResetBatteryRequest*,
                              beebium::ResetBatteryResponse* response) override {
        response->add_reset_units("integra-b-rtc");
        return grpc::Status::OK;
    }

    grpc::Status RequestShutdown(grpc::ServerContext* context, const beebium::ShutdownRequest*,
                                 beebium::ShutdownResponse* response) override {
        std::lock_guard lock(calls_mutex);
        ++shutdown_requests;
        const auto found = context->client_metadata().find("x-beebium-instance-uuid");
        if (found != context->client_metadata().end()) {
            shutdown_authority = std::string(found->second.data(), found->second.size());
        }
        response->set_accepted(true);
        return grpc::Status::OK;
    }

    grpc::Status ReleaseFromLauncher(grpc::ServerContext* context,
                                     const beebium::ReleaseFromLauncherRequest*,
                                     beebium::ReleaseFromLauncherResponse* response) override {
        std::lock_guard lock(calls_mutex);
        ++release_requests;
        const auto found = context->client_metadata().find("x-beebium-instance-uuid");
        if (found != context->client_metadata().end()) {
            release_authority = std::string(found->second.data(), found->second.size());
        }
        response->set_message("released");
        return grpc::Status::OK;
    }

    grpc::Status WatchServerStatus(grpc::ServerContext* context,
                                   const beebium::WatchServerStatusRequest*,
                                   grpc::ServerWriter<beebium::ServerStatusEvent>* writer) override {
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            auto next = std::move(script_.front());
            script_.pop_front();
            lock.unlock();
            if (!next) {
                return grpc::Status::OK;
            }
            writer->Write(*next);
        }
    }

    grpc::Status WatchPacingStats(grpc::ServerContext* context,
                                  const beebium::WatchPacingStatsRequest* request,
                                  grpc::ServerWriter<beebium::PacingStats>* writer) override {
        last_pacing_interval_ms = request->interval_ms();
        ++pacing_watchers;
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !pacing_script_.empty(); });
            if (context->IsCancelled()) {
                --pacing_watchers;
                return grpc::Status::CANCELLED;
            }
            if (pacing_script_.empty()) {
                continue;
            }
            const beebium::PacingStats next = pacing_script_.front();
            pacing_script_.pop_front();
            lock.unlock();
            writer->Write(next);
        }
    }

    grpc::Status SetSpeedMultiplier(grpc::ServerContext*,
                                    const beebium::SetSpeedMultiplierRequest* request,
                                    beebium::SetSpeedMultiplierResponse* response) override {
        std::lock_guard lock(calls_mutex);
        speed_requests.push_back(request->speed_multiplier());
        response->set_speed_multiplier(request->speed_multiplier());
        return grpc::Status::OK;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::optional<beebium::ServerStatusEvent>> script_;
    std::deque<beebium::PacingStats> pacing_script_;
};

// A frame stream that never sends, and scripted screen text: holds are
// numbered from 42, and a hold released or listed as expired is unknown.
class QuietVideoService final : public beebium::VideoService::Service {
public:
    std::mutex screen_mutex;
    beebium::ScreenText reading;            // under screen_mutex
    beebium::ScreenGeometry hold_geometry;  // under screen_mutex
    std::vector<beebium::GetScreenTextRequest> text_requests;  // under screen_mutex
    std::vector<std::uint64_t> released;    // under screen_mutex
    std::vector<std::uint64_t> expired;     // under screen_mutex
    std::atomic<std::uint64_t> next_hold{42};
    std::atomic<int> holds{0};
    std::atomic<bool> holds_asked_frame{false};
    std::atomic<bool> refuse_hold{false};

    grpc::Status HoldScreen(grpc::ServerContext*, const beebium::HoldScreenRequest* request,
                            beebium::ScreenHold* hold) override {
        if (refuse_hold) {
            return {grpc::StatusCode::RESOURCE_EXHAUSTED, "too many holds"};
        }
        ++holds;
        holds_asked_frame = request->include_frame();
        hold->set_hold_id(next_hold++);
        std::lock_guard lock(screen_mutex);
        *hold->mutable_geometry() = hold_geometry;
        if (request->include_frame()) {
            auto* frame = hold->mutable_frame();
            frame->set_frame_number(hold_geometry.frame_number());
            frame->set_width(640);
            frame->set_height(256);
            frame->set_display_width(640);
            frame->set_display_height(256);
            frame->set_field_order(beebium::PROGRESSIVE);
            frame->set_pixels(std::string(std::size_t{640} * 256 * 4, '\x20'));
        }
        return grpc::Status::OK;
    }
    grpc::Status ReleaseScreen(grpc::ServerContext*, const beebium::ReleaseScreenRequest* request,
                               beebium::ReleaseScreenResponse*) override {
        std::lock_guard lock(screen_mutex);
        released.push_back(request->hold_id());
        return grpc::Status::OK;
    }
    grpc::Status GetScreenText(grpc::ServerContext*, const beebium::GetScreenTextRequest* request,
                               beebium::ScreenText* text) override {
        std::lock_guard lock(screen_mutex);
        text_requests.push_back(*request);
        const auto unknown = [&](std::uint64_t id) {
            return std::find(released.begin(), released.end(), id) != released.end() ||
                   std::find(expired.begin(), expired.end(), id) != expired.end();
        };
        if (request->has_hold_id() && unknown(request->hold_id())) {
            return {grpc::StatusCode::NOT_FOUND, "no screen is held under that id"};
        }
        *text = reading;
        return grpc::Status::OK;
    }

    grpc::Status GetConfig(grpc::ServerContext*, const beebium::GetConfigRequest*,
                           beebium::VideoConfig* config) override {
        config->set_width(640);
        config->set_height(256);
        config->set_framerate_hz(50);
        return grpc::Status::OK;
    }
    grpc::Status SubscribeFrames(grpc::ServerContext* context, const beebium::SubscribeFramesRequest*,
                                 grpc::ServerWriter<beebium::Frame>*) override {
        while (!context->IsCancelled()) {
            std::this_thread::sleep_for(10ms);
        }
        return grpc::Status::CANCELLED;
    }
};

// The SN76489 alone, as the server describes it, and a scripted stream of
// chunks: push a chunk to send it, nullopt to end the stream.
class ScriptedAudioService final : public beebium::AudioService::Service {
public:
    std::atomic<int> format_calls{0};
    std::atomic<int> subscriptions{0};

    void push(std::optional<beebium::AudioChunk> chunk) {
        {
            std::lock_guard lock(mutex_);
            script_.push_back(std::move(chunk));
        }
        changed_.notify_all();
    }

    grpc::Status GetAudioFormat(grpc::ServerContext*, const beebium::GetAudioFormatRequest*,
                                beebium::AudioFormat* format) override {
        ++format_calls;
        format->set_sample_rate(48000);
        format->set_source_count(2);
        auto* group = format->add_groups();
        group->set_group_id(1);
        group->set_group_name("Internal Sound");
        const char* names[2][2] = {{"Tone 0", "Tone 1"}, {"Tone 2", "Noise"}};
        for (std::uint32_t field = 0; field < 2; ++field) {
            auto* source = format->add_sources();
            source->set_source_index(field);
            source->set_source_name("SN76489");
            source->set_encoding(beebium::ENCODING_2X16BIT_SIGNED);
            source->set_group_id(1);
            source->add_channel_names(names[field][0]);
            source->add_channel_names(names[field][1]);
        }
        return grpc::Status::OK;
    }

    grpc::Status SubscribeAudio(grpc::ServerContext* context, const beebium::SubscribeAudioRequest*,
                                grpc::ServerWriter<beebium::AudioChunk>* writer) override {
        ++subscriptions;
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            auto next = std::move(script_.front());
            script_.pop_front();
            lock.unlock();
            if (!next) {
                return grpc::Status::OK;
            }
            writer->Write(*next);
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::optional<beebium::AudioChunk>> script_;
};

// A chunk of `count` two-field frames starting at produced sample `sequence`,
// every field `value`.
inline beebium::AudioChunk audio_chunk(std::uint64_t sequence, std::uint32_t count,
                                       std::uint32_t value = 0) {
    beebium::AudioChunk chunk;
    chunk.set_sequence(sequence);
    chunk.set_sample_count(count);
    std::string bytes(static_cast<std::size_t>(count) * 2 * 4, '\0');
    for (std::size_t word = 0; word < static_cast<std::size_t>(count) * 2; ++word) {
        std::memcpy(&bytes[word * 4], &value, 4);
    }
    chunk.set_samples(bytes);
    return chunk;
}

// Two floppy drives that behave as the server's do: an insert succeeds
// unless told to fail, and announces itself on the event stream; a safe
// eject asks, then completes unless the drive is held busy; an immediate
// one force-ejects; CancelEject abandons a pending one. Blank discs are two
// templates; CreateDisc writes an empty file with the template's extension.
class ScriptedDiscService final : public beebium::DiscService::Service {
public:
    struct Drive {
        beebium::DiscDriveState state = beebium::DISC_DRIVE_STATE_EMPTY;
        std::string name;
        std::string url;
        bool motor = false;
        bool write_protected = false;
        std::string library_id;  // a borrowed disc's; its url is the id too
        std::string library_title;
        // The server's sentence while the image cannot be written back.
        std::string write_failure;
    };

    std::mutex calls_mutex;
    bool has_controller = true;
    std::vector<Drive> drives{Drive{}, Drive{}};
    // The next insert fails with this kind and message, when set.
    std::optional<std::pair<beebium::DiscErrorKind, std::string>> fail_next_insert;
    // A safe eject waits while this is set, as a drive whose motor runs.
    bool drive_busy = false;
    std::vector<std::string> inserted_urls;
    // The library discs an insert by bare id finds, by id, with their titles.
    std::map<std::string, std::string> library_titles{
        {"acorn-welcome-disc_1_22", "Acorn Welcome Disc 1.22"},
        {"acorn-econet-utilities", "Acorn Econet Utilities"}};
    int immediate_ejects = 0;
    int cancels = 0;
    int restores = 0;
    std::optional<bool> last_save_overwrite;
    std::atomic<int> subscriptions{0};

    void push(std::optional<beebium::DiscEvent> event) {
        {
            std::lock_guard lock(mutex_);
            script_.push_back(std::move(event));
        }
        changed_.notify_all();
    }
    // An event as the server would send it.
    void announce(beebium::DiscEventType type, std::uint32_t drive) {
        beebium::DiscEvent event;
        event.set_type(type);
        event.set_drive(drive);
        {
            std::lock_guard lock(calls_mutex);
            if (drive < drives.size() && !drives[drive].name.empty()) {
                event.mutable_disc()->set_name(drives[drive].name);
                event.mutable_disc()->set_format("SSD");
                event.mutable_disc()->set_sides(1);
                event.set_disc_url(drives[drive].url);
            }
        }
        push(event);
    }

    // The image of `drive` can no longer be written, or now can again
    // (empty): kept in the status and announced, as the server does.
    void set_write_failure(std::uint32_t drive, const std::string& sentence) {
        {
            std::lock_guard lock(calls_mutex);
            drives[drive].write_failure = sentence;
        }
        beebium::DiscEvent event;
        event.set_type(beebium::DISC_EVENT_WRITE_FAILURE_CHANGED);
        event.set_drive(drive);
        event.set_write_failure(sentence);
        push(event);
    }

    grpc::Status GetDriveStatus(grpc::ServerContext*, const beebium::GetDriveStatusRequest*,
                                beebium::GetDriveStatusResponse* response) override {
        std::lock_guard lock(calls_mutex);
        response->set_has_disc_controller(has_controller);
        if (!has_controller) {
            return grpc::Status::OK;
        }
        response->set_controller_type("WD1770");
        for (std::uint32_t i = 0; i < drives.size(); ++i) {
            auto* status = response->add_drives();
            status->set_drive(i);
            status->set_state(drives[i].state);
            status->set_disc_name(drives[i].name);
            status->set_disc_url(drives[i].url);
            status->set_motor_on(drives[i].motor);
            status->set_write_protected(drives[i].write_protected);
            status->set_library_id(drives[i].library_id);
            status->set_library_title(drives[i].library_title);
            status->set_write_failure(drives[i].write_failure);
            if (!drives[i].name.empty()) {
                status->mutable_disc()->set_name(drives[i].name);
                status->mutable_disc()->set_format("SSD");
                status->mutable_disc()->set_sides(1);
                status->mutable_disc()->set_write_protected(drives[i].write_protected);
            }
        }
        return grpc::Status::OK;
    }

    grpc::Status InsertDisc(grpc::ServerContext*, const beebium::InsertDiscRequest* request,
                            beebium::InsertDiscResponse* response) override {
        {
            std::lock_guard lock(calls_mutex);
            inserted_urls.push_back(request->url());
            if (fail_next_insert) {
                response->set_success(false);
                response->set_kind(fail_next_insert->first);
                response->set_error(fail_next_insert->second);
                fail_next_insert.reset();
                return grpc::Status::OK;
            }
            if (request->drive() >= drives.size()) {
                response->set_kind(beebium::DISC_ERROR_KIND_INVALID_DRIVE);
                response->set_error("invalid drive number");
                return grpc::Status::OK;
            }
            Drive& drive = drives[request->drive()];
            if (drive.state != beebium::DISC_DRIVE_STATE_EMPTY) {
                response->set_kind(beebium::DISC_ERROR_KIND_DRIVE_OCCUPIED);
                response->set_error("drive 0 already holds a disc");
                return grpc::Status::OK;
            }
            const std::string& url = request->url();
            std::string name = url.substr(url.find_last_of('/') + 1);
            bool borrowed = false;
            // A bare name is a library id, as the server takes one.
            if (url.find('/') == std::string::npos && url.find(':') == std::string::npos) {
                const auto found = library_titles.find(url);
                if (found == library_titles.end()) {
                    response->set_kind(beebium::DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC);
                    response->set_error("the disc library holds no disc called " + url);
                    return grpc::Status::OK;
                }
                name = found->second;
                borrowed = true;
            }
            drive.state = beebium::DISC_DRIVE_STATE_LOADED;
            drive.url = url;
            drive.name = name;
            // As the server's: the status says borrowed, the event does not.
            drive.library_id = borrowed ? url : std::string();
            drive.library_title = borrowed ? name : std::string();
            response->set_success(true);
            response->mutable_disc()->set_name(drive.name);
            response->mutable_disc()->set_format("SSD");
            response->mutable_disc()->set_sides(1);
        }
        announce(beebium::DISC_EVENT_INSERTED, request->drive());
        return grpc::Status::OK;
    }

    grpc::Status EjectDisc(grpc::ServerContext*, const beebium::EjectDiscRequest* request,
                           beebium::EjectDiscResponse* response) override {
        bool complete = false;
        {
            std::lock_guard lock(calls_mutex);
            if (request->drive() >= drives.size() ||
                drives[request->drive()].state == beebium::DISC_DRIVE_STATE_EMPTY) {
                response->set_error("drive empty");
                return grpc::Status::OK;
            }
            // A safe eject never loses what the guest wrote; a forced one
            // says what it lost.
            const std::string& failure = drives[request->drive()].write_failure;
            if (!failure.empty() && !request->immediate()) {
                response->set_kind(beebium::DISC_ERROR_KIND_WRITE_FAILED);
                response->set_error(failure);
                return grpc::Status::OK;
            }
            if (!failure.empty()) {
                response->set_write_failure("The changes to " + drives[request->drive()].name +
                                            " were not saved.");
            }
            response->set_accepted(true);
            if (request->immediate()) {
                ++immediate_ejects;
            }
            complete = request->immediate() || !drive_busy;
            drives[request->drive()].state = beebium::DISC_DRIVE_STATE_EJECTING;
        }
        if (!request->immediate()) {
            announce(beebium::DISC_EVENT_EJECT_REQUESTED, request->drive());
        }
        if (complete) {
            {
                std::lock_guard lock(calls_mutex);
                drives[request->drive()] = Drive{};
            }
            announce(request->immediate() ? beebium::DISC_EVENT_FORCE_EJECTED
                                          : beebium::DISC_EVENT_EJECTED,
                     request->drive());
        }
        return grpc::Status::OK;
    }

    grpc::Status CancelEject(grpc::ServerContext*, const beebium::CancelEjectRequest* request,
                             beebium::CancelEjectResponse* response) override {
        {
            std::lock_guard lock(calls_mutex);
            ++cancels;
            if (request->drive() >= drives.size() ||
                drives[request->drive()].state != beebium::DISC_DRIVE_STATE_EJECTING) {
                response->set_error("no eject pending");
                return grpc::Status::OK;
            }
            drives[request->drive()].state = beebium::DISC_DRIVE_STATE_LOADED;
            response->set_cancelled(true);
        }
        announce(beebium::DISC_EVENT_EJECT_CANCELLED, request->drive());
        return grpc::Status::OK;
    }

    grpc::Status ListBlankDiscs(grpc::ServerContext*, const beebium::ListBlankDiscsRequest*,
                                beebium::ListBlankDiscsResponse* response) override {
        for (const char* filename : {"Acorn DFS 80T DS 400K.dsd", "Acorn DFS 80T SS 200K.ssd"}) {
            auto* disc = response->add_discs();
            const std::string name(filename);
            disc->set_filename(name);
            disc->set_label(name.substr(0, name.find_last_of('.')));
            disc->set_kind("floppy");
            disc->set_size_bytes(name.find(".dsd") != std::string::npos ? 409600 : 204800);
        }
        return grpc::Status::OK;
    }

    grpc::Status CreateDisc(grpc::ServerContext*, const beebium::CreateDiscRequest* request,
                            beebium::CreateDiscResponse* response) override {
        const std::string& label = request->label();
        std::string extension;
        if (label == "Acorn DFS 80T DS 400K") {
            extension = ".dsd";
        } else if (label == "Acorn DFS 80T SS 200K") {
            extension = ".ssd";
        } else {
            response->set_kind(beebium::CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL);
            response->set_error("no blank disc is called " + label);
            return grpc::Status::OK;
        }
        std::string path = request->destination_path();
        const auto dot = path.find_last_of('.');
        const auto slash = path.find_last_of('/');
        if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
            path += extension;
        } else if (path.substr(dot) != extension) {
            response->set_kind(beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION);
            response->set_error("a blank disc from " + label + " must end in " + extension);
            return grpc::Status::OK;
        }
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (!file) {
            response->set_kind(beebium::CREATE_DISC_ERROR_KIND_WRITE_FAILED);
            response->set_error("cannot write " + path);
            return grpc::Status::OK;
        }
        std::fclose(file);
        response->set_success(true);
        response->set_created_path(path);
        return grpc::Status::OK;
    }

    // The working copy out to a file, by CreateDisc's rules: a bare name
    // gains the disc's extension, another extension is refused.
    grpc::Status SaveDiscCopy(grpc::ServerContext*, const beebium::SaveDiscCopyRequest* request,
                              beebium::SaveDiscCopyResponse* response) override {
        std::lock_guard lock(calls_mutex);
        last_save_overwrite = request->overwrite();
        if (request->drive() >= drives.size() ||
            drives[request->drive()].state == beebium::DISC_DRIVE_STATE_EMPTY) {
            response->set_kind(beebium::DISC_ERROR_KIND_NO_DISC);
            response->set_error("drive " + std::to_string(request->drive()) + " holds no disc");
            return grpc::Status::OK;
        }
        if (drives[request->drive()].library_id.empty()) {
            response->set_kind(beebium::DISC_ERROR_KIND_NOT_BORROWED);
            response->set_error("the disc in drive " + std::to_string(request->drive()) +
                                " is not borrowed from the library");
            return grpc::Status::OK;
        }
        std::string path = request->destination_path();
        const auto dot = path.find_last_of('.');
        const auto slash = path.find_last_of('/');
        if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
            path += ".ssd";
        } else if (path.substr(dot) != ".ssd") {
            response->set_kind(beebium::DISC_ERROR_KIND_WRONG_EXTENSION);
            response->set_error("a copy of this disc must end in .ssd");
            return grpc::Status::OK;
        }
        if (std::FILE* existing = std::fopen(path.c_str(), "rb")) {
            std::fclose(existing);
            if (!request->overwrite()) {
                response->set_kind(beebium::DISC_ERROR_KIND_DESTINATION_EXISTS);
                response->set_error(path + " already exists");
                return grpc::Status::OK;
            }
        }
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (!file) {
            response->set_kind(beebium::DISC_ERROR_KIND_WRITE_FAILED);
            response->set_error("cannot write " + path);
            return grpc::Status::OK;
        }
        std::fclose(file);
        response->set_success(true);
        response->set_created_path(path);
        return grpc::Status::OK;
    }

    // As the server's: the borrowed disc goes out and a fresh copy comes in.
    grpc::Status RestoreOriginalDisc(grpc::ServerContext*,
                                     const beebium::RestoreOriginalDiscRequest* request,
                                     beebium::RestoreOriginalDiscResponse* response) override {
        Drive restored;
        {
            std::lock_guard lock(calls_mutex);
            if (request->drive() >= drives.size() || drives[request->drive()].library_id.empty()) {
                response->set_kind(beebium::DISC_ERROR_KIND_NOT_BORROWED);
                response->set_error("that drive holds no borrowed disc");
                return grpc::Status::OK;
            }
            ++restores;
            restored = drives[request->drive()];
            drives[request->drive()] = Drive{};
        }
        announce(beebium::DISC_EVENT_EJECTED, request->drive());
        {
            std::lock_guard lock(calls_mutex);
            drives[request->drive()] = restored;
            response->set_success(true);
            response->mutable_disc()->set_name(restored.name);
        }
        announce(beebium::DISC_EVENT_INSERTED, request->drive());
        return grpc::Status::OK;
    }

    grpc::Status SubscribeDiscEvents(grpc::ServerContext* context,
                                     const beebium::SubscribeDiscEventsRequest*,
                                     grpc::ServerWriter<beebium::DiscEvent>* writer) override {
        ++subscriptions;
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            auto next = std::move(script_.front());
            script_.pop_front();
            lock.unlock();
            if (!next) {
                return grpc::Status::OK;
            }
            writer->Write(*next);
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::optional<beebium::DiscEvent>> script_;
};

// The library as the server lists it, judged against the running machine:
// out of title order, so a client that sorts is seen to; one item not
// usable here, with the server's reason.
class ScriptedLibraryService final : public beebium::LibraryService::Service {
public:
    struct Item {
        std::string id;
        std::string title;
        bool usable = true;
        std::string reason;
        bool writable = true;
        std::string description;
        std::string extension = ".ssd";
        bool from_preset = false;  // the machine's own library's, not the built-in one's
    };

    std::mutex mutex;
    std::vector<Item> floppy_discs{
        {"acorn-welcome-disc_1_22", "Acorn Welcome Disc 1.22", true, "", true,
         "The disc that came with the BBC Micro."},
        {"hybrid-music-5000-system-disc_4", "Hybrid Music 5000 System Disc 4", false,
         "needs the Hybrid Music 5000 fitted", true, ""},
        {"acorn-econet-utilities", "Acorn Econet Utilities", true, "", true, ""}};
    // A plain UEF, writable; a CSW, read-only; one not usable here.
    std::vector<Item> tapes{
        {"acorn-welcome-tape", "Acorn Welcome Tape", true, "", true,
         "The cassette that came with the BBC Micro.", ".uef"},
        {"hybrid-music-5000-demo-tape", "Hybrid Music 5000 Demo Tape", false,
         "needs the Hybrid Music 5000 fitted", true, "", ".uef"},
        {"acorn-demonstration-tape", "Acorn Demonstration Tape", true, "", false, "", ".csw"}};
    std::atomic<int> list_requests{0};
    beebium::LibraryItemKind last_kind = beebium::LIBRARY_ITEM_KIND_UNSPECIFIED;

    grpc::Status ListLibrary(grpc::ServerContext*, const beebium::ListLibraryRequest* request,
                             beebium::ListLibraryResponse* response) override {
        std::lock_guard lock(mutex);
        ++list_requests;
        last_kind = request->kind();
        const auto list = [&](const std::vector<Item>& items, beebium::LibraryItemKind kind) {
            if (request->kind() != kind && request->kind() != beebium::LIBRARY_ITEM_KIND_UNSPECIFIED) {
                return;
            }
            for (const Item& item : items) {
                add(response, item, kind);
            }
        };
        list(floppy_discs, beebium::LIBRARY_ITEM_KIND_FLOPPY_DISC);
        list(tapes, beebium::LIBRARY_ITEM_KIND_TAPE);
        return grpc::Status::OK;
    }

private:
    static void add(beebium::ListLibraryResponse* response, const Item& item,
                    beebium::LibraryItemKind kind) {
        {
            auto* listed = response->add_items();
            listed->set_id(item.id);
            listed->set_kind(kind);
            listed->set_filename(item.id + item.extension);
            listed->set_title(item.title);
            listed->set_description(item.description);
            listed->set_usable(item.usable);
            listed->set_reason(item.reason);
            listed->set_writable(item.writable);
            listed->set_origin(item.from_preset ? beebium::LIBRARY_ITEM_ORIGIN_PRESET
                                                : beebium::LIBRARY_ITEM_ORIGIN_BUILTIN);
        }
    }
};

// The cassette deck as the server keeps it: an insert leaves it stopped at
// the start; the keys change the transport as the deck's state table says;
// every change goes out on the status stream, the current status first.
// A tape whose URL ends in .csw is a CSW, one in .wav a WAV, neither of
// which can be recorded on.
// Blank tapes are two templates; CreateTape writes an empty .uef.
class ScriptedCassetteService final : public beebium::CassetteService::Service {
public:
    std::mutex calls_mutex;
    bool has_interface = true;
    double duration_seconds = 600.0;
    // A UEF goes in where the server cannot write it back.
    bool uef_read_only = false;
    // The next insert fails with this kind and sentence, when set.
    std::optional<std::pair<beebium::CassetteErrorKind, std::string>> fail_next_insert;
    std::vector<std::string> inserted_urls;
    // The library tapes an insert by bare id finds: id to title and file.
    std::map<std::string, std::pair<std::string, std::string>> library_tapes{
        {"acorn-welcome-tape", {"Acorn Welcome Tape", "acorn-welcome-tape.uef"}},
        {"acorn-demonstration-tape", {"Acorn Demonstration Tape", "acorn-demonstration-tape.csw"}}};
    int restores = 0;
    std::optional<bool> last_save_overwrite;
    // The keys pressed, in order: "play", "stop", "seek 12.5", ...
    std::vector<std::string> calls;
    std::uint32_t min_interval_ms = 0;
    std::atomic<int> subscriptions{0};
    // The live streams: each one's format, and the bytes of samples taken.
    std::vector<beebium::AudioInputFormat> live_formats;
    std::size_t live_bytes = 0;
    bool live_closed_by_client = false;

    // A live tape's ring, as the server reports it.
    void set_live_ring(double fill, std::uint64_t overruns, std::uint64_t underruns) {
        {
            std::lock_guard lock(calls_mutex);
            status_.set_live_ring_fill(fill);
            status_.set_live_overruns(overruns);
            status_.set_live_underruns(underruns);
        }
        publish();
    }
    std::size_t live_bytes_taken() {
        std::lock_guard lock(calls_mutex);
        return live_bytes;
    }

    grpc::Status StreamAudio(grpc::ServerContext* context,
                             grpc::ServerReader<beebium::AudioInputChunk>* reader,
                             beebium::StreamAudioSummary* summary) override {
        beebium::AudioInputChunk chunk;
        if (!reader->Read(&chunk) || !chunk.has_format()) {
            summary->set_kind(beebium::CASSETTE_ERROR_KIND_INVALID_FORMAT);
            summary->set_error("A live stream begins with its format.");
            return grpc::Status::OK;
        }
        {
            std::lock_guard lock(calls_mutex);
            if (status_.tape_inserted()) {
                summary->set_kind(beebium::CASSETTE_ERROR_KIND_DECK_OCCUPIED);
                summary->set_error("The cassette deck already holds " + status_.tape().name() +
                                   "; eject it before playing a live input.");
                return grpc::Status::OK;
            }
            live_formats.push_back(chunk.format());
            status_.set_tape_inserted(true);
            beebium::TapeMetadata& tape = *status_.mutable_tape();
            tape.Clear();
            tape.set_name(chunk.format().device_name());
            tape.set_format("LIVE");
            tape.set_sample_rate(chunk.format().sample_rate());
            status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED);
            status_.set_position_seconds(0.0);
            live_context_ = context;
        }
        publish();
        std::uint64_t bytes = 0;
        while (reader->Read(&chunk)) {
            bytes += chunk.samples().size();
            std::lock_guard lock(calls_mutex);
            live_bytes += chunk.samples().size();
        }
        {
            std::lock_guard lock(calls_mutex);
            live_closed_by_client = !context->IsCancelled() && live_context_ == context;
            if (live_context_ == context) {
                eject_locked();
                live_context_ = nullptr;
            }
        }
        publish();
        summary->set_samples_received(bytes / 2);
        return grpc::Status::OK;
    }

    // As the machine moves the relay or the tape.
    void set_motor(bool on) {
        {
            std::lock_guard lock(calls_mutex);
            status_.set_motor_on(on);
        }
        publish();
    }
    void set_position(double seconds) {
        {
            std::lock_guard lock(calls_mutex);
            status_.set_position_seconds(seconds);
        }
        publish();
    }
    // The tape's signal map, published as the server does once it is made
    // (or made again after a recording): ready, and one more generation.
    void publish_signal_map(const std::string& levels) {
        {
            std::lock_guard lock(calls_mutex);
            signal_levels_ = levels;
            status_.set_signal_map_ready(true);
            status_.set_signal_map_generation(status_.signal_map_generation() + 1);
        }
        publish();
    }
    int signal_map_fetches() {
        std::lock_guard lock(calls_mutex);
        return signal_map_fetches_;
    }
    grpc::Status GetTapeSignalMap(grpc::ServerContext*, const beebium::GetTapeSignalMapRequest*,
                                  beebium::TapeSignalMap* response) override {
        std::lock_guard lock(calls_mutex);
        ++signal_map_fetches_;
        if (!status_.tape_inserted()) {
            response->set_kind(beebium::CASSETTE_ERROR_KIND_DECK_EMPTY);
            response->set_error("The cassette deck is empty.");
            return grpc::Status::OK;
        }
        response->set_success(true);
        response->set_ready(status_.signal_map_ready());
        if (status_.signal_map_ready()) {
            response->set_seconds(static_cast<std::uint32_t>(signal_levels_.size()));
            response->set_levels(signal_levels_);
        }
        return grpc::Status::OK;
    }

    // The transport as the server reports it, however it got there.
    void set_transport(beebium::TapeTransport transport) {
        {
            std::lock_guard lock(calls_mutex);
            status_.set_transport(transport);
        }
        publish();
    }
    // A live input in the deck, as another client's stream puts it there.
    void load_live(const std::string& name) {
        {
            std::lock_guard lock(calls_mutex);
            status_.set_tape_inserted(true);
            beebium::TapeMetadata& tape = *status_.mutable_tape();
            tape.Clear();
            tape.set_name(name);
            tape.set_format("LIVE");
            tape.set_sample_rate(48000);
            status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED);
            status_.set_position_seconds(0.0);
        }
        publish();
    }
    // A tape in the deck as a preset puts it there, without an insert call.
    void load(const std::string& url) {
        {
            std::lock_guard lock(calls_mutex);
            take(url);
        }
        publish();
    }
    std::vector<std::string> pressed() {
        std::lock_guard lock(calls_mutex);
        return calls;
    }

    grpc::Status InsertTape(grpc::ServerContext*, const beebium::InsertTapeRequest* request,
                            beebium::InsertTapeResponse* response) override {
        {
            std::lock_guard lock(calls_mutex);
            inserted_urls.push_back(request->url());
            if (refused(response)) {
                return grpc::Status::OK;
            }
            if (fail_next_insert) {
                response->set_kind(fail_next_insert->first);
                response->set_error(fail_next_insert->second);
                fail_next_insert.reset();
                return grpc::Status::OK;
            }
            if (status_.tape_inserted()) {
                response->set_kind(beebium::CASSETTE_ERROR_KIND_DECK_OCCUPIED);
                response->set_error("The cassette deck already holds " + status_.tape().name() +
                                    "; eject it before inserting " + name_of(request->url()) + ".");
                return grpc::Status::OK;
            }
            const std::string& url = request->url();
            // A bare name is a library id, as the server takes one.
            if (url.find('/') == std::string::npos && url.find(':') == std::string::npos) {
                const auto found = library_tapes.find(url);
                if (found == library_tapes.end()) {
                    response->set_kind(beebium::CASSETTE_ERROR_KIND_UNKNOWN_LIBRARY_TAPE);
                    response->set_error("The tape library holds no tape called " + url + ".");
                    return grpc::Status::OK;
                }
                borrow(url, found->second.first, found->second.second);
            } else {
                take(url);
            }
            response->set_success(true);
            *response->mutable_tape() = status_.tape();
        }
        publish();
        return grpc::Status::OK;
    }

    // The working copy out to a file: a bare name gains .uef.
    grpc::Status SaveTapeCopy(grpc::ServerContext*, const beebium::SaveTapeCopyRequest* request,
                              beebium::SaveTapeCopyResponse* response) override {
        std::lock_guard lock(calls_mutex);
        last_save_overwrite = request->overwrite();
        if (!status_.tape_inserted()) {
            response->set_kind(beebium::CASSETTE_ERROR_KIND_DECK_EMPTY);
            response->set_error("The cassette deck holds no tape.");
            return grpc::Status::OK;
        }
        if (status_.library_id().empty()) {
            response->set_kind(beebium::CASSETTE_ERROR_KIND_NOT_BORROWED);
            response->set_error("The tape in the deck is not borrowed from the library.");
            return grpc::Status::OK;
        }
        std::string path = request->destination_path();
        const auto dot = path.find_last_of('.');
        const auto slash = path.find_last_of('/');
        if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
            path += ".uef";
        } else if (path.substr(dot) != ".uef") {
            response->set_kind(beebium::CASSETTE_ERROR_KIND_WRONG_EXTENSION);
            response->set_error("A copy of this tape must end in .uef.");
            return grpc::Status::OK;
        }
        if (std::FILE* existing = std::fopen(path.c_str(), "rb")) {
            std::fclose(existing);
            if (!request->overwrite()) {
                response->set_kind(beebium::CASSETTE_ERROR_KIND_DESTINATION_EXISTS);
                response->set_error("A file already exists at " + path + ".");
                return grpc::Status::OK;
            }
        }
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (!file) {
            response->set_kind(beebium::CASSETTE_ERROR_KIND_WRITE_FAILED);
            response->set_error("Beebium could not write " + path + ".");
            return grpc::Status::OK;
        }
        std::fclose(file);
        response->set_success(true);
        response->set_created_path(path);
        return grpc::Status::OK;
    }

    // A fresh working copy from the master, at the start, stopped.
    grpc::Status RestoreOriginalTape(grpc::ServerContext*, const beebium::RestoreOriginalTapeRequest*,
                                     beebium::RestoreOriginalTapeResponse* response) override {
        {
            std::lock_guard lock(calls_mutex);
            if (status_.library_id().empty()) {
                response->set_kind(beebium::CASSETTE_ERROR_KIND_NOT_BORROWED);
                response->set_error("The tape in the deck is not borrowed from the library.");
                return grpc::Status::OK;
            }
            ++restores;
            const std::string id = status_.library_id();
            const auto& [title, filename] = library_tapes.at(id);
            borrow(id, title, filename);
            response->set_success(true);
            *response->mutable_tape() = status_.tape();
        }
        publish();
        return grpc::Status::OK;
    }

    grpc::Status EjectTape(grpc::ServerContext*, const beebium::EjectTapeRequest*,
                           beebium::CassetteResponse* response) override {
        return key("eject", response, [this] {
            // Ejecting a live tape ends its stream.
            if (live_context_) {
                live_context_->TryCancel();
                live_context_ = nullptr;
            }
            eject_locked();
        });
    }
    grpc::Status Play(grpc::ServerContext*, const beebium::PlayRequest*,
                      beebium::CassetteResponse* response) override {
        return key("play", response, [this] {
            status_.set_transport(at_end() ? beebium::TAPE_TRANSPORT_STOPPED
                                           : beebium::TAPE_TRANSPORT_PLAYING);
        });
    }
    grpc::Status Stop(grpc::ServerContext*, const beebium::StopRequest*,
                      beebium::CassetteResponse* response) override {
        return key("stop", response,
                   [this] { status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED); });
    }
    grpc::Status Rewind(grpc::ServerContext*, const beebium::RewindRequest*,
                        beebium::CassetteResponse* response) override {
        if (refuse_live("rewind", response)) {
            return grpc::Status::OK;
        }
        return key("rewind", response, [this] {
            status_.set_transport(status_.position_seconds() <= 0.0
                                      ? beebium::TAPE_TRANSPORT_STOPPED
                                      : beebium::TAPE_TRANSPORT_REWINDING);
        });
    }
    grpc::Status FastForward(grpc::ServerContext*, const beebium::FastForwardRequest*,
                             beebium::CassetteResponse* response) override {
        if (refuse_live("fast forward", response)) {
            return grpc::Status::OK;
        }
        return key("fast forward", response, [this] {
            status_.set_transport(at_end() ? beebium::TAPE_TRANSPORT_STOPPED
                                           : beebium::TAPE_TRANSPORT_FAST_FORWARDING);
        });
    }
    grpc::Status Record(grpc::ServerContext*, const beebium::RecordRequest*,
                        beebium::CassetteResponse* response) override {
        if (refuse_live("record", response)) {
            return grpc::Status::OK;
        }
        {
            std::lock_guard lock(calls_mutex);
            if (status_.tape_inserted() && !status_.tape().recordable()) {
                calls.push_back("record");
                response->set_kind(beebium::CASSETTE_ERROR_KIND_READ_ONLY);
                response->set_error("The tape " + status_.tape().name() +
                                    " is a CSW image, and Beebium records only on UEF tapes.");
                return grpc::Status::OK;
            }
        }
        return key("record", response, [this] {
            status_.set_transport(at_end() ? beebium::TAPE_TRANSPORT_STOPPED
                                           : beebium::TAPE_TRANSPORT_RECORDING);
        });
    }
    grpc::Status Seek(grpc::ServerContext*, const beebium::SeekRequest* request,
                      beebium::CassetteResponse* response) override {
        const double to = request->position_seconds();
        if (refuse_live("seek " + number(to), response)) {
            return grpc::Status::OK;
        }
        if (to < 0.0) {
            std::lock_guard lock(calls_mutex);
            calls.push_back("seek " + number(to));
            response->set_kind(beebium::CASSETTE_ERROR_KIND_INVALID_POSITION);
            response->set_error("A tape position cannot be negative.");
            return grpc::Status::OK;
        }
        return key("seek " + number(to), response, [this, to] {
            const double end = status_.tape().duration_seconds();
            status_.set_position_seconds(end > 0.0 ? std::min(to, end) : to);
            const auto transport = status_.transport();
            if (at_end() || (transport != beebium::TAPE_TRANSPORT_STOPPED &&
                             transport != beebium::TAPE_TRANSPORT_PLAYING)) {
                status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED);
            }
        });
    }

    // After the last second with any signal; at the end, with no room, the
    // deck stopped there.
    grpc::Status SeekToAppendPoint(grpc::ServerContext*, const beebium::SeekToAppendPointRequest*,
                                   beebium::SeekToAppendPointResponse* response) override {
        {
            std::lock_guard lock(calls_mutex);
            calls.push_back("append");
            if (const std::string refusal = append_refusal(); !refusal.empty()) {
                response->set_kind(!status_.tape_inserted()             ? beebium::CASSETTE_ERROR_KIND_DECK_EMPTY
                                   : status_.tape().format() == "LIVE" ? beebium::CASSETTE_ERROR_KIND_LIVE_SOURCE
                                                                       : beebium::CASSETTE_ERROR_KIND_NOT_READY);
                response->set_error(refusal);
                return grpc::Status::OK;
            }
            std::size_t end = signal_levels_.size();
            while (end > 0 && signal_levels_[end - 1] == '\0') {
                --end;
            }
            const double duration = status_.tape().duration_seconds();
            const bool full = static_cast<double>(end) >= duration;
            status_.set_position_seconds(full ? duration : static_cast<double>(end));
            const auto transport = status_.transport();
            if (full || (transport != beebium::TAPE_TRANSPORT_STOPPED &&
                         transport != beebium::TAPE_TRANSPORT_PLAYING)) {
                status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED);
            }
            response->set_success(true);
            response->set_position_seconds(status_.position_seconds());
            response->set_at_end(full);
        }
        publish();
        return grpc::Status::OK;
    }

    grpc::Status ListBlankTapes(grpc::ServerContext*, const beebium::ListBlankTapesRequest*,
                                beebium::ListBlankTapesResponse* response) override {
        for (int minutes : {15, 30}) {
            auto* tape = response->add_tapes();
            const std::string label = "C" + std::to_string(minutes);
            tape->set_label(label);
            tape->set_filename(label + ".uef");
            tape->set_kind("tape");
            tape->set_duration_seconds(minutes * 30.0);
        }
        return grpc::Status::OK;
    }

    grpc::Status CreateTape(grpc::ServerContext*, const beebium::CreateTapeRequest* request,
                            beebium::CreateTapeResponse* response) override {
        const std::string& label = request->label();
        if (label != "C15" && label != "C30") {
            response->set_kind(beebium::CREATE_TAPE_ERROR_KIND_UNKNOWN_LABEL);
            response->set_error("no blank tape is called " + label);
            return grpc::Status::OK;
        }
        std::string path = request->destination_path();
        const auto dot = path.find_last_of('.');
        const auto slash = path.find_last_of('/');
        if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
            path += ".uef";
        } else if (path.substr(dot) != ".uef") {
            response->set_kind(beebium::CREATE_TAPE_ERROR_KIND_WRONG_EXTENSION);
            response->set_error("a blank tape must end in .uef");
            return grpc::Status::OK;
        }
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (!file) {
            response->set_kind(beebium::CREATE_TAPE_ERROR_KIND_WRITE_FAILED);
            response->set_error("cannot write " + path);
            return grpc::Status::OK;
        }
        std::fclose(file);
        response->set_success(true);
        response->set_path(path);
        return grpc::Status::OK;
    }

    grpc::Status GetDeckStatus(grpc::ServerContext*, const beebium::GetDeckStatusRequest*,
                               beebium::DeckStatus* response) override {
        std::lock_guard lock(calls_mutex);
        *response = current();
        return grpc::Status::OK;
    }

    grpc::Status SubscribeDeckStatus(grpc::ServerContext* context,
                                     const beebium::SubscribeDeckStatusRequest* request,
                                     grpc::ServerWriter<beebium::DeckStatus>* writer) override {
        {
            std::lock_guard lock(calls_mutex);
            min_interval_ms = request->min_interval_ms();
        }
        ++subscriptions;
        std::uint64_t sent = 0;
        for (bool first = true;; first = false) {
            std::unique_lock lock(mutex_);
            if (!first) {
                changed_.wait_for(lock, 20ms, [&] { return version_ != sent; });
            }
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
            if (!first && version_ == sent) {
                continue;
            }
            sent = version_;
            lock.unlock();
            beebium::DeckStatus status;
            {
                std::lock_guard calls_lock(calls_mutex);
                status = current();
            }
            writer->Write(status);
        }
    }

private:
    static std::string number(double value) {
        char text[32];
        std::snprintf(text, sizeof text, "%g", value);
        return text;
    }
    static std::string name_of(const std::string& url) {
        std::string name = url.substr(url.find_last_of('/') + 1);
        for (std::size_t at; (at = name.find("%20")) != std::string::npos;) {
            name.replace(at, 3, " ");
        }
        return name;
    }
    void eject_locked() {
        status_.set_tape_inserted(false);
        status_.clear_library_id();
        status_.clear_library_title();
        status_.set_signal_map_ready(false);
        signal_levels_.clear();
        status_.clear_tape();
        status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED);
        status_.set_position_seconds(0.0);
        status_.set_live_ring_fill(0.0);
        status_.set_live_overruns(0);
        status_.set_live_underruns(0);
    }
    bool refuse_live(const std::string& name, beebium::CassetteResponse* response) {
        std::lock_guard lock(calls_mutex);
        if (!status_.tape_inserted() || status_.tape().format() != "LIVE") {
            return false;
        }
        calls.push_back(name);
        response->set_kind(beebium::CASSETTE_ERROR_KIND_LIVE_SOURCE);
        response->set_error("A live input plays as it comes, so it cannot be wound, sought or "
                            "recorded on.");
        return true;
    }
    bool at_end() const {
        const double end = status_.tape().duration_seconds();
        return end > 0.0 && status_.position_seconds() >= end;
    }
    // What SeekToAppendPoint would refuse with now, as the server says it.
    std::string append_refusal() const {
        if (!status_.tape_inserted()) {
            return "There is no tape in the cassette deck.";
        }
        if (status_.tape().format() == "LIVE") {
            return "A live input has no end to append to.";
        }
        if (!status_.signal_map_ready()) {
            return "The tape's signal map is not ready yet; try again in a moment.";
        }
        return {};
    }
    beebium::DeckStatus current() const {
        beebium::DeckStatus status = status_;
        status.set_append_refusal(append_refusal());
        status.set_has_cassette_interface(has_interface);
        status.set_ula_part("ferranti");
        return status;
    }
    bool refused(beebium::InsertTapeResponse* response) const {
        if (has_interface) {
            return false;
        }
        response->set_kind(beebium::CASSETTE_ERROR_KIND_NO_CASSETTE_INTERFACE);
        response->set_error("This machine has no cassette interface.");
        return true;
    }
    // As the server lends one: the tape's name is the title, its url the
    // bare id, and the status says borrowed.
    void borrow(const std::string& id, const std::string& title, const std::string& filename) {
        eject_locked();
        take(filename);
        status_.mutable_tape()->set_name(title);
        status_.mutable_tape()->set_url(id);
        status_.set_library_id(id);
        status_.set_library_title(title);
    }
    void take(const std::string& url) {
        const std::string name = name_of(url);
        const std::string suffix = name.size() > 4 ? name.substr(name.size() - 4) : std::string();
        const bool csw = suffix == ".csw";
        const bool wav = suffix == ".wav";
        const bool uef = !csw && !wav;
        status_.set_tape_inserted(true);
        beebium::TapeMetadata& tape = *status_.mutable_tape();
        tape.Clear();
        tape.set_name(name);
        tape.set_url(url);
        tape.set_format(csw ? "CSW" : wav ? "WAV" : "UEF");
        tape.set_title(uef ? "Side A" : "");
        tape.set_origin(csw ? "CSW tools" : "");
        tape.set_target_machine(uef ? "BBC Model B" : "");
        tape.set_duration_seconds(duration_seconds);
        // Recordable only where a recording can be kept, and else why.
        const bool kept = uef && !uef_read_only;
        tape.set_recordable(kept);
        if (!uef) {
            tape.set_record_refusal("The tape " + name + " is a " + tape.format() +
                                    " image, and Beebium records only on UEF tapes.");
        } else if (!kept) {
            tape.set_record_refusal("The tape " + name +
                                    " is in a folder Beebium cannot write, so a recording "
                                    "on it could not be kept.");
        }
        if (wav) {
            // A channel only for a stereo WAV (one with "stereo" in its
            // name here), as the server reports it; none for mono.
            tape.set_sample_rate(44100);
            if (name.find("stereo") != std::string::npos) {
                tape.set_channel("left");
            }
        }
        status_.set_transport(beebium::TAPE_TRANSPORT_STOPPED);
        status_.set_position_seconds(0.0);
    }
    template <typename Change>
    grpc::Status key(const std::string& name, beebium::CassetteResponse* response, Change change) {
        {
            std::lock_guard lock(calls_mutex);
            calls.push_back(name);
            if (!has_interface) {
                response->set_kind(beebium::CASSETTE_ERROR_KIND_NO_CASSETTE_INTERFACE);
                response->set_error("This machine has no cassette interface.");
                return grpc::Status::OK;
            }
            if (!status_.tape_inserted()) {
                response->set_kind(beebium::CASSETTE_ERROR_KIND_DECK_EMPTY);
                response->set_error("There is no tape in the cassette deck.");
                return grpc::Status::OK;
            }
            change();
            response->set_success(true);
        }
        publish();
        return grpc::Status::OK;
    }
    void publish() {
        {
            std::lock_guard lock(mutex_);
            ++version_;
        }
        changed_.notify_all();
    }

    beebium::DeckStatus status_;
    std::string signal_levels_;
    int signal_map_fetches_ = 0;
    grpc::ServerContext* live_context_ = nullptr;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::uint64_t version_ = 0;
};

// The server's LEDs: the two lock LEDs, then the drives', as it registers
// them, and a scripted stream of brightness updates.
class ScriptedIndicatorService final : public beebium::IndicatorService::Service {
public:
    std::atomic<int> subscriptions{0};
    std::atomic<std::uint32_t> min_interval_ms{0};

    void push(std::optional<std::vector<std::pair<std::string, std::uint32_t>>> values) {
        {
            std::lock_guard lock(mutex_);
            script_.push_back(std::move(values));
        }
        changed_.notify_all();
    }

    grpc::Status ListIndicators(grpc::ServerContext*, const beebium::ListIndicatorsRequest*,
                                beebium::ListIndicatorsResponse* response) override {
        const auto add = [response](const char* name, const char* label, const char* color,
                                    const char* shape, const char* related_key) {
            auto* info = response->add_indicators();
            info->set_name(name);
            auto& metadata = *info->mutable_metadata();
            metadata["label"] = label;
            metadata["color"] = color;
            metadata["shape"] = shape;
            if (related_key) {
                metadata["related_key"] = related_key;
            }
        };
        add("caps-lock-led", "CAPS LOCK", "625nm", "domed", "Caps Lock");
        add("shift-lock-led", "SHIFT LOCK", "625nm", "domed", "Shift Lock");
        add("drive-0-led", "DRIVE 0", "568nm", "rectangular", nullptr);
        add("drive-1-led", "DRIVE 1", "#00ff00", "rectangular", nullptr);
        return grpc::Status::OK;
    }

    grpc::Status Subscribe(grpc::ServerContext* context,
                           const beebium::SubscribeIndicatorsRequest* request,
                           grpc::ServerWriter<beebium::IndicatorUpdate>* writer) override {
        ++subscriptions;
        min_interval_ms = request->min_interval_ms();
        std::uint64_t sequence = 0;
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            auto next = std::move(script_.front());
            script_.pop_front();
            lock.unlock();
            if (!next) {
                return grpc::Status::OK;
            }
            beebium::IndicatorUpdate update;
            update.set_sequence(++sequence);
            for (const auto& [name, value] : *next) {
                (*update.mutable_values())[name] = value;
            }
            writer->Write(update);
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::optional<std::vector<std::pair<std::string, std::uint32_t>>>> script_;
};

// A machine that starts blocked, as a launched server does, until Run.
class BlockedDebuggerService final : public beebium::DebuggerControl::Service {
public:
    std::atomic<bool> running{false};
    std::atomic<int> runs{0};

    grpc::Status GetState(grpc::ServerContext*, const beebium::Empty*,
                          beebium::ExecutionState* state) override {
        state->set_is_running(running);
        return grpc::Status::OK;
    }
    grpc::Status Run(grpc::ServerContext*, const beebium::RunRequest*,
                     beebium::RunResponse* response) override {
        ++runs;
        running = true;
        response->set_success(true);
        return grpc::Status::OK;
    }
};

// The keyboard as the server keeps it: a key table, the machine's lock
// latches (a Caps Lock key-down toggles caps, as the MOS does), the
// type-ahead queue, and a scripted typing-status stream.
class KeyTableService final : public beebium::KeyboardService::Service {
public:
    std::atomic<bool> caps_lock_on{false};
    std::atomic<bool> shift_lock_on{false};
    std::atomic<int> lock_reads{0};
    std::atomic<int> caps_taps{0};
    std::mutex typing_mutex;
    std::vector<std::string> typed;  // TypeQuickly texts accepted
    // TypeQuickly refuses a text containing this, naming it (typing_mutex).
    std::string refuse;
    std::atomic<int> clears{0};
    std::atomic<int> typing_watchers{0};
    // TypeQuickly reports the text as typed already: nothing pending.
    std::atomic<bool> typed_at_once{false};
    std::mutex keys_mutex;
    std::vector<std::uint32_t> keys_down;  // KeyDown key numbers, in order (keys_mutex)
    // Every key and Break event, in order: "down 0x01", "up 0x01", "break
    // down", "break up" (keys_mutex).
    std::vector<std::string> key_log;

    void push_typing(std::optional<beebium::TypingStatus> status) {
        {
            std::lock_guard lock(script_mutex_);
            script_.push_back(std::move(status));
        }
        changed_.notify_all();
    }

    grpc::Status GetAllKeyMappings(grpc::ServerContext*, const beebium::GetAllKeyMappingsRequest*,
                                   beebium::AllKeyMappingsResponse* response) override {
        const auto add = [response](const char* character, std::uint32_t ik, const char* name) {
            auto* entry = response->add_mappings();
            entry->set_character(character);
            entry->set_ik_number(ik);
            entry->set_name(name);
        };
        add("a", 0x41, "a");
        add("f", 0x43, "f");
        add("h", 0x54, "h");
        add("k", 0x46, "k");
        add("v", 0x63, "v");
        add("/", 0x68, "/");
        add("", 0x40, "Caps Lock");
        add("", 0x50, "Shift Lock");
        add("", 0x69, "Copy");
        add("", 0x00, "Shift");
        add("", 0x01, "Ctrl");
        return grpc::Status::OK;
    }

    grpc::Status GetLockState(grpc::ServerContext*, const beebium::GetLockStateRequest*,
                              beebium::LockKeyState* state) override {
        ++lock_reads;
        state->set_caps_lock_on(caps_lock_on);
        state->set_shift_lock_on(shift_lock_on);
        return grpc::Status::OK;
    }

    grpc::Status KeyDown(grpc::ServerContext*, const beebium::KeyRequest* request,
                         beebium::KeyResponse*) override {
        {
            std::lock_guard lock(keys_mutex);
            keys_down.push_back(request->ik_number());
            key_log.push_back(key_entry("down", request->ik_number()));
        }
        if (request->ik_number() == 0x40) {
            ++caps_taps;
            caps_lock_on = !caps_lock_on;
        }
        return grpc::Status::OK;
    }

    grpc::Status KeyUp(grpc::ServerContext*, const beebium::KeyRequest* request,
                       beebium::KeyResponse*) override {
        std::lock_guard lock(keys_mutex);
        key_log.push_back(key_entry("up", request->ik_number()));
        return grpc::Status::OK;
    }

    grpc::Status BreakDown(grpc::ServerContext*, const beebium::BreakDownRequest*,
                           beebium::BreakDownResponse*) override {
        std::lock_guard lock(keys_mutex);
        key_log.emplace_back("break down");
        return grpc::Status::OK;
    }

    grpc::Status BreakUp(grpc::ServerContext*, const beebium::BreakUpRequest*,
                         beebium::BreakUpResponse*) override {
        std::lock_guard lock(keys_mutex);
        key_log.emplace_back("break up");
        return grpc::Status::OK;
    }

    static std::string key_entry(const char* action, std::uint32_t ik) {
        char text[16];
        std::snprintf(text, sizeof text, "%s 0x%02x", action, static_cast<unsigned>(ik));
        return text;
    }

    grpc::Status TypeQuickly(grpc::ServerContext*, const beebium::TypeQuicklyRequest* request,
                             beebium::TypeQuicklyResponse* response) override {
        std::lock_guard lock(typing_mutex);
        if (!refuse.empty() && request->text().find(refuse) != std::string::npos) {
            response->set_accepted(false);
            response->set_error("cannot type \"" + refuse + "\" on a BBC Micro keyboard");
            return grpc::Status::OK;
        }
        typed.push_back(request->text());
        response->set_accepted(true);
        response->set_pending_characters(
            typed_at_once ? 0u : static_cast<std::uint32_t>(request->text().size()));
        return grpc::Status::OK;
    }

    grpc::Status ClearTyping(grpc::ServerContext*, const beebium::ClearTypingRequest*,
                             beebium::ClearTypingResponse* response) override {
        ++clears;
        response->set_characters_cleared(7);
        return grpc::Status::OK;
    }

    grpc::Status WatchTypingStatus(grpc::ServerContext* context,
                                   const beebium::WatchTypingStatusRequest*,
                                   grpc::ServerWriter<beebium::TypingStatus>* writer) override {
        ++typing_watchers;
        for (;;) {
            std::unique_lock lock(script_mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            auto next = std::move(script_.front());
            script_.pop_front();
            lock.unlock();
            if (!next) {
                return grpc::Status::OK;
            }
            writer->Write(*next);
        }
    }

private:
    std::mutex script_mutex_;
    std::condition_variable changed_;
    std::deque<std::optional<beebium::TypingStatus>> script_;
};

// A typing status as the server would push it.
inline beebium::TypingStatus typing_status(bool guest_ready, std::uint32_t pending,
                                           std::uint32_t discarded = 0) {
    beebium::TypingStatus status;
    status.set_guest_ready(guest_ready);
    status.set_pending_characters(pending);
    status.set_idle(pending == 0);
    status.set_machine_running(true);
    status.set_discarded_by_reset(discarded);
    return status;
}

// SidewaysService: a status to report, protection switches that change it,
// and events to stream to whoever subscribes.
class ScriptedSidewaysService final : public beebium::SidewaysService::Service {
public:
    std::mutex status_mutex;
    beebium::GetSlotStatusResponse status;  // under status_mutex
    std::atomic<int> status_requests{0};
    std::atomic<int> watchers{0};
    std::atomic<bool> last_monitor_header_changes{false};
    // The last SetSlotProtection, and whether to refuse the next ones.
    std::string last_group_id;
    beebium::SidewaysProtectionKind last_kind = beebium::SIDEWAYS_PROTECTION_KIND_WRITE_PROTECT;
    bool last_engaged = false;
    std::string refusal;  // non-empty: refuse with this error
    // The OS ROM to report, under status_mutex; none refuses, as a server
    // never told one does.
    std::optional<beebium::GetOsRomResponse> os_rom;
    std::atomic<int> os_rom_requests{0};

    void push(const beebium::SidewaysEvent& event) {
        {
            std::lock_guard lock(mutex_);
            script_.push_back(event);
        }
        changed_.notify_all();
    }

    grpc::Status GetSlotStatus(grpc::ServerContext*, const beebium::GetSlotStatusRequest*,
                               beebium::GetSlotStatusResponse* response) override {
        std::lock_guard lock(status_mutex);
        ++status_requests;
        *response = status;
        return grpc::Status::OK;
    }

    grpc::Status GetOsRom(grpc::ServerContext*, const beebium::GetOsRomRequest*,
                          beebium::GetOsRomResponse* response) override {
        std::lock_guard lock(status_mutex);
        ++os_rom_requests;
        if (!os_rom) {
            return {grpc::StatusCode::FAILED_PRECONDITION, "This server was not told its OS ROM."};
        }
        *response = *os_rom;
        return grpc::Status::OK;
    }

    grpc::Status SetSlotProtection(grpc::ServerContext*,
                                   const beebium::SetSlotProtectionRequest* request,
                                   beebium::SetSlotProtectionResponse* response) override {
        std::lock_guard lock(status_mutex);
        last_group_id = request->group_id();
        last_kind = request->kind();
        last_engaged = request->engaged();
        if (!refusal.empty()) {
            response->set_success(false);
            response->set_error(refusal);
            return grpc::Status::OK;
        }
        for (auto& group : *status.mutable_protection_groups()) {
            if (group.id() == request->group_id()) {
                if (request->kind() == beebium::SIDEWAYS_PROTECTION_KIND_HIDE) {
                    group.set_hidden(request->engaged());
                } else {
                    group.set_write_protected(request->engaged());
                }
                response->set_success(true);
                response->set_engaged(request->engaged());
                return grpc::Status::OK;
            }
        }
        response->set_success(false);
        response->set_error("unknown protection group");
        return grpc::Status::OK;
    }

    grpc::Status SubscribeEvents(grpc::ServerContext* context,
                                 const beebium::SubscribeEventsRequest* request,
                                 grpc::ServerWriter<beebium::SidewaysEvent>* writer) override {
        last_monitor_header_changes = request->monitor_header_changes();
        ++watchers;
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                --watchers;
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            const beebium::SidewaysEvent next = script_.front();
            script_.pop_front();
            lock.unlock();
            writer->Write(next);
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<beebium::SidewaysEvent> script_;
};

// ExtensionUiService: a current view per extension, sent on subscription
// and again on each push; Dispatch accepted only at the current revision.
class ScriptedExtensionUiService final : public beebium::ExtensionUiService::Service {
public:
    // Set (or replace) an extension's view; subscribers receive it.
    void push(const beebium::View& view) {
        {
            std::lock_guard lock(mutex_);
            current_[view.extension_id()] = view;
            ++generation_[view.extension_id()];
            ending_.erase(view.extension_id());
        }
        changed_.notify_all();
    }
    // End every subscription to an extension with this status.
    void end(const std::string& extension_id, grpc::StatusCode code) {
        {
            std::lock_guard lock(mutex_);
            ending_[extension_id] = code;
            current_.erase(extension_id);
        }
        changed_.notify_all();
    }
    int subscribers(const std::string& extension_id) {
        std::lock_guard lock(mutex_);
        return subscribers_[extension_id];
    }
    std::vector<beebium::DispatchRequest> dispatched() {
        std::lock_guard lock(mutex_);
        return dispatched_;
    }

    grpc::Status SubscribeView(grpc::ServerContext* context,
                               const beebium::SubscribeViewRequest* request,
                               grpc::ServerWriter<beebium::View>* writer) override {
        const std::string id = request->extension_id();
        std::unique_lock lock(mutex_);
        if (!current_.count(id)) {
            return {grpc::StatusCode::NOT_FOUND, "no such extension"};
        }
        ++subscribers_[id];
        std::uint64_t sent = 0;
        for (;;) {
            if (ending_.count(id)) {
                --subscribers_[id];
                return {ending_[id], "ended by the fake"};
            }
            if (current_.count(id) && generation_[id] != sent) {
                sent = generation_[id];
                const beebium::View view = current_[id];
                lock.unlock();
                writer->Write(view);
                lock.lock();
                continue;
            }
            changed_.wait_for(lock, 20ms);
            if (context->IsCancelled()) {
                --subscribers_[id];
                return grpc::Status::CANCELLED;
            }
        }
    }

    grpc::Status Dispatch(grpc::ServerContext*, const beebium::DispatchRequest* request,
                          beebium::DispatchResponse* response) override {
        std::lock_guard lock(mutex_);
        dispatched_.push_back(*request);
        const auto found = current_.find(request->extension_id());
        if (found == current_.end()) {
            response->set_error("unknown extension");
        } else if (found->second.view_revision() != request->view_revision()) {
            response->set_error("stale view revision");
        } else {
            response->set_accepted(true);
        }
        return grpc::Status::OK;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::map<std::string, beebium::View> current_;
    std::map<std::string, std::uint64_t> generation_;
    std::map<std::string, grpc::StatusCode> ending_;
    std::map<std::string, int> subscribers_;
    std::vector<beebium::DispatchRequest> dispatched_;
};

// PeripheralExtensionService: the listing to answer with.
class ScriptedPeripheralService final : public beebium::PeripheralExtensionService::Service {
public:
    std::mutex mutex;
    beebium::ListExtensionsResponse listing;  // under mutex
    std::atomic<int> list_requests{0};
    std::atomic<bool> fail{false};

    grpc::Status ListExtensions(grpc::ServerContext*, const beebium::ListExtensionsRequest*,
                                beebium::ListExtensionsResponse* response) override {
        ++list_requests;
        if (fail) {
            return {grpc::StatusCode::INTERNAL, "the listing failed"};
        }
        std::lock_guard lock(mutex);
        *response = listing;
        return grpc::Status::OK;
    }
};

// SerialService: statuses to stream to whoever watches.
class ScriptedSerialService final : public beebium::SerialService::Service {
public:
    std::atomic<int> watchers{0};

    void push(const beebium::SerialStatus& status) {
        {
            std::lock_guard lock(mutex_);
            script_.push_back(status);
        }
        changed_.notify_all();
    }

    grpc::Status WatchSerialStatus(grpc::ServerContext* context,
                                   const beebium::WatchSerialStatusRequest*,
                                   grpc::ServerWriter<beebium::SerialStatus>* writer) override {
        ++watchers;
        for (;;) {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, 20ms, [this] { return !script_.empty(); });
            if (context->IsCancelled()) {
                --watchers;
                return grpc::Status::CANCELLED;
            }
            if (script_.empty()) {
                continue;
            }
            const beebium::SerialStatus next = script_.front();
            script_.pop_front();
            lock.unlock();
            writer->Write(next);
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<beebium::SerialStatus> script_;
};

// EconetService: a status to report and stream, a station switch that
// changes it within its bounds, and a way to end the stream.
class ScriptedEconetService final : public beebium::EconetService::Service {
public:
    std::atomic<int> watchers{0};
    std::atomic<int> set_station_requests{0};
    std::atomic<std::uint32_t> last_station{0};

    void set(const beebium::GetEconetStatusResponse& status) {
        {
            std::lock_guard lock(mutex_);
            status_ = status;
            ++generation_;
        }
        changed_.notify_all();
    }
    beebium::GetEconetStatusResponse status() {
        std::lock_guard lock(mutex_);
        return status_;
    }
    // End every watcher's stream with this code, as a lost stream would.
    void end_watches(grpc::StatusCode code) {
        {
            std::lock_guard lock(mutex_);
            ending_ = code;
        }
        changed_.notify_all();
    }

    grpc::Status GetEconetStatus(grpc::ServerContext*, const beebium::GetEconetStatusRequest*,
                                 beebium::GetEconetStatusResponse* response) override {
        std::lock_guard lock(mutex_);
        *response = status_;
        return grpc::Status::OK;
    }

    grpc::Status SetStationId(grpc::ServerContext*, const beebium::SetStationIdRequest* request,
                              beebium::SetStationIdResponse* response) override {
        ++set_station_requests;
        last_station = request->station_id();
        {
            std::lock_guard lock(mutex_);
            if (request->station_id() < status_.station_min() ||
                request->station_id() > status_.station_max()) {
                response->set_error("station out of range");
                return grpc::Status::OK;
            }
            status_.set_station_id(request->station_id());
            ++generation_;
        }
        changed_.notify_all();
        response->set_success(true);
        return grpc::Status::OK;
    }

    grpc::Status WatchEconetStatus(grpc::ServerContext* context,
                                   const beebium::WatchEconetStatusRequest*,
                                   grpc::ServerWriter<beebium::GetEconetStatusResponse>* writer)
        override {
        ++watchers;
        std::uint64_t sent = 0;
        std::unique_lock lock(mutex_);
        for (;;) {
            if (ending_) {
                --watchers;
                return {*ending_, "ended by the fake"};
            }
            if (generation_ != sent) {
                sent = generation_;
                const auto status = status_;
                lock.unlock();
                writer->Write(status);
                lock.lock();
                continue;
            }
            changed_.wait_for(lock, 20ms);
            if (context->IsCancelled()) {
                --watchers;
                return grpc::Status::CANCELLED;
            }
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    beebium::GetEconetStatusResponse status_;
    std::uint64_t generation_ = 1;
    std::optional<grpc::StatusCode> ending_;
};

// EconetTransportService: the transports to list.
class ScriptedTransportService final : public beebium::EconetTransportService::Service {
public:
    std::mutex mutex;
    beebium::ListTransportsResponse transports;  // under mutex
    std::atomic<bool> fail{false};
    std::atomic<int> active_requests{0};

    grpc::Status ListTransports(grpc::ServerContext*, const beebium::ListTransportsRequest*,
                                beebium::ListTransportsResponse* response) override {
        if (fail) {
            return {grpc::StatusCode::INTERNAL, "no transports"};
        }
        std::lock_guard lock(mutex);
        *response = transports;
        return grpc::Status::OK;
    }
    grpc::Status GetActiveTransport(grpc::ServerContext*, const beebium::GetActiveTransportRequest*,
                                    beebium::GetActiveTransportResponse*) override {
        ++active_requests;
        return grpc::Status::OK;
    }
};

struct FakeServer {
    ScriptedSystemService system;
    ScriptedEconetService econet;
    ScriptedTransportService transports;
    ScriptedPeripheralService peripherals;
    ScriptedSerialService serial;
    ScriptedExtensionUiService extension_ui;
    ScriptedSidewaysService sideways;
    QuietVideoService video;
    KeyTableService keyboard;
    BlockedDebuggerService debugger;
    ScriptedAudioService audio;
    ScriptedDiscService disc;
    ScriptedLibraryService library;
    ScriptedCassetteService cassette;
    ScriptedIndicatorService indicators;
    ScriptedPointerService pointers;
    int port = 0;
    std::unique_ptr<grpc::Server> server;

    FakeServer() {
        grpc::ServerBuilder builder;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
        builder.RegisterService(&system);
        builder.RegisterService(&video);
        builder.RegisterService(&keyboard);
        builder.RegisterService(&debugger);
        builder.RegisterService(&audio);
        builder.RegisterService(&disc);
        builder.RegisterService(&library);
        builder.RegisterService(&cassette);
        builder.RegisterService(&indicators);
        builder.RegisterService(&pointers);
        builder.RegisterService(&sideways);
        builder.RegisterService(&extension_ui);
        builder.RegisterService(&peripherals);
        builder.RegisterService(&serial);
        builder.RegisterService(&econet);
        builder.RegisterService(&transports);
        server = builder.BuildAndStart();
    }
    ~FakeServer() { server->Shutdown(std::chrono::system_clock::now() + 1s); }
    QString endpoint() const { return QStringLiteral("127.0.0.1:%1").arg(port); }
};

inline beebium::ServerStatusEvent event(beebium::ServerStatusType type,
                                        bool guest_ready = false) {
    beebium::ServerStatusEvent e;
    e.set_status(type);
    e.set_guest_ready(guest_ready);
    return e;
}

}  // namespace beebium::linux_client::testing

#endif  // BEEBIUM_LINUX_TESTS_FAKE_BEEBIUM_SERVER_HPP
