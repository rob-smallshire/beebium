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

#ifndef BEEBIUM_LINUX_APP_MACHINE_SESSION_HPP
#define BEEBIUM_LINUX_APP_MACHINE_SESSION_HPP

#include "app/RunHold.hpp"
#include "app/SessionAudio.hpp"
#include "app/SessionCassette.hpp"
#include "app/SessionDiscs.hpp"
#include "app/SessionEconet.hpp"
#include "app/SessionExtensions.hpp"
#include "app/SessionIndicators.hpp"
#include "app/SessionPeripherals.hpp"
#include "app/SessionPointers.hpp"
#include "app/SessionScreenText.hpp"
#include "servers/ServerVersion.hpp"
#include "app/SessionSideways.hpp"
#include "app/SessionSpeed.hpp"
#include "app/SessionTyping.hpp"
#include "connection/CallCanceller.hpp"
#include "connection/FrameMailbox.hpp"
#include "connection/Handshake.hpp"
#include "connection/KeySender.hpp"
#include "connection/Liveness.hpp"
#include "connection/RpcWorker.hpp"
#include "connection/ServerStatusStream.hpp"
#include "connection/VideoStream.hpp"
#include "keyboard/BbcKeyTable.hpp"
#include "servers/ServerLauncher.hpp"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <thread>

namespace beebium::linux_client {

// Why a connection attempt did not produce a usable connection, so the
// client can choose a sentence to frame the server's own words (client
// specification 3.4).
enum class ConnectionFailure {
    unreachable,     // nothing answered at the address in time
    incompatible,    // the server speaks a different protocol (4.2)
    error,           // the server answered with an error
};

// The outcome of a unary call: the server's status, and its words when it
// failed (3.4).
struct CallOutcome {
    bool ok = false;
    grpc::StatusCode code = grpc::StatusCode::OK;
    QString message;
};

// One window's connection to one server: the channel, the handshake, and the
// streams. Network work happens on threads of its own; results arrive as
// signals on the GUI thread, which never blocks on the network.
//
// Liveness comes from the status stream alone (4.3). The teardown order is
// keys, status, video, and the channel last (4.5); every disconnect is
// idempotent.
class MachineSession : public QObject {
    Q_OBJECT

public:
    explicit MachineSession(QObject* parent = nullptr);
    ~MachineSession() override;

    FrameMailbox& mailbox() { return mailbox_; }

    // Begin connecting to host:port: the handshake, then the streams.
    void connect_to(const QString& endpoint);

    // Connect again to the same endpoint, as recovery does (4.4).
    void reconnect();

    // Cancel every stream and join every thread. Idempotent.
    void disconnect_from_server();

    QString endpoint() const { return endpoint_; }
    bool connected() const { return connected_; }
    Liveness liveness() const { return liveness_.state(); }

    // The machine's name and description (5.7), from the handshake and then
    // from identity-changed events.
    QString machine_name() const { return machine_name_; }
    QString machine_uuid() const { return machine_uuid_; }
    QString machine_description() const { return machine_description_; }
    // The machine's model as the server names it, such as "BBC Model B".
    QString model_name() const { return model_name_; }
    // Which server this is, as SystemInfo said on connecting (4.2a).
    const ServerBuild& server_build() const { return server_build_; }

    // Whether the server can open paths this client exchanges with it (3.2):
    // the fingerprints matched for this connection; false when disconnected.
    bool server_shares_filesystem() const { return server_shares_filesystem_; }

    // Whether a machine not yet saved has written to its copied media, from
    // every status event (4.5: ask whether to save on close).
    bool template_media_written() const { return template_media_written_; }

    VideoStream* video_stream() { return video_.get(); }
    // The window's sound: this connection's audio and the mixer (8).
    SessionAudio& audio() { return *audio_; }
    // The machine's LEDs (10).
    SessionIndicators& indicators() { return *indicators_; }
    SessionSpeed& speed() { return *speed_; }
    SessionSideways& sideways() { return *sideways_; }
    // Holding and reading the screen's text (6.5).
    SessionScreenText& screen_text() { return *screen_text_; }
    SessionExtensions& extensions() { return *extensions_; }
    SessionPeripherals& peripherals() { return *peripherals_; }
    // The pointing devices (15).
    SessionPointers& pointers() { return *pointers_; }
    SessionEconet& econet() { return *econet_; }
    // The floppy drives (9).
    SessionDiscs& discs() { return *discs_; }
    SessionCassette& cassette() { return *cassette_; }
    // Typing: the guest_ready edge and pasting (7.3, 7.5).
    SessionTyping& typing() { return *typing_; }

    // Valid from keyboard_ready until disconnect.
    KeySender* key_sender() { return keys_.get(); }
    const BbcKeyTable& key_table() const { return key_table_; }

    // --- A server this client launched (4.5, 5.5) ---------------------------

    // This window's server was launched by this client: it may shut it down,
    // and Run is issued on connect, since it starts blocked.
    void set_launched_server(const LaunchedServer& server);
    const std::optional<LaunchedServer>& launched_server() const { return launched_; }
    // Issue Run once connected (a launched server, or a link's run flag).
    void set_run_on_connect(bool run) { run_on_connect_ = run; }

