// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_SERVICE_SYSTEM_SERVICE_HPP
#define BEEBIUM_SERVICE_SYSTEM_SERVICE_HPP

#include "system.grpc.pb.h"
#include "beebium/PacingClock.hpp"
#include "beebium/PlatformUtils.hpp"
#include "beebium/ThreadName.hpp"
#include "beebium/NamePlaceholderRegistry.hpp"
#include "beebium/NameTemplate.hpp"
#include "beebium/service/ConnectionTracker.hpp"
#include "beebium/host_identity/HostFingerprint.hpp"
#include "beebium/service/MachineStore.hpp"
#include "beebium/service/ProtocolFingerprint.hpp"
#include "beebium/service/ShutdownPolicy.hpp"
#include "beebium/service/ShutdownCoordinator.hpp"
#include <beebium/discovery/Advertiser.hpp>
#include "beebium/econet/EconetConcepts.hpp"
#include "beebium/econet/AunBackend.hpp"
#include <grpcpp/grpcpp.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <map>
#include <string>
#include <thread>

namespace beebium::service {

/// Launch provenance information
/// Identifies who/what launched the emulator core and when
struct Provenance {
    std::string type;
    std::string instance_uuid;
    std::string version;
    std::chrono::system_clock::time_point timestamp;
};

/// Machine identity information
/// Stable UUID, plain name and live description for identification and labeling
struct MachineIdentity {
    std::string uuid;       // RFC 4122 v4 UUID, stable for machine lifetime
    // The machine's name: plain text, never a template (see system.proto's
    // MachineIdentity.name). A saved machine's is its document's name.
    std::string name;
    std::string model_type; // e.g., "ModelB" (immutable)
    std::string model_name; // e.g., "BBC Model B" (immutable)
    // The description as the user edits it, with {key} placeholders; empty
    // for none. Mutable.
    std::string description_template;
    // description_template rendered against its placeholders' current values
    // (#153).
    std::string description;
};

/// The TXT keys a machine's service advertisement always carries: its uuid,
/// its role, its model as a type (`model`, e.g. "ModelB") and by name
/// (`model_name`, e.g. "BBC Model B", for a browser to show), and how it was
/// launched; and the server's own `version`, when it knows it, so that a list
/// of machines can name one of another version without connecting to it (#390).
/// The Econet keys are added only while Econet is enabled.
inline std::map<std::string, std::string> machine_txt_records(const MachineIdentity& identity,
                                                              const Provenance& provenance,
                                                              const std::string& server_version) {
    std::map<std::string, std::string> records{
        {"uuid", identity.uuid},
        {"role", "host"},
        {"model", identity.model_type},
        {"model_name", identity.model_name},
        {"provenance", provenance.type},
    };
    if (!server_version.empty()) records["version"] = server_version;
    return records;
}

/// How often the description is re-rendered, so it follows placeholder
/// values that change under a fixed template (#153). A placeholder value
/// needs no push; polling at this rate is cheap.
inline constexpr std::chrono::seconds kDescriptionRefreshInterval{1};

namespace detail {

// Copy what a rendering could not substitute into its protobuf report.
inline void populate_report(const NameRendering& rendering, DescriptionTemplateReport* out) {
    for (const auto& key : rendering.unknown_keys) out->add_unknown_keys(key);
    for (const auto& key : rendering.inapplicable_keys) out->add_inapplicable_keys(key);
    for (const auto& fragment : rendering.malformed) out->add_malformed(fragment);
}

}  // namespace detail

/// gRPC service implementation for SystemService
/// Provides machine configuration and identity information
template<typename MachineType>
class SystemServiceImpl final : public SystemService::Service {
public:
    /// Callback invoked when shutdown should proceed (after coordination).
    using ShutdownCallback = std::function<void()>;

    SystemServiceImpl(MachineType& machine, Provenance provenance, MachineIdentity identity,
                      ConnectionTracker* connection_tracker,
                      discovery::Advertiser* advertiser = nullptr,
                      uint16_t server_port = 0,
                      uint32_t clock_speed_hz = 0,
                      ShutdownPolicyConfig policy_config = {},
                      ShutdownCoordinator* shutdown_coordinator = nullptr,
                      ShutdownCallback shutdown_callback = nullptr);
    ~SystemServiceImpl() override { stop_description_refresh(); }

    // Non-copyable
    SystemServiceImpl(const SystemServiceImpl&) = delete;
    SystemServiceImpl& operator=(const SystemServiceImpl&) = delete;

    /// Seed the configured speed multiplier (from the --speed CLI flag)
    /// before the pacing clock exists. The clock is created and wired only
    /// once the emulation loop starts, but clients may query or set the speed
    /// as soon as the gRPC server is listening; this keeps the configured
    /// value available throughout, independent of the clock's lifetime.
    void set_initial_speed_multiplier(double multiplier) {
        configured_speed_multiplier_.store(multiplier, std::memory_order_relaxed);
    }

    /// What ReleaseFromLauncher does once authorised (the server's platform
    /// release): returns whether a --exit-with-parent watch was released.
    /// Set before the server accepts connections.
    void set_release_from_launcher(std::function<bool()> release) {
        release_from_launcher_ = std::move(release);
    }

