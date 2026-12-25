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

#ifndef BEEBIUM_SERVICE_SERVER_HPP
#define BEEBIUM_SERVICE_SERVER_HPP

#include "beebium/service/VideoService.hpp"
#include "beebium/ThreadName.hpp"
#include "beebium/service/KeyboardService.hpp"
#include "beebium/service/DebuggerService.hpp"
#include "beebium/service/HostDebugTarget.hpp"
#include "beebium/service/DeviceInspectionService.hpp"
#include "beebium/service/CassetteService.hpp"
#include "beebium/service/DiscService.hpp"
#include "beebium/service/LibraryService.hpp"
#include "beebium/service/IndicatorService.hpp"
#include "beebium/service/SystemService.hpp"
#include "beebium/service/NamePlaceholders.hpp"
#include "beebium/NamePlaceholderRegistry.hpp"
#include "beebium/service/AudioService.hpp"
#include "beebium/service/SidewaysService.hpp"
#include "beebium/service/EconetService.hpp"
#include "beebium/service/SerialService.hpp"
#include "beebium/service/TubeService.hpp"
#include "beebium/service/ConnectionTracker.hpp"
#include "beebium/econet/EconetConcepts.hpp"
#include "beebium/econet/AunBackend.hpp"
#include "beebium/service/ShutdownCoordinator.hpp"
#include "beebium/service/ShutdownPolicy.hpp"
#include <beebium/discovery/Advertiser.hpp>
#include "beebium/FrameBuffer.hpp"
#include "beebium/TeletextGrid.hpp"
#include "beebium/FrameRenderer.hpp"

#include <grpcpp/grpcpp.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <sstream>
#include <thread>
#include <atomic>

namespace beebium {
namespace service {

/// gRPC server hosting Beebium services
template<typename MachineType>
class Server {
public:
    /// Create server bound to the given address and port
    explicit Server(MachineType& machine, const std::string& address = "127.0.0.1",
                    uint16_t port = 50051);
    ~Server();

    // Non-copyable
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    /// Callback type for shutdown requests from clients.
    using ShutdownCallback = std::function<void()>;

    /// Start the server (non-blocking)
    /// @param provenance Launch provenance information for this server instance
    /// @param identity Machine identity (UUID and name) for this server instance
    /// @param enable_advertisement Start mDNS advertisement on startup
    /// @param policy_config Shutdown policy configuration
    /// @param shutdown_callback Callback to invoke when client requests shutdown
    /// @param extension_services Additional gRPC services from peripheral extensions
    /// @param transport_registry Econet transport registry (for EnableEconet to
    ///        bring the configured transport up through its own create_backend);
    ///        may be null for a machine with no Econet transport. Must outlive
    ///        the server.
    void start(Provenance provenance, MachineIdentity identity,
               bool enable_advertisement = false,
               ShutdownPolicyConfig policy_config = {},
               ShutdownCallback shutdown_callback = nullptr,
               std::span<grpc::Service*> extension_services = {},
               beebium::EconetTransportRegistry* transport_registry = nullptr);

    /// Stop the server and wait for shutdown
    void stop();

    /// Check if server is running
    bool is_running() const;

    /// The machine-name placeholders (#153). The core machine's and the
    /// Econet socket's are registered already; register an extension's with
    /// name_placeholders().add_extension(ext) before start(). The extension
    /// must outlive the server.
    NamePlaceholderRegistry& name_placeholders() { return impl_->name_placeholders; }

    /// The name of the preset the machine was launched from, for the
    /// machine-preset placeholder. Call before start().
    void set_launch_preset_name(std::string preset_name) {
        impl_->machine_name_placeholders.set_preset_name(std::move(preset_name));
    }

    /// The Tube coprocessor fitted at launch, for the coprocessor-cpu and
    /// coprocessor-clock placeholders and TubeService's status, or nullptr.
    /// Call before start(); it must outlive the server.
    void set_launch_coprocessor(const CoprocessorExtension* coprocessor) {
        impl_->launch_coprocessor = coprocessor;
        impl_->coprocessor_name_placeholders.set_coprocessor(coprocessor);
    }

    /// Where the machine is kept on disk, for SaveMachine, ResetBattery and
    /// SystemInfo. Call before start(); it must outlive the server.
    void set_machine_store(MachineStore* store) { impl_->machine_store = store; }