    // --- Machine control, each answered by a signal -------------------------

    bool machine_running() const { return machine_running_; }
    bool machine_saved() const { return machine_saved_; }
    QString machine_dirpath() const { return machine_dirpath_; }

    // DebuggerControl.Run: start a machine waiting for it (5.5).
    void run();
    // The user reached for the machine (a key, Break) while its Run was held
    // for its sound: run it now rather than wait out the hold.
    void release_run_hold() { run_hold_.release(); }
    // SystemService.GetSystemInfo again: clients, saved, directory.
    void refresh_system_info();
    // SaveMachine (5.4): empty destination saves a saved machine in place.
    void save(const QString& destination_dirpath, bool replace_existing);
    // MoveMachine (5.4).
    void move(const QString& destination_dirpath);
    // SetMachineName (5.7).
    void set_name(const QString& name);
    // ResetBattery (5.5): takes effect at the next start.
    void reset_battery();
    // Stop every stream, then ask the server to shut down gracefully, with
    // this client's provenance as its authority (4.5). The channel stays
    // open for the answer; disconnect afterwards.
    void request_shutdown();
    // Let the server this client launched outlive it (SystemService
    // ReleaseFromLauncher), so it can be left running; answered by
    // released_from_launcher. Only the launcher may.
    void release_from_launcher();

    // For tests: drive the liveness watchdog from a clock of their own.
    void tick_liveness(LivenessTracker::Clock::time_point now);

Q_SIGNALS:
    void connected_to_server();
    void connection_failed(beebium::linux_client::ConnectionFailure failure,
                           const QString& server_message);
    void liveness_changed(beebium::linux_client::Liveness liveness);
    void identity_changed(const QString& name, const QString& description);
    // Reader thread to GUI thread, queued: a frame is waiting.
    void frame_ready();
    // The server's key table has arrived and key events can be sent.
    void keyboard_ready();
    // The guest has asked for input since its last reset, or already had
    // when the connection began: its lock latches are settled (7.3).
    void guest_ready();
    void machine_reset();
    void running_changed(bool running);
    // A transient machine has (or no longer has) unsaved media (5.3).
    void unsaved_changes_changed(bool unsaved);
    void run_finished(const beebium::linux_client::CallOutcome& outcome);
    void system_info_refreshed(int client_count);
    void save_finished(const beebium::linux_client::CallOutcome& outcome);
    void move_finished(const beebium::linux_client::CallOutcome& outcome);
    void name_set(const beebium::linux_client::CallOutcome& outcome);
    void battery_reset(const beebium::linux_client::CallOutcome& outcome, const QStringList& units);
    void shutdown_answered(const beebium::linux_client::CallOutcome& outcome);
    void released_from_launcher(const beebium::linux_client::CallOutcome& outcome);

private:
    void on_handshake(unsigned generation, const HandshakeResult& result, BbcKeyTable table);
    void on_status_event(unsigned generation, const beebium::ServerStatusEvent& event);
    void on_status_end(unsigned generation, const StreamEnd& end);
    void set_liveness(Liveness before);
    void stop_streams();

    // Run `call` on the worker against this connection's channel, then
    // `deliver` its result on the GUI thread if the connection is still
    // the one it was made on.
    template <typename Result>
    void post_call(
        std::function<Result(const std::shared_ptr<grpc::Channel>&, grpc::ClientContext&)> call,
        std::function<void(const Result&)> deliver);

    QString endpoint_;
    std::shared_ptr<grpc::Channel> channel_;
    FrameMailbox mailbox_;
    std::unique_ptr<ServerStatusStream> status_;
    std::unique_ptr<VideoStream> video_;
    SessionAudio* audio_;
    SessionIndicators* indicators_;
    SessionSpeed* speed_;
    SessionSideways* sideways_;
    SessionScreenText* screen_text_;
    SessionExtensions* extensions_;
    SessionPeripherals* peripherals_;
    SessionPointers* pointers_;
    SessionEconet* econet_;
    SessionDiscs* discs_;
    SessionCassette* cassette_;
    SessionTyping* typing_;
    std::unique_ptr<KeySender> keys_;
    std::unique_ptr<RpcWorker> rpc_;
    BbcKeyTable key_table_;
    std::thread handshake_thread_;
    // Lets a disconnect end the handshake's calls at once rather than wait
    // out their deadlines on the GUI thread.
    std::shared_ptr<CallCanceller> handshake_canceller_;
    // Bumped by every connect and disconnect, so an answer or event queued
    // for a connection since abandoned is recognised and dropped.
    unsigned generation_ = 0;

    bool connected_ = false;
    LivenessTracker liveness_;
    QTimer liveness_ticker_;
    QString machine_name_;
    QString machine_description_;
    QString model_name_;
    ServerBuild server_build_;
    QString machine_uuid_;
    bool server_shares_filesystem_ = false;
    bool template_media_written_ = false;
    std::optional<bool> guest_was_ready_;

    std::optional<LaunchedServer> launched_;
    bool run_on_connect_ = false;
    // A launched machine's Run, held until its sound can be heard.
    RunHold run_hold_;
    bool machine_running_ = true;
    bool machine_saved_ = false;
    QString machine_dirpath_;
};

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_MACHINE_SESSION_HPP