    /// Set the pacing clock for stats monitoring. Call after construction.
    /// Adopts the configured multiplier so any speed set before the clock
    /// existed (e.g. during the brief startup window) takes effect.
    void set_pacing_clock(PacingClock* clock) {
        pacing_clock_ = clock;
        if (clock) {
            clock->set_speed_multiplier(
                configured_speed_multiplier_.load(std::memory_order_relaxed));
        }
    }

    grpc::Status GetSystemInfo(
        grpc::ServerContext* context,
        const GetSystemInfoRequest* request,
        SystemInfo* response) override;

    grpc::Status SetMachineName(
        grpc::ServerContext* context,
        const SetMachineNameRequest* request,
        SetMachineNameResponse* response) override;

    grpc::Status SetMachineDescription(
        grpc::ServerContext* context,
        const SetMachineDescriptionRequest* request,
        SetMachineDescriptionResponse* response) override;

    grpc::Status ListDescriptionPlaceholders(
        grpc::ServerContext* context,
        const ListDescriptionPlaceholdersRequest* request,
        ListDescriptionPlaceholdersResponse* response) override;

    grpc::Status PreviewMachineDescription(
        grpc::ServerContext* context,
        const PreviewMachineDescriptionRequest* request,
        PreviewMachineDescriptionResponse* response) override;

    grpc::Status WatchServerStatus(
        grpc::ServerContext* context,
        const WatchServerStatusRequest* request,
        grpc::ServerWriter<ServerStatusEvent>* writer) override;

    grpc::Status RequestShutdown(
        grpc::ServerContext* context,
        const ShutdownRequest* request,
        ShutdownResponse* response) override;

    grpc::Status ReleaseFromLauncher(
        grpc::ServerContext* context,
        const ReleaseFromLauncherRequest* request,
        ReleaseFromLauncherResponse* response) override;

    grpc::Status GetAdvertisementState(
        grpc::ServerContext* context,
        const GetAdvertisementStateRequest* request,
        GetAdvertisementStateResponse* response) override;

    grpc::Status SetAdvertisement(
        grpc::ServerContext* context,
        const SetAdvertisementRequest* request,
        SetAdvertisementResponse* response) override;

    grpc::Status GetPacingStats(
        grpc::ServerContext* context,
        const GetPacingStatsRequest* request,
        beebium::PacingStats* response) override;

    grpc::Status WatchPacingStats(
        grpc::ServerContext* context,
        const WatchPacingStatsRequest* request,
        grpc::ServerWriter<beebium::PacingStats>* writer) override;

    grpc::Status SetSpeedMultiplier(
        grpc::ServerContext* context,
        const SetSpeedMultiplierRequest* request,
        SetSpeedMultiplierResponse* response) override;

    grpc::Status SaveMachine(
        grpc::ServerContext* context,
        const SaveMachineRequest* request,
        SaveMachineResponse* response) override;

    grpc::Status MoveMachine(
        grpc::ServerContext* context,
        const MoveMachineRequest* request,
        MoveMachineResponse* response) override;

    grpc::Status ResetBattery(
        grpc::ServerContext* context,
        const ResetBatteryRequest* request,
        ResetBatteryResponse* response) override;

    /// Where the machine is kept on disk, or nullptr for nowhere (SaveMachine
    /// and ResetBattery then fail). Call before the server accepts
    /// connections; the store must outlive the service.
    void set_machine_store(MachineStore* store) { machine_store_ = store; }

    /// The server's own version and build identity, for SystemInfo and, the
    /// version, the service advertisement.
    /// Set before the server starts.
    void set_version(std::string server_version, std::string build_id) {
        server_version_ = std::move(server_version);
        build_id_ = std::move(build_id);
    }

    /// Notify all watchers that shutdown is imminent.
    /// Called from signal handler or shutdown path.
    /// Thread-safe: can be called from any thread.
    void notify_shutdown(uint32_t grace_ms = 5000);

    /// Notify watchers that the emulated machine was reset. Wired to the
    /// Machine's reset callback by the server bootstrap, so it fires for any
    /// reset cause (Break, Ctrl-Break, Reset RPC, power-on). `hard` selects the
    /// reported ResetKind. Safe to call from the emulation thread (it only bumps
    /// an atomic generation and notifies the watchers' condition variable).
    void notify_machine_reset(bool hard);

    /// The guest has asked for typed input since its last reset; emits
    /// GUEST_READY to every watcher. Safe on the emulation thread.
    void notify_guest_ready();

    /// Set the server port after it's determined.
    /// Must be called before advertisement can work correctly.
    void set_server_port(uint16_t port);

    /// The placeholders description templates are rendered against (#153),
    /// or nullptr for none. Renders the current template at once. Call before
    /// the server accepts connections; the registry must outlive the service.
    void set_description_placeholders(const NamePlaceholderRegistry* registry);

    /// Start re-rendering the description every kDescriptionRefreshInterval
    /// on a thread of its own (never the emulation thread). A changed
    /// rendering is sent to watchers as an identity change.
    void start_description_refresh();