    /// The server's own version and build identity, for SystemInfo and, the
    /// version, the service advertisement. Call before start(); both are empty
    /// otherwise.
    void set_version(std::string server_version, std::string build_id) {
        impl_->server_version = std::move(server_version);
        impl_->build_id = std::move(build_id);
    }

    /// Where the blank disc templates are, for DiscService's ListBlankDiscs
    /// and CreateDisc. Call before start(); none means no templates.
    void set_blank_discs_dirpath(std::optional<std::filesystem::path> dirpath) {
        impl_->blank_discs_dirpath = std::move(dirpath);
    }

    /// Where the blank hard disc templates are, for DiscService's
    /// ListBlankHardDiscs and CreateHardDisc. Call before start(); none means
    /// no templates.
    void set_blank_hard_discs_dirpath(std::optional<std::filesystem::path> dirpath) {
        impl_->blank_hard_discs_dirpath = std::move(dirpath);
    }

    /// Where the blank tape templates are, for CassetteService's ListBlankTapes
    /// and CreateTape. Call before start(); none means no templates.
    void set_blank_tapes_dirpath(std::optional<std::filesystem::path> dirpath) {
        impl_->blank_tapes_dirpath = std::move(dirpath);
    }

    /// The floppy disc library, for LibraryService and DiscService's insert
    /// by library id, with the launch's facts about the machine (its ROMs and
    /// extensions) to judge the items by. Call before start(); the library
    /// must outlive the server. None means an empty library.
    void set_floppy_library(const library::Library* library, library::MachineFacts launch_facts) {
        impl_->floppy_library = library;
        impl_->library_launch_facts = std::move(launch_facts);
    }

    /// The tape library, for LibraryService and CassetteService's insert by
    /// library id. Call before start(); it must outlive the server.
    void set_tape_library(const library::Library* library) { impl_->tape_library = library; }

    /// The ROM library, for LibraryService. Call before start(); it must
    /// outlive the server.
    void set_rom_library(const library::Library* library) { impl_->rom_library = library; }

    /// The frame the machine last presented, as clients are sent it.
    const FrameBuffer& frame_buffer() const { return impl_->frame_buffer; }

    /// Get the address the server is bound to
    std::string address() const;

    /// Get the port the server is bound to
    uint16_t port() const;

    /// Notify all connected clients that shutdown is imminent.
    /// Call this from signal handler before stopping the server.
    /// @param grace_ms Grace period in milliseconds for clients to disconnect
    void notify_shutdown(uint32_t grace_ms = 5000);

    /// Access the TubeService (for host startup to set shared memory pointer).
    TubeServiceImpl<MachineType>* tube_service() { return impl_->tube_service.get(); }

    /// Access the SidewaysService. Returns nullptr until start() has been
    /// called, since services are constructed during start. Use
    /// set_motherboard_links() before start() to configure link state.
    SidewaysServiceImpl<MachineType>* sideways_service() {
        return impl_->sideways_service.get();
    }

    /// Configure the motherboard link state to apply when the sideways
    /// service is created during start(). Must be called before start();
    /// has no effect afterwards. Motherboard links are not runtime mutable.
    void set_motherboard_links(
        const typename MachineType::Memory::MotherboardLinks& links) {
        impl_->motherboard_links = links;
    }

    /// The OS ROM the machine was started with, for SidewaysService.GetOsRom.
    /// Must be called before start(), like set_motherboard_links().
    void set_os_rom(const OsRom& os_rom) {
        impl_->os_rom = os_rom;
    }

    /// Access the host DebuggerService (for wiring cross-processor stop).
    DebuggerControlServiceImpl& debugger_service() {
        return *impl_->debugger_control_service;
    }

    /// Seed the configured speed multiplier before the pacing clock exists,
    /// so clients can query and set the speed as soon as the server listens.
    /// Kept until start() creates the service, or passed on if it exists:
    /// the launch sets it before start(), and the service is what hands it
    /// to the pacing clock once that is wired.
    void set_initial_speed_multiplier(double multiplier) {
        impl_->initial_speed_multiplier = multiplier;
        if (impl_->system_service) {
            impl_->system_service->set_initial_speed_multiplier(multiplier);
        }
    }

    /// What SystemService.ReleaseFromLauncher does once authorised: let the
    /// server outlive its launcher, returning whether a watch was released.
    /// Kept until start() creates the service, or passed on if it exists.
    void set_release_from_launcher(std::function<bool()> release) {
        impl_->release_from_launcher = release;
        if (impl_->system_service) {
            impl_->system_service->set_release_from_launcher(std::move(release));
        }
    }

    /// Set the pacing clock for gRPC stats monitoring.
    void set_pacing_clock(PacingClock* clock) {
        if (impl_->system_service) {
            impl_->system_service->set_pacing_clock(clock);
        }
    }

private:
    struct Impl {
        MachineType& machine;
        std::string address;
        uint16_t port;

        // Video rendering infrastructure
        FrameBuffer frame_buffer;
        FrameRenderer frame_renderer{&frame_buffer};

        // Connection tracking (must be declared before services that use it)
        ConnectionTracker connection_tracker;

        // Machine-name placeholders (#153). Declared before the services that
        // render names, so they outlive them.
        MachineNamePlaceholders machine_name_placeholders{
            std::string(MachineType::Memory::MACHINE_DISPLAY_NAME)};
        EconetNamePlaceholders<MachineType> econet_name_placeholders{machine};
        StorageNamePlaceholders<MachineType> storage_name_placeholders{machine};
        CoprocessorNamePlaceholders coprocessor_name_placeholders;
        const CoprocessorExtension* launch_coprocessor = nullptr;
        NamePlaceholderRegistry name_placeholders;

        TeletextGrid teletext_grid;
        std::unique_ptr<VideoServiceImpl> video_service;
        std::unique_ptr<KeyboardServiceImpl> keyboard_service;
        // The host debugger targets the Machine through this adapter; it must
        // outlive the service, so it is declared before it and destroyed after.
        std::unique_ptr<HostDebugTarget<MachineType>> host_debug_target;
        std::unique_ptr<DebuggerControlServiceImpl> debugger_control_service;
        std::unique_ptr<DeviceInspectionServiceImpl<MachineType>> device_inspection_service;
        std::unique_ptr<DiscServiceImpl<MachineType>> disc_service;
        std::unique_ptr<CassetteServiceImpl<MachineType>> cassette_service;
        std::unique_ptr<IndicatorServiceImpl<MachineType>> indicator_service;
        std::unique_ptr<SystemServiceImpl<MachineType>> system_service;
        MachineStore* machine_store = nullptr;
        std::string server_version;
        std::string build_id;
        std::function<bool()> release_from_launcher;
        std::optional<double> initial_speed_multiplier;
        std::optional<std::filesystem::path> blank_discs_dirpath;
        std::optional<std::filesystem::path> blank_hard_discs_dirpath;
        std::optional<std::filesystem::path> blank_tapes_dirpath;
        const library::Library* floppy_library = nullptr;
        const library::Library* tape_library = nullptr;
        const library::Library* rom_library = nullptr;
        library::MachineFacts library_launch_facts;
        std::unique_ptr<AudioServiceImpl<MachineType>> audio_service;
        std::unique_ptr<SidewaysServiceImpl<MachineType>> sideways_service;
        // Motherboard link state captured before start(), applied to
        // sideways_service when it is constructed.
        typename MachineType::Memory::MotherboardLinks motherboard_links{};
        std::optional<OsRom> os_rom;
        std::unique_ptr<EconetServiceImpl<MachineType>> econet_service;
        std::unique_ptr<SerialServiceImpl<MachineType>> serial_service;
        std::unique_ptr<TubeServiceImpl<MachineType>> tube_service;
        std::unique_ptr<LibraryServiceImpl<MachineType>> library_service;
        std::unique_ptr<grpc::Server> grpc_server;
        std::unique_ptr<discovery::Advertiser> advertiser;

        std::atomic<bool> running{false};
        std::thread render_thread;

        Impl(MachineType& m, const std::string& addr, uint16_t p)
            : machine(m), address(addr), port(p) {
            frame_renderer.set_field_cycles(&machine.video_binding().renderer.field_cycles());
            name_placeholders.add(machine_name_placeholders, "machine");
            name_placeholders.add(econet_name_placeholders, "econet socket");
            name_placeholders.add(storage_name_placeholders, "disc controller socket");
            name_placeholders.add(coprocessor_name_placeholders, "tube coprocessor");
        }