    /// Stop the refresh thread and wait for it. Idempotent; the destructor
    /// calls it.
    void stop_description_refresh();

    /// Start the _beebium._tcp announcement under the current name.
    void start_advertisement();

private:
    /// Render a description template.
    NameRendering render_description(std::string_view description_template) const;

    /// Re-render the current description template; on a change, notify
    /// watchers.
    void refresh_description();

    /// Re-announce under the current name, if advertising.
    /// Caller holds advertisement_mutex_.
    void republish_advertisement_locked();

    /// Notify watchers that identity has changed.
    void notify_identity_changed();

    /// The status for a store's outcome: OK when it succeeded.
    static grpc::Status status_of(const MachineStore::SaveOutcome& outcome);

    /// Takes on the identity the store gives the machine after a save, a move
    /// or a rename: the uuid, and the document's name once there is a
    /// document. Fills `identity`, and tells watchers and the network of a
    /// change.
    void adopt_stored_identity(const MachineStore::SaveOutcome& outcome,
                               ::beebium::MachineIdentity* identity);

    /// Populate a protobuf MachineIdentity message from the current identity.
    /// Caller must hold identity_mutex_ (unless called from construction).
    void populate_identity_proto(beebium::MachineIdentity* proto) const;

    /// Extract instance UUID from gRPC metadata.
    static std::string extract_instance_uuid(grpc::ServerContext* context);

    /// Execute shutdown sequence in background thread.
    void execute_shutdown(ShutdownMode mode, uint32_t grace_ms);

    /// Write `event`, stamped with what is true on every event.
    bool write_event(grpc::ServerWriter<ServerStatusEvent>* writer, ServerStatusEvent& event) {
        event.set_template_media_written(machine_store_ &&
                                         machine_store_->template_media_written());
        event.set_guest_ready(
            machine_.state().memory.system_via_peripheral.type_ahead().guest_ready());
        return writer->Write(event);
    }

    MachineStore* machine_store_ = nullptr;
    std::string server_version_;
    std::string build_id_;

    MachineType& machine_;
    Provenance provenance_;
    MachineIdentity identity_;
    ConnectionTracker* connection_tracker_;
    discovery::Advertiser* advertiser_;

    discovery::ServiceInfo build_service_info();
    ShutdownPolicyEvaluator policy_evaluator_;
    ShutdownCoordinator* shutdown_coordinator_;
    ShutdownCallback shutdown_callback_;
    std::function<bool()> release_from_launcher_;
    uint16_t server_port_;
    uint32_t clock_speed_hz_;
    PacingClock* pacing_clock_ = nullptr;
    // The requested speed multiplier. Owned by the service so it survives the
    // pacing clock's lifetime (the clock is a stack local in the emulation
    // loop, created after the gRPC server starts listening).
    std::atomic<double> configured_speed_multiplier_{1.0};

    // Synchronization for identity changes and shutdown notification
    mutable std::mutex watchers_mutex_;
    std::condition_variable watchers_cv_;
    std::atomic<bool> shutdown_signaled_{false};
    std::atomic<uint32_t> shutdown_grace_ms_{5000};
    // Machine-reset signal: a monotonic generation bumped on each reset, plus
    // the last reset's kind. Each watcher tracks the generation it last emitted,
    // so every watcher sees every reset (coalescing bursts to the latest).
    std::atomic<uint64_t> reset_generation_{0};
    std::atomic<bool> last_reset_hard_{false};
    std::atomic<uint64_t> guest_ready_generation_{0};
    // Likewise for a change of the machine's name, uuid or description.
    std::atomic<uint64_t> identity_generation_{0};

    // Description templates (#153).
    const NamePlaceholderRegistry* description_placeholders_ = nullptr;
    std::thread description_refresh_thread_;
    std::mutex description_refresh_mutex_;
    std::condition_variable description_refresh_cv_;
    bool description_refresh_stop_ = false;

    // Serialises every start, stop and re-publication of the advertisement
    // (the RPCs, a rename and a Save run on different threads).
    std::mutex advertisement_mutex_;
};

//////////////////////////////////////////////////////////////////////////////
// SystemServiceImpl template implementation
//////////////////////////////////////////////////////////////////////////////

template<typename MachineType>
SystemServiceImpl<MachineType>::SystemServiceImpl(
    MachineType& machine, Provenance provenance, MachineIdentity identity,
    ConnectionTracker* connection_tracker,
    discovery::Advertiser* advertiser,
    uint16_t server_port,
    uint32_t clock_speed_hz,
    ShutdownPolicyConfig policy_config,
    ShutdownCoordinator* shutdown_coordinator,
    ShutdownCallback shutdown_callback)
    : machine_(machine)
    , provenance_(provenance)
    , identity_(std::move(identity))
    , connection_tracker_(connection_tracker)
    , advertiser_(advertiser)
    , policy_evaluator_(provenance.instance_uuid, policy_config)
    , shutdown_coordinator_(shutdown_coordinator)
    , shutdown_callback_(std::move(shutdown_callback))
    , server_port_(server_port)
    , clock_speed_hz_(clock_speed_hz) {}

template<typename MachineType>
void SystemServiceImpl<MachineType>::populate_identity_proto(
    beebium::MachineIdentity* proto) const {
    proto->set_uuid(identity_.uuid);
    proto->set_name(identity_.name);
    proto->set_model_type(identity_.model_type);
    proto->set_model_name(identity_.model_name);
    proto->set_description_template(identity_.description_template);
    proto->set_description(identity_.description);
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::GetSystemInfo(
    grpc::ServerContext* /*context*/,
    const GetSystemInfoRequest* /*request*/,
    SystemInfo* response) {

    // Set provenance information
    auto* prov = response->mutable_provenance();
    prov->set_type(provenance_.type);
    prov->set_instance_uuid(provenance_.instance_uuid);
    prov->set_version(provenance_.version);
    // Convert time_point to Unix timestamp (seconds since epoch)
    auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
        provenance_.timestamp.time_since_epoch()).count();
    prov->set_timestamp(seconds);

    // Set identity information (thread-safe access to mutable name)
    auto* id = response->mutable_identity();
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        populate_identity_proto(id);
    }

    // Set connection information
    auto* conn = response->mutable_connections();
    conn->set_client_count(connection_tracker_ ? connection_tracker_->client_count() : 0);

    // Set clock frequency
    response->set_clock_speed_hz(clock_speed_hz_);

    // Report the wire-protocol fingerprint the server was built against, so a
    // connecting client can refuse to proceed on a contract mismatch, and the
    // path of this executable so the client can say which binary that was.
    response->set_protocol_fingerprint(std::string(PROTOCOL_FINGERPRINT));
    response->set_host_fingerprint(beebium::host_identity::host_fingerprint());
    response->set_server_version(server_version_);
    response->set_build_id(build_id_);

    if (auto exe_path = beebium::platform::invoked_executable_path()) {
        response->set_executable_path(exe_path->string());
    }

    if (machine_store_) {
        response->set_machine_dirpath(machine_store_->machine_dirpath());
        response->set_machine_saved(machine_store_->machine_saved());
    }

    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::SaveMachine(
    grpc::ServerContext* /*context*/,
    const SaveMachineRequest* request,
    SaveMachineResponse* response) {
    if (!machine_store_) {
        return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION,
                            "this server keeps its machine nowhere");
    }
    std::string uuid;
    std::string description_template;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        uuid = identity_.uuid;
        description_template = identity_.description_template;
    }
    const auto outcome =
        machine_store_->save(request->destination_dirpath(), request->replace_existing(), uuid,
                             description_template);
    if (auto status = status_of(outcome); !status.ok()) return status;
    // A Save As makes another machine, with an identity of its own; and a
    // first save or a Save As gives the machine a document, whose name it is
    // known by from now on.
    adopt_stored_identity(outcome, response->mutable_identity());
    response->set_machine_dirpath(outcome.machine_dirpath);
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::MoveMachine(
    grpc::ServerContext* /*context*/,
    const MoveMachineRequest* request,
    MoveMachineResponse* response) {
    if (!machine_store_) {
        return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION,
                            "this server keeps its machine nowhere");
    }
    const auto outcome = machine_store_->move(request->destination_dirpath());
    if (auto status = status_of(outcome); !status.ok()) return status;
    adopt_stored_identity(outcome, response->mutable_identity());
    response->set_machine_dirpath(outcome.machine_dirpath);
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::status_of(const MachineStore::SaveOutcome& outcome) {
    using Error = MachineStore::SaveOutcome::Error;
    switch (outcome.error) {
        case Error::None:
            return grpc::Status::OK;
        case Error::InvalidArgument:
            return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, outcome.message);
        case Error::NotFound:
            return grpc::Status(grpc::StatusCode::NOT_FOUND, outcome.message);
        case Error::AlreadyExists:
            return grpc::Status(grpc::StatusCode::ALREADY_EXISTS, outcome.message);
        case Error::FailedPrecondition:
            return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION, outcome.message);
        case Error::Internal:
            break;
    }
    return grpc::Status(grpc::StatusCode::INTERNAL, outcome.message);
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::adopt_stored_identity(
    const MachineStore::SaveOutcome& outcome, ::beebium::MachineIdentity* identity) {
    const auto name = machine_store_->document_name();
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        if (identity_.uuid != outcome.machine_uuid) {
            identity_.uuid = outcome.machine_uuid;
            changed = true;
        }
        if (!name.empty() && identity_.name != name) {
            identity_.name = name;
            changed = true;
        }
        populate_identity_proto(identity);
    }
    if (!changed) return;
    // The name on the network is the name in the title bar of anyone looking
    // at this machine, so it has to follow the change rather than wait for a
    // restart.
    {
        std::lock_guard<std::mutex> lock(advertisement_mutex_);
        republish_advertisement_locked();
    }
    notify_identity_changed();
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::ResetBattery(
    grpc::ServerContext* /*context*/,
    const ResetBatteryRequest* /*request*/,
    ResetBatteryResponse* response) {
    if (!machine_store_) {
        return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION,
                            "this server keeps its machine nowhere");
    }
    for (const auto& unit : machine_store_->reset_battery()) {
        response->add_reset_units(unit);
    }
    return grpc::Status::OK;
}