        // Background thread that consumes video_output queue and renders to frame_buffer
        void render_loop() {
            set_current_thread_name("render-loop");
            // Drain the pixel queue, then sleep until the machine publishes
            // more: Machine::publish_progress() notifies the progress signal,
            // once per run() and wherever else it publishes (a pause, a
            // breakpoint, a step), so the loop wakes once per publication and
            // not on a timer. The timeout is a safety net only; the pixel
            // queue holds far more than kIdleTimeout of output, so even a
            // missed wake would drop nothing. stop() wakes the wait.
            constexpr auto kIdleTimeout = std::chrono::milliseconds(10);
            auto& signal = machine.progress_signal();
            while (running) {
                auto& video_output = machine.state().memory.video_output;
                if (video_output) {
                    if (frame_renderer.process(video_output.value(), 10000) == 0) {
                        signal.wait_for(kIdleTimeout,
                                        [&] { return !running || !video_output->empty(); });
                    }
                } else {
                    // Video output not enabled: nothing to drain.
                    signal.wait_for(kIdleTimeout, [&] { return !running; });
                }
            }
        }
    };

    std::unique_ptr<Impl> impl_;
};

// Template implementation

template<typename MachineType>
Server<MachineType>::Server(MachineType& machine, const std::string& address, uint16_t port)
    : impl_(std::make_unique<Impl>(machine, address, port)) {
}

template<typename MachineType>
Server<MachineType>::~Server() {
    stop();
}

template<typename MachineType>
void Server<MachineType>::start(Provenance provenance, MachineIdentity identity,
                                bool enable_advertisement,
                                ShutdownPolicyConfig policy_config,
                                ShutdownCallback shutdown_callback,
                                std::span<grpc::Service*> extension_services,
                                beebium::EconetTransportRegistry* transport_registry) {
    if (impl_->running) {
        return;
    }

    // Create advertiser (platform-specific implementation). It only acts when
    // advertising is asked for, by --advertise or SetAdvertisement, and says
    // on stderr what it did then.
    impl_->advertiser = discovery::create_advertiser();
    impl_->advertiser->set_reporter(discovery::report_to_stderr);

    // Create services
    // The SAA5050 fills the grid as it renders, so a client can read the MODE 7
    // screen as characters. Attached for the server's lifetime; the grid
    // outlives the machine's use of it because both are owned here.
    impl_->machine.state().memory.saa5050.set_teletext_grid(&impl_->teletext_grid);

    // The screen-text path reads the soft font out of guest RAM at
    // GetScreenText time. It reaches memory the way the debugger does, through
    // a side-effect-free peek, read-only and only on demand.
    // The soft-font read walks guest RAM, which the emulation thread rewrites
    // on a VDU 23 redefinition, so it runs with the emulation thread halted:
    // the server supplies the quiescer (the service holds no Machine of its own).
    impl_->video_service = std::make_unique<VideoServiceImpl>(
        impl_->frame_buffer, impl_->teletext_grid,
        [this](uint16_t address) { return impl_->machine.peek(address); },
        [this](const std::function<void()>& fn) {
            impl_->machine.with_emulation_paused(fn);
        });
    // A stopped machine produces no more video, so the render thread can
    // catch up with everything it did produce, the frame completed at the
    // last vsync included: wait for that (it consumes a batch only once it
    // has rendered it). The backstop only bounds a render thread that has
    // stalled; it never passes on a working server.
    impl_->video_service->set_output_settler([this] {
        auto& memory = impl_->machine.state().memory;
        if (!impl_->machine.is_paused() || !memory.video_output) return;
        const auto backstop = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (!memory.video_output->empty() && std::chrono::steady_clock::now() < backstop) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    });
    // Read with the emulation thread halted, so the 6845 start address, the
    // latch and the paging describe one moment.
    impl_->video_service->set_screen_memory_source([this] {
        ScreenMemory screen;
        impl_->machine.with_emulation_paused(
            [&] { screen = screen_memory(impl_->machine.state().memory); });
        return screen;
    });

    // Create break callbacks that call Machine methods
    BreakCallbacks break_callbacks{
        [this]() { impl_->machine.break_down(); },
        [this]() { impl_->machine.break_up(); },
        [this]() { return impl_->machine.is_in_reset(); }
    };

    impl_->keyboard_service = std::make_unique<KeyboardServiceImpl>(
        impl_->machine.state().memory.system_via_peripheral,
        std::move(break_callbacks),
        [this]() { return !impl_->machine.is_paused(); },
        [this]() { return impl_->machine.cycles_since_reset(); });

    impl_->host_debug_target = std::make_unique<HostDebugTarget<MachineType>>(impl_->machine);
    impl_->debugger_control_service = std::make_unique<DebuggerControlServiceImpl>(
        *impl_->host_debug_target);

    impl_->device_inspection_service = std::make_unique<DeviceInspectionServiceImpl<MachineType>>(
        impl_->machine);

    impl_->disc_service = std::make_unique<DiscServiceImpl<MachineType>>(
        impl_->machine);
    impl_->disc_service->set_blank_discs_dirpath(impl_->blank_discs_dirpath);
    impl_->disc_service->set_blank_hard_discs_dirpath(impl_->blank_hard_discs_dirpath);
    impl_->disc_service->set_floppy_library(impl_->floppy_library);
    impl_->library_service = std::make_unique<LibraryServiceImpl<MachineType>>(
        impl_->machine, impl_->floppy_library, impl_->library_launch_facts, impl_->tape_library,
        impl_->rom_library);

    impl_->cassette_service = std::make_unique<CassetteServiceImpl<MachineType>>(impl_->machine);
    impl_->cassette_service->set_blank_tapes_dirpath(impl_->blank_tapes_dirpath);
    impl_->cassette_service->set_tape_library(impl_->tape_library);

    impl_->indicator_service = std::make_unique<IndicatorServiceImpl<MachineType>>(
        impl_->machine);

    impl_->system_service = std::make_unique<SystemServiceImpl<MachineType>>(
        impl_->machine, std::move(provenance), std::move(identity),
        &impl_->connection_tracker, impl_->advertiser.get(), 0,
        static_cast<uint32_t>(MachineType::Memory::default_pacing_config().base_clock_hz),
        policy_config, nullptr, std::move(shutdown_callback));

    impl_->system_service->set_machine_store(impl_->machine_store);
    impl_->system_service->set_version(impl_->server_version, impl_->build_id);
    impl_->system_service->set_release_from_launcher(impl_->release_from_launcher);
    if (impl_->initial_speed_multiplier) {
        impl_->system_service->set_initial_speed_multiplier(*impl_->initial_speed_multiplier);
    }

    // Render the name template before anyone can ask for the name.
    impl_->econet_name_placeholders.set_transport_registry(transport_registry);
    impl_->system_service->set_description_placeholders(&impl_->name_placeholders);

    // Surface every machine reset (Break, Ctrl-Break, Reset RPC) to
    // WatchServerStatus subscribers, so clients resync as they do at boot. The
    // callback runs on whatever thread applied the reset; notify_machine_reset
    // only bumps an atomic and signals the watchers, so it is safe there.
    impl_->machine.set_reset_callback(
        [system_service = impl_->system_service.get()](bool hard) {
            system_service->notify_machine_reset(hard);
        });
    impl_->machine.set_guest_ready_callback(
        [system_service = impl_->system_service.get()] {
            system_service->notify_guest_ready();
        });

    impl_->audio_service = std::make_unique<AudioServiceImpl<MachineType>>(
        impl_->machine);

    impl_->sideways_service = std::make_unique<SidewaysServiceImpl<MachineType>>(
        impl_->machine);
    impl_->sideways_service->set_motherboard_links(impl_->motherboard_links);
    if (impl_->os_rom) impl_->sideways_service->set_os_rom(*impl_->os_rom);

    impl_->econet_service = std::make_unique<EconetServiceImpl<MachineType>>(
        impl_->machine);
    impl_->econet_service->set_transport_registry(transport_registry);

    impl_->serial_service = std::make_unique<SerialServiceImpl<MachineType>>(
        impl_->machine);

    impl_->tube_service = std::make_unique<TubeServiceImpl<MachineType>>(
        impl_->machine, impl_->launch_coprocessor);

    // Build server address
    std::ostringstream addr_stream;
    addr_stream << impl_->address << ":" << impl_->port;
    std::string server_address = addr_stream.str();

    // Create and start gRPC server
    grpc::ServerBuilder builder;

    // Disable SO_REUSEPORT - we want exclusive port binding for each emulator instance
    builder.AddChannelArgument(GRPC_ARG_ALLOW_REUSEPORT, 0);

    int selected_port = 0;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials(), &selected_port);
    builder.RegisterService(impl_->video_service.get());
    builder.RegisterService(impl_->keyboard_service.get());
    builder.RegisterService(impl_->debugger_control_service.get());
    builder.RegisterService(impl_->device_inspection_service.get());
    builder.RegisterService(impl_->disc_service.get());
    builder.RegisterService(impl_->library_service.get());
    builder.RegisterService(impl_->cassette_service.get());
    builder.RegisterService(impl_->indicator_service.get());
    builder.RegisterService(impl_->system_service.get());
    builder.RegisterService(impl_->audio_service.get());
    builder.RegisterService(impl_->sideways_service.get());
    builder.RegisterService(impl_->econet_service.get());
    builder.RegisterService(impl_->serial_service.get());
    builder.RegisterService(impl_->tube_service.get());

    // Register extension-provided services
    for (auto* svc : extension_services) {
        builder.RegisterService(svc);
    }

    impl_->grpc_server = builder.BuildAndStart();

    // Check if server started successfully
    if (!impl_->grpc_server) {
        throw std::runtime_error("Failed to start gRPC server on " + server_address);
    }

    // Check if port binding succeeded (selected_port is 0 on failure)
    if (selected_port <= 0) {
        impl_->grpc_server->Shutdown();
        impl_->grpc_server.reset();
        throw std::runtime_error("Failed to bind to port " + std::to_string(impl_->port) +
                                 " (port may already be in use)");
    }

    // Update port with the actual bound port (important when port 0 was requested)
    impl_->port = static_cast<uint16_t>(selected_port);

    // Now that we know the actual port, update SystemService
    impl_->system_service->set_server_port(impl_->port);

    // Start mDNS advertisement if enabled, under the rendered name.
    if (enable_advertisement) {
        impl_->system_service->start_advertisement();
    }

    // Follow placeholder values that change under the template.
    impl_->system_service->start_description_refresh();

    impl_->running = true;

    // Start render thread
    impl_->render_thread = std::thread(&Impl::render_loop, impl_.get());
}

template<typename MachineType>
void Server<MachineType>::stop() {
    if (!impl_->running) {
        return;
    }

    impl_->running = false;
    // End the render loop's wait now rather than at its timeout.
    impl_->machine.progress_signal().wake();

    // Stop the description refresh first, so it cannot notify watchers of a
    // machine that is going away.
    if (impl_->system_service) {
        impl_->system_service->stop_description_refresh();
    }

    // Stop mDNS advertisement
    if (impl_->advertiser) {
        impl_->advertiser->stop();
    }

    // Stop render thread
    if (impl_->render_thread.joinable()) {
        impl_->render_thread.join();
    }

    // A stream lasts as long as its client wants it, so calls still open after
    // a moment to finish are cancelled; their handlers see that and return.
    if (impl_->grpc_server) {
        impl_->grpc_server->Shutdown(std::chrono::system_clock::now() +
                                     std::chrono::milliseconds(500));
        impl_->grpc_server.reset();
    }

    impl_->video_service.reset();
    impl_->keyboard_service.reset();
    impl_->debugger_control_service.reset();
    impl_->device_inspection_service.reset();
    impl_->disc_service.reset();
    impl_->library_service.reset();
    impl_->cassette_service.reset();
    impl_->indicator_service.reset();
    impl_->system_service.reset();
    impl_->audio_service.reset();
    impl_->sideways_service.reset();
    impl_->econet_service.reset();
    impl_->serial_service.reset();
    impl_->tube_service.reset();
}

template<typename MachineType>
bool Server<MachineType>::is_running() const {
    return impl_->running;
}

template<typename MachineType>
std::string Server<MachineType>::address() const {
    return impl_->address;
}

template<typename MachineType>
uint16_t Server<MachineType>::port() const {
    return impl_->port;
}

template<typename MachineType>
void Server<MachineType>::notify_shutdown(uint32_t grace_ms) {
    if (impl_->system_service) {
        impl_->system_service->notify_shutdown(grace_ms);
    }
}

} // namespace service
} // namespace beebium

#endif // BEEBIUM_SERVICE_SERVER_HPP