// The service advertisement as it should stand right now.
template<typename MachineType>
discovery::ServiceInfo SystemServiceImpl<MachineType>::build_service_info() {
    discovery::ServiceInfo info;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        info.instance_name = identity_.name;
    }
    info.port = server_port_;
    info.txt_records = machine_txt_records(identity_, provenance_, server_version_);

    using Memory = typename MachineType::Memory;
    if constexpr (HasEconetSocket<Memory>) {
        auto& econet = machine_.state().memory.econet_socket;
        if (econet.enabled()) {
            info.txt_records["econet_station"] = std::to_string(econet.station_id());
            // Take a co-owning handle so a concurrent DisableEconet cannot free
            // the backend under this dynamic_cast/read.
            auto backend = econet.backend_shared();
            if (auto* aun = dynamic_cast<AunBackend*>(backend.get())) {
                info.txt_records["econet_net"] = std::to_string(aun->local_net());
                info.txt_records["econet_aun_port"] = std::to_string(aun->local_port());
            }
        }
    }
    return info;
}

// Re-announce this machine under the name it now has.
//
// A machine's name is its mDNS service instance name, and an instance cannot
// be renamed in place: start() withdraws the old registration and makes a new
// one in its place. Peers therefore see the machine disappear and reappear,
// which is the honest description of what happened to its name.
//
// Only when already advertising. Renaming a machine whose advertisement the
// user turned off must not turn it back on.
template<typename MachineType>
void SystemServiceImpl<MachineType>::republish_advertisement_locked() {
    if (!advertiser_ || !advertiser_->state().advertising) {
        return;
    }
    advertiser_->start(build_service_info());
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::start_advertisement() {
    if (!advertiser_) {
        return;
    }
    std::lock_guard<std::mutex> lock(advertisement_mutex_);
    advertiser_->start(build_service_info());
}

template<typename MachineType>
NameRendering SystemServiceImpl<MachineType>::render_description(
    std::string_view description_template) const {
    return description_placeholders_
        ? description_placeholders_->render(description_template)
        : render_name_template(description_template,
              [](std::string_view) -> std::optional<NamePlaceholderValue> {
                  return std::nullopt;
              });
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::set_description_placeholders(
    const NamePlaceholderRegistry* registry) {
    description_placeholders_ = registry;
    std::string description_template;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        description_template = identity_.description_template;
    }
    const auto rendering = render_description(description_template);
    std::lock_guard<std::mutex> lock(watchers_mutex_);
    identity_.description = rendering.text;
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::refresh_description() {
    std::string description_template;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        description_template = identity_.description_template;
    }
    // Rendered outside the lock: a provider may take locks of its own.
    const auto rendering = render_description(description_template);
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        // A SetMachineDescription while rendering has already rendered its
        // own template; this rendering is of the old one.
        if (identity_.description_template == description_template &&
            identity_.description != rendering.text) {
            identity_.description = rendering.text;
            changed = true;
        }
    }
    if (changed) {
        notify_identity_changed();
    }
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::start_description_refresh() {
    std::lock_guard<std::mutex> lock(description_refresh_mutex_);
    if (description_refresh_thread_.joinable()) {
        return;
    }
    description_refresh_stop_ = false;
    description_refresh_thread_ = std::thread([this] {
        set_current_thread_name("desc-refresh");
        std::unique_lock<std::mutex> lock(description_refresh_mutex_);
        while (!description_refresh_cv_.wait_for(lock, kDescriptionRefreshInterval,
                                                 [this] { return description_refresh_stop_; })) {
            lock.unlock();
            refresh_description();
            lock.lock();
        }
    });
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::stop_description_refresh() {
    {
        std::lock_guard<std::mutex> lock(description_refresh_mutex_);
        description_refresh_stop_ = true;
    }
    description_refresh_cv_.notify_all();
    if (description_refresh_thread_.joinable()) {
        description_refresh_thread_.join();
    }
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::SetMachineName(
    grpc::ServerContext* /*context*/,
    const SetMachineNameRequest* request,
    SetMachineNameResponse* response) {

    const std::string& name = request->name();
    if (name.empty()) {
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "Name cannot be empty");
    }
    // A saved machine's name is its document's, so renaming it renames the
    // document, its directory moving with it.
    if (machine_store_ && machine_store_->machine_saved()) {
        const auto outcome = machine_store_->rename(name);
        if (auto status = status_of(outcome); !status.ok()) return status;
        adopt_stored_identity(outcome, response->mutable_identity());
        return grpc::Status::OK;
    }
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        changed = identity_.name != name;
        identity_.name = name;
        populate_identity_proto(response->mutable_identity());
    }
    if (!changed) return grpc::Status::OK;

    // The name on the network is the name in the title bar of anyone looking
    // at this machine, so it has to follow the rename rather than wait for a
    // restart.
    {
        std::lock_guard<std::mutex> lock(advertisement_mutex_);
        republish_advertisement_locked();
    }
    notify_identity_changed();
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::SetMachineDescription(
    grpc::ServerContext* /*context*/,
    const SetMachineDescriptionRequest* request,
    SetMachineDescriptionResponse* response) {
    const std::string& description_template = request->description_template();
    const auto rendering = render_description(description_template);
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        identity_.description_template = description_template;
        identity_.description = rendering.text;
        populate_identity_proto(response->mutable_identity());
    }
    detail::populate_report(rendering, response->mutable_report());
    if (machine_store_) machine_store_->described(description_template);
    notify_identity_changed();
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::ListDescriptionPlaceholders(
    grpc::ServerContext* /*context*/,
    const ListDescriptionPlaceholdersRequest* /*request*/,
    ListDescriptionPlaceholdersResponse* response) {
    if (!description_placeholders_) {
        return grpc::Status::OK;
    }
    for (const auto& placeholder : description_placeholders_->snapshot()) {
        auto* out = response->add_placeholders();
        out->set_key(placeholder.key);
        out->set_label(placeholder.label);
        out->set_description(placeholder.description);
        out->set_group(placeholder.group);
        out->set_insertion(placeholder.insertion);
        out->set_value(placeholder.value);
        out->set_applicable(placeholder.applicable);
    }
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::PreviewMachineDescription(
    grpc::ServerContext* /*context*/,
    const PreviewMachineDescriptionRequest* request,
    PreviewMachineDescriptionResponse* response) {
    const auto rendering = render_description(request->description_template());
    response->set_description(rendering.text);
    detail::populate_report(rendering, response->mutable_report());
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::WatchServerStatus(
    grpc::ServerContext* context,
    const WatchServerStatusRequest* /*request*/,
    grpc::ServerWriter<ServerStatusEvent>* writer) {

    // Track this connection (RAII guard decrements on any exit path)
    std::unique_ptr<ConnectionGuard> guard;
    if (connection_tracker_) {
        guard = std::make_unique<ConnectionGuard>(*connection_tracker_);
    }

    // Track the generations this watcher has already emitted, so a reset that
    // happened before this subscription is not replayed (the client resyncs on
    // the READY event below), and every later one is delivered. The same goes
    // for the guest becoming ready and for a change of identity. Read before
    // READY is made and sent: what happens while it is being sent comes after
    // what it says, and must follow it.
    uint64_t last_reset_gen = reset_generation_.load(std::memory_order_acquire);
    uint64_t last_ready_gen = guest_ready_generation_.load(std::memory_order_acquire);
    uint64_t last_identity_gen = identity_generation_.load(std::memory_order_acquire);

    // Send READY event immediately upon subscription. It carries the identity,
    // so a client that read it before subscribing has any change since.
    ServerStatusEvent ready_event;
    ready_event.set_status(SERVER_STATUS_READY);
    ready_event.set_message("Server ready");
    {
        std::lock_guard<std::mutex> lock(watchers_mutex_);
        populate_identity_proto(ready_event.mutable_identity());
    }
    if (!write_event(writer, ready_event)) {
        // Client disconnected before we could send READY
        return grpc::Status::OK;
    }

    // Emit a liveness heartbeat on an otherwise-idle stream at a brisk cadence,
    // so a client can detect a silently-unreachable server by their absence
    // within a couple of seconds (its timeout is a few of these intervals).
    const auto heartbeat_interval = std::chrono::milliseconds(500);
    auto last_heartbeat = std::chrono::steady_clock::now();

    // Wait for events in a loop
    // Use wait_for with timeout to periodically check for client cancellation,
    // since context->IsCancelled() doesn't notify the condition variable.
    while (!context->IsCancelled()) {
        std::unique_lock<std::mutex> lock(watchers_mutex_);
        watchers_cv_.wait_for(lock, std::chrono::milliseconds(100),
                              [this, context, last_reset_gen, last_ready_gen, last_identity_gen] {
            return shutdown_signaled_.load() ||
                   identity_generation_.load(std::memory_order_acquire) != last_identity_gen ||
                   reset_generation_.load(std::memory_order_acquire) != last_reset_gen ||
                   guest_ready_generation_.load(std::memory_order_acquire) != last_ready_gen ||
                   context->IsCancelled();
        });

        if (context->IsCancelled()) {
            break;
        }

        // Handle machine-reset events: emit one per generation advance (bursts
        // coalesce to the latest kind). The machine is authoritative; a client
        // that mirrors machine state resyncs on this.
        uint64_t gen = reset_generation_.load(std::memory_order_acquire);
        if (gen != last_reset_gen) {
            last_reset_gen = gen;
            ServerStatusEvent event;
            event.set_status(SERVER_STATUS_MACHINE_RESET);
            event.set_reset_kind(last_reset_hard_.load() ? RESET_KIND_HARD
                                                         : RESET_KIND_SOFT);
            if (!write_event(writer, event)) {
                break;
            }
        }

        // The guest asking for input after a reset: one event per generation,
        // after the reset it follows.
        uint64_t ready_gen = guest_ready_generation_.load(std::memory_order_acquire);
        if (ready_gen != last_ready_gen) {
            last_ready_gen = ready_gen;
            ServerStatusEvent event;
            event.set_status(SERVER_STATUS_GUEST_READY);
            if (!write_event(writer, event)) {
                break;
            }
        }

        // Periodic liveness heartbeat.
        auto now = std::chrono::steady_clock::now();
        if (now - last_heartbeat >= heartbeat_interval) {
            last_heartbeat = now;
            ServerStatusEvent heartbeat;
            heartbeat.set_status(SERVER_STATUS_HEARTBEAT);
            if (!write_event(writer, heartbeat)) {
                break;
            }
        }

        // Handle identity change events: one per generation advance, carrying
        // the identity as it now is.
        uint64_t identity_gen = identity_generation_.load(std::memory_order_acquire);
        if (identity_gen != last_identity_gen) {
            last_identity_gen = identity_gen;
            ServerStatusEvent event;
            event.set_status(SERVER_STATUS_IDENTITY_CHANGED);
            event.set_message("Machine identity changed");
            populate_identity_proto(event.mutable_identity());
            if (!write_event(writer, event)) {
                break;
            }
        }

        // Handle shutdown event (terminal - exit the loop after sending)
        if (shutdown_signaled_.load()) {
            ServerStatusEvent event;
            event.set_status(SERVER_STATUS_SHUTTING_DOWN);
            event.set_message("Server shutting down");
            event.set_shutdown_grace_ms(shutdown_grace_ms_.load());
            write_event(writer, event);
            break;
        }
    }

    return grpc::Status::OK;
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::notify_shutdown(uint32_t grace_ms) {
    shutdown_grace_ms_.store(grace_ms);
    shutdown_signaled_.store(true);
    watchers_cv_.notify_all();
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::notify_identity_changed() {
    identity_generation_.fetch_add(1, std::memory_order_release);
    watchers_cv_.notify_all();
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::notify_machine_reset(bool hard) {
    last_reset_hard_.store(hard);
    reset_generation_.fetch_add(1, std::memory_order_release);
    watchers_cv_.notify_all();
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::notify_guest_ready() {
    guest_ready_generation_.fetch_add(1, std::memory_order_release);
    watchers_cv_.notify_all();
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::set_server_port(uint16_t port) {
    server_port_ = port;
}

template<typename MachineType>
std::string SystemServiceImpl<MachineType>::extract_instance_uuid(grpc::ServerContext* context) {
    auto metadata = context->client_metadata();
    auto it = metadata.find("x-beebium-instance-uuid");
    if (it != metadata.end()) {
        return std::string(it->second.data(), it->second.size());
    }
    return "";  // Empty = no match possible
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::RequestShutdown(
    grpc::ServerContext* context,
    const ShutdownRequest* request,
    ShutdownResponse* response) {

    // Check if already shutting down
    if (shutdown_signaled_.load()) {
        response->set_accepted(true);
        response->set_message("Shutdown already in progress");
        return grpc::Status::OK;
    }

    // Extract requester's instance UUID from metadata
    std::string requester_uuid = extract_instance_uuid(context);

    // Get current client count
    int client_count = connection_tracker_ ? connection_tracker_->client_count() : 0;

    // Evaluate policy
    auto [accepted, message] = policy_evaluator_.evaluate(requester_uuid, client_count);
    response->set_accepted(accepted);
    response->set_message(message);

    if (accepted) {
        uint32_t grace_ms = request->grace_period_ms();
        if (grace_ms == 0) {
            grace_ms = 5000;  // Default grace period
        }

        // Execute shutdown in background thread
        std::thread([this, mode = request->mode(), grace_ms] {
            set_current_thread_name("shutdown");
            execute_shutdown(mode, grace_ms);
        }).detach();
    }

    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::ReleaseFromLauncher(
    grpc::ServerContext* context,
    const ReleaseFromLauncherRequest* /*request*/,
    ReleaseFromLauncherResponse* response) {
    // Only the client that launched the server owns its lifetime, so only it
    // may hand the server off. A sole client or --allow-shutdown, which may
    // stop a server, may not take it over.
    const std::string requester_uuid = extract_instance_uuid(context);
    if (requester_uuid.empty() || requester_uuid != provenance_.instance_uuid) {
        return {grpc::StatusCode::PERMISSION_DENIED,
                "only the client that launched the server may release it"};
    }
    const bool watch_released = release_from_launcher_ && release_from_launcher_();
    response->set_watch_released(watch_released);
    response->set_message(watch_released
        ? "Released: the server no longer exits with its launcher"
        : "Released: the server's output no longer goes to its launcher");
    return grpc::Status::OK;
}

template<typename MachineType>
void SystemServiceImpl<MachineType>::execute_shutdown(ShutdownMode mode, uint32_t grace_ms) {
    // Notify watchers that shutdown is starting
    notify_shutdown(grace_ms);

    if (mode == SHUTDOWN_IMMEDIATE) {
        // Skip coordination, proceed directly
        if (shutdown_callback_) {
            shutdown_callback_();
        }
        return;
    }

    // Graceful: coordinate subsystem shutdown first
    if (shutdown_coordinator_ && shutdown_coordinator_->has_conditions()) {
        // TODO: Report progress via WatchServerStatus
        auto timed_out = shutdown_coordinator_->coordinate_shutdown();

        // Log any timeouts (we proceed anyway)
        (void)timed_out;  // Suppress unused warning for now
    }

    // Proceed with actual shutdown
    if (shutdown_callback_) {
        shutdown_callback_();
    }
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::GetAdvertisementState(
    grpc::ServerContext* /*context*/,
    const GetAdvertisementStateRequest* /*request*/,
    GetAdvertisementStateResponse* response) {

    auto* state = response->mutable_state();

    if (advertiser_) {
        auto adv_state = advertiser_->state();
        state->set_available(adv_state.available);
        state->set_enabled(adv_state.advertising);
        state->set_advertised_name(adv_state.actual_name);
    } else {
        // No advertiser configured
        state->set_available(false);
        state->set_enabled(false);
        state->set_advertised_name("");
    }

    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::SetAdvertisement(
    grpc::ServerContext* /*context*/,
    const SetAdvertisementRequest* request,
    SetAdvertisementResponse* response) {

    auto* state = response->mutable_state();

    if (!advertiser_) {
        // No advertiser configured
        state->set_available(false);
        state->set_enabled(false);
        state->set_advertised_name("");
        return grpc::Status::OK;
    }

    std::lock_guard<std::mutex> lock(advertisement_mutex_);
    if (request->enabled()) {
        advertiser_->start(build_service_info());
    } else {
        // Stop advertising
        advertiser_->stop();
    }

    // Return current state
    auto adv_state = advertiser_->state();
    state->set_available(adv_state.available);
    state->set_enabled(adv_state.advertising);
    state->set_advertised_name(adv_state.actual_name);

    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::GetPacingStats(
    grpc::ServerContext* /*context*/,
    const GetPacingStatsRequest* /*request*/,
    beebium::PacingStats* response) {

    if (!pacing_clock_) {
        // The clock is wired only once the emulation loop starts. Until then
        // report the configured multiplier; the remaining fields are runtime
        // measurements that need a running clock, so they stay zero.
        response->set_speed_multiplier(
            configured_speed_multiplier_.load(std::memory_order_relaxed));
        return grpc::Status::OK;
    }
    auto stats = pacing_clock_->timing_stats();
    response->set_ticks_executed(stats.ticks_executed);
    response->set_ticks_io_skipped(stats.ticks_io_woken);
    response->set_controller_drift(stats.controller_deficit);
    response->set_controller_integral(stats.controller_integral);
    response->set_speed_multiplier(pacing_clock_->speed_multiplier());
    response->set_achieved_speed_multiplier(
        pacing_clock_->achieved_speed_multiplier());
    response->set_estimated_max_speed_multiplier(
        pacing_clock_->estimated_max_speed_multiplier());
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::WatchPacingStats(
    grpc::ServerContext* context,
    const WatchPacingStatsRequest* request,
    grpc::ServerWriter<beebium::PacingStats>* writer) {

    if (!pacing_clock_) {
        return {grpc::StatusCode::UNAVAILABLE, "Pacing clock not configured"};
    }

    auto interval = std::chrono::milliseconds(
        request->interval_ms() > 0 ? request->interval_ms() : 1000);

    while (!context->IsCancelled()) {
        std::this_thread::sleep_for(interval);

        auto stats = pacing_clock_->timing_stats();
        beebium::PacingStats msg;
        msg.set_ticks_executed(stats.ticks_executed);
        msg.set_ticks_io_skipped(stats.ticks_io_woken);
        msg.set_controller_drift(stats.controller_deficit);
        msg.set_controller_integral(stats.controller_integral);
        msg.set_speed_multiplier(pacing_clock_->speed_multiplier());
        msg.set_achieved_speed_multiplier(
            pacing_clock_->achieved_speed_multiplier());
        msg.set_estimated_max_speed_multiplier(
            pacing_clock_->estimated_max_speed_multiplier());

        if (!writer->Write(msg)) break;
    }
    return grpc::Status::OK;
}

template<typename MachineType>
grpc::Status SystemServiceImpl<MachineType>::SetSpeedMultiplier(
    grpc::ServerContext* /*context*/,
    const SetSpeedMultiplierRequest* request,
    SetSpeedMultiplierResponse* response) {

    const double speed_multiplier = request->speed_multiplier();
    if (!std::isfinite(speed_multiplier)) {
        return {grpc::StatusCode::INVALID_ARGUMENT, "Speed multiplier must be finite"};
    }
    if (speed_multiplier < 0.0) {
        return {grpc::StatusCode::INVALID_ARGUMENT,
                "Speed multiplier must be greater than or equal to zero"};
    }

    // Record the request so it survives the clock's lifetime and is adopted
    // when the clock is wired (set_pacing_clock). The clock may exist already
    // (machine running) or not yet (brief startup window).
    configured_speed_multiplier_.store(speed_multiplier, std::memory_order_relaxed);
    if (pacing_clock_) {
        pacing_clock_->set_speed_multiplier(speed_multiplier);
        response->set_speed_multiplier(pacing_clock_->speed_multiplier());
    } else {
        response->set_speed_multiplier(speed_multiplier);
    }
    return grpc::Status::OK;
}

} // namespace beebium::service

#endif // BEEBIUM_SERVICE_SYSTEM_SERVICE_HPP
