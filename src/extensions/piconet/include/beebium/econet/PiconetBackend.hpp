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

#pragma once

#include "beebium/econet/NetworkBackend.hpp"
#include "beebium/econet/piconet/Mode.hpp"
#include "beebium/econet/piconet/PiconetConfig.hpp"
#include "beebium/econet/piconet/SerialPort.hpp"
#include "beebium/econet/piconet/TxResult.hpp"

#include <moodycamel/readerwriterqueue.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace beebium {

// Network backend that bridges Beebium's emulated Econet to a real Econet
// network via a Piconet USB-CDC serial device. Runs in aun_mode -- the
// FourWayHandshake decorator must be active because Piconet's wire-level
// four-way handshake is opaque to the host (frames in/out are atomic).
//
// Threading model: a dedicated reader thread drains the SerialPort,
// accumulates bytes into a line buffer, parses complete event lines, and
// pushes the resulting NetworkFrames onto a lock-free ReaderWriterQueue.
// The emulation thread drains the queue via receive_frame().
//
// A dedicated writer thread does all the writing, which is the single writer
// the contract in SerialPort.hpp asks for. send_frame(), on_station_id_changed()
// and set_mode() only queue a command, from whichever thread they are called
// on. The adapter stops reading its USB port while it transmits on the wire, so
// the kernel's buffer fills in ordinary use and a long command goes out in
// several parts; the writer waits for room and finishes each command before it
// starts the next, without holding up the emulation thread.
//
// Delivery: the adapter answers every TX and every BCAST with one TX_RESULT,
// in order and with nothing in it to say which command it answers. The writer
// therefore notes each of them in outstanding_ as it goes out, and each result
// answers the oldest. The result of a TX goes to the handshake with the handle
// of the frame it answers; that of a BCAST goes no further. The handshake
// ignores a result for a frame the guest has given up on, so it does not say
// when it gives up. A result lost on the way would leave every later one
// answering the wrong command, so an entry is dropped once its result can no
// longer be expected (PiconetConfig::result_timeout).
class PiconetBackend : public NetworkBackend {
public:
    // Factory that opens a fresh SerialPort for a given device path. Used
    // by process_pending_reopen() to rebuild the serial after a path
    // change. Production code passes a factory that constructs the
    // platform-specific SerialPort (PosixSerialPort / Win32SerialPort);
    // tests pass a factory that returns a scripted mock. When null, the
    // reopen request is silently dropped (the pre-opened serial handed
    // in at construction time is the only one the backend will ever own).
    using SerialFactory =
        std::function<std::unique_ptr<piconet::SerialPort>(const std::string&)>;

    // Constructor queues SET_STATION + SET_MODE LISTEN for the opened
    // SerialPort and starts the reader and writer threads. Failures during startup mark the
    // backend disconnected (is_connected() returns false) but do not throw,
    // matching AunBackend's behaviour. The destructor signals shutdown,
    // closes the serial port (which unblocks the reader's timed read), and
    // joins both threads. Commands still queued are discarded.
    //
    // serial_factory is used only by process_pending_reopen() to
    // construct a replacement SerialPort when the user re-points the
    // adapter via the Extension UI. When null, request_reopen() is a
    // no-op.
    //
    // on_async_state_change is invoked by the reader thread whenever
    // PiconetBackend's externally-observable state changes for reasons
    // other than a synchronous call from the emulation thread (today:
    // hot-unplug detection, serial read errors that close the port,
    // completion of a pending reopen). PiconetEconetTransportExtension
    // wires this to PiconetUi::mark_dirty() so the Extension UI framework
    // knows to push a fresh View. If null, the callback is simply not
    // invoked. Must be thread-safe -- it runs on the reader thread (or
    // the emulation thread in the reopen-completion case).
    PiconetBackend(piconet::PiconetConfig config,
                   std::unique_ptr<piconet::SerialPort> serial,
                   SerialFactory serial_factory = nullptr,
                   std::function<void()> on_async_state_change = nullptr);

    ~PiconetBackend() override;

    void send_frame(const NetworkFrame& frame) override;

    // The firmware runs the wire's four-way handshake and says how it ended,
    // and a frame that never reaches the adapter is reported as failed here.
    bool reports_delivery() const override { return true; }

    // Non-blocking. Returns the result of a transmission if one is waiting,
    // otherwise the next NetworkFrame from the reader thread's queue, or
    // nullopt if there is neither.
    std::optional<NetworkFrame> receive_frame() override;

    // NetworkBackend interface: "is the BBC actually in two-way comms with
    // the wire?" -- requires both the USB-CDC link to the adapter to be
    // open AND the firmware to be in LISTEN mode. STOP-mode means the
    // Pico is silently dropping all traffic, so functionally we are not
    // connected. Symmetric with AunBackend's "did the user simulate
    // unplugging the cable" semantics; both transports' is_connected()
    // now answers the same user-meaningful question, which lets the
    // Network sidebar's Connection state row be transport-agnostic.
    bool is_connected() const override {
        return is_serial_open() &&
               current_mode_.load(std::memory_order_acquire) == piconet::Mode::Listen;
    }

    // USB-level connection: is the serial port open and the adapter
    // physically reachable? Independent of firmware mode. Used by
    // PiconetService.GetStatus.serial_open (reports physical-layer
    // health) and PiconetUi's Indicator (distinguishes "USB unplugged"
    // from "muted via STOP mode" -- both produce zero traffic but for
    // different reasons the user can act on differently).
    bool is_serial_open() const noexcept {
        return serial_ && serial_->is_open();
    }

    // EconetSocket calls this when the BBC's station latch changes; we
    // re-issue SET_STATION to keep the Piconet device in sync.
    void on_station_id_changed(std::uint8_t new_station_id) override;

    // Switch the firmware between SET_MODE STOP / LISTEN / MONITOR.
    // Caches the new mode so mode() can report it without round-tripping
    // the device. Safe from any thread: PiconetUi calls it on a gRPC handler
    // thread while the emulation thread is sending frames.
    void set_mode(piconet::Mode mode);

    // Last mode set via set_mode() (or the constructor's initial LISTEN).
    // Atomic so PiconetUi::build_view, called on the gRPC server thread,
    // can read it safely while another thread might be calling set_mode.
    piconet::Mode mode() const noexcept {
        return current_mode_.load(std::memory_order_acquire);
    }

    // Accessor for diagnostics / gRPC introspection.
    const piconet::PiconetConfig& config() const { return config_; }

    // Last OS-level error encountered opening the serial port, populated
    // when a reopen (see request_reopen) fails. Empty otherwise. Read by
    // PiconetUi to surface a human-readable diagnosis on the Indicator
    // after a user-initiated path change; distinct from the startup-open
    // error held by PiconetEconetTransportExtension (which describes the
    // pre-backend failure case).
    const std::string& open_error_message() const { return open_error_message_; }

    // Atomic snapshot of the state read by PiconetUi::build_view. Built
    // by the emulation thread under ui_mutex_; returned by value so the
    // caller (the gRPC SubscribeView thread) sees a consistent view
    // without holding the lock for the rest of build_view. This is the
    // sole supported cross-thread read of the racy fields (config_,
    // serial_, open_error_message_); direct accessors above are for the
    // emulation thread or single-threaded tests.
    //
    // Without this synchronisation, build_view (gRPC thread) racing
    // against process_pending_reopen (emulation thread) corrupts heap
    // memory near serial_factory_ on Windows -- the std::string
    // assignment to config_.device_path interleaved with the gRPC
    // thread's read of the same string produces UB that manifests as a
    // 32-bit zero write to PiconetBackend+0x48 (the std::function's
    // stored function pointer). See
    // docs/discussion/grpc-windows-streaming-race.md.
    struct UiSnapshot {
        std::string device_path;
        bool serial_open;
        bool listening;
        std::string open_error_message;
    };
    UiSnapshot ui_snapshot() const;

    // Request that the backend close its current SerialPort and reopen
    // the named device path. Safe to call from the gRPC handler thread;
    // the actual close / open / reader-restart runs on the emulation
    // thread at the start of the next receive_frame() tick, keeping the
    // emulation thread as the sole writer of serial_. Successive calls
    // before the emulation thread has picked up the pending request
    // coalesce to the most recent request. No-op when the backend was
    // constructed without a SerialFactory.
    //
    // target_mode is the firmware mode to leave the freshly-opened device
    // in. The manual device-path editor re-points a disabled adapter, so it
    // uses the default (Stop) and the user then Enables; discovery Retry
    // wants the station live immediately, so it passes Listen.
    void request_reopen(std::string new_path,
                        piconet::Mode target_mode = piconet::Mode::Stop);

private:
    // One command for the adapter, complete with its terminator.
    struct Command {
        enum class Kind : std::uint8_t {
            Configure,  // SET_STATION, SET_MODE: the adapter answers nothing
            Transmit,   // TX: the guest waits to hear how it went
            Broadcast,  // BCAST: nobody is told how it went
        };
        Kind kind = Kind::Configure;
        std::string line;
        std::uint32_t handle = 0;  // the frame's, for a Transmit
        // Numbers every TX and BCAST in the trace. A broadcast has no handle.
        std::uint32_t sequence = 0;
        std::string description{};  // for the trace; empty when it is off
        std::chrono::steady_clock::time_point queued_at{};
    };

    // A TX or BCAST the adapter has been given and has not answered.
    struct Outstanding {
        Command::Kind kind;
        std::uint32_t handle;
        std::uint32_t sequence;
        // When the adapter could start on it: when it was written, or when
        // the one before it was answered, whichever is later.
        std::chrono::steady_clock::time_point since;
    };

    void reader_loop();
    void writer_loop();

    // Writes all of `line`, waiting for room as often as it takes. False when
    // the port failed or the writer was told to stop.
    bool write_fully(std::string_view line);

    // Queues the TX or BCAST in `line`, which carries `frame`.
    void enqueue_transmission(Command::Kind kind, std::string line, const NetworkFrame& frame);

    // Queues a command for the writer. A transmission that cannot be queued
    // is reported as failed.
    void enqueue_command(Command command);

    // The port can no longer be used: discards every command queued or
    // unanswered, reports the transmissions among them as failed, and refuses
    // any more until start_io_threads().
    void fail_all_commands();

    // A TX_RESULT has arrived: answers the oldest outstanding command.
    void on_tx_result(piconet::TxResult result);

    // Passes a frame the adapter received to the emulation thread. `event` is
    // the adapter's name for it, and `frame` is empty if it made no sense.
    void on_received(const char* event, std::optional<NetworkFrame> frame);

    // The _locked functions need tx_mutex_ held.

    // Makes the result of a transmission available to receive_frame(). Does
    // nothing for other kinds of command, whose results nobody waits for.
    void push_result_locked(Command::Kind kind, std::uint32_t handle, bool delivered);

    // Removes the oldest outstanding command; the next one's turn starts now.
    Outstanding pop_outstanding_locked();

    bool has_timed_out(std::chrono::steady_clock::time_point since) const;

    void start_io_threads();

    // Closes the port and joins both threads.
    void stop_io_threads();

    // Called by receive_frame() on the emulation thread. If a reopen
    // has been requested, orchestrates teardown + replacement open +
    // reader restart; on open failure leaves the backend in a closed
    // state with open_error_message_ populated. Fires
    // on_async_state_change_ so the UI re-renders.
    void process_pending_reopen();

    // A queued reopen request: the device path plus the firmware mode to
    // leave it in once opened.
    struct PendingReopen {
        std::string path;
        piconet::Mode target_mode = piconet::Mode::Stop;
    };

    // Returns the pending reopen request (and clears the slot) if one is
    // queued, otherwise nullopt.
    std::optional<PendingReopen> take_pending_reopen();

    // Closes the current SerialPort, joins both I/O threads and fails
    // whatever was still queued. The close unblocks the reader's timed read; the reader's own
    // close + async-state-change side-effect fires once (benign:
    // bump_backend_status_sequence and mark_dirty are idempotent and
    // process_pending_reopen will issue its own at the end).
    void tear_down_active_serial();

    // Stores `fresh` (a SerialPort whose open failed) as the new
    // serial_, captures the OS-level error into open_error_message_,
    // and pushes mode to Stop. Backend is now in a closed state.
    void install_failed_serial(std::unique_ptr<piconet::SerialPort> fresh);

    // Stores `fresh` as the new serial_, clears open_error_message_,
    // queues SET_STATION + SET_MODE <target_mode> for the device, resets
    // shutdown_, and starts fresh I/O threads.
    void install_open_serial(std::unique_ptr<piconet::SerialPort> fresh,
                             piconet::Mode target_mode);

    // Bump the backend-status sequence and fire the async-state-change
    // callback, both gated on !shutdown_ so the destructor's
    // teardown doesn't race observers. Used by every place that
    // observably mutates is_connected() / is_serial_open() outside a
    // synchronous emulation-thread call.
    void notify_state_changed();

    // True iff a write to serial_ would be sensible right now. The
    // ctor-time, send-time and station-change-time guards all share
    // the same condition; the helper keeps them visually uniform and
    // gives a single named anchor for "is the wire writeable?".
    bool is_serial_writable() const noexcept {
        return serial_ && serial_->is_open();
    }

    piconet::PiconetConfig config_;
    std::unique_ptr<piconet::SerialPort> serial_;
    SerialFactory serial_factory_;

    moodycamel::ReaderWriterQueue<NetworkFrame> rx_queue_{64};
    std::atomic<bool> shutdown_{false};
    std::atomic<piconet::Mode> current_mode_{piconet::Mode::Stop};
    std::function<void()> on_async_state_change_;
    std::thread reader_thread_;
    std::thread writer_thread_;

    // Most commands that may wait for the writer. The guest sends one frame
    // at a time and waits for it, so only broadcasts can pile up, and only
    // behind an adapter that has stopped reading.
    static constexpr std::size_t MAX_QUEUED_COMMANDS = 32;

    // Guards the commands, queued and outstanding, and the results, which the emulation, gRPC,
    // reader and writer threads all touch. Never held across a write.
    std::mutex tx_mutex_;
    std::condition_variable tx_cv_;
    std::deque<Command> commands_;
    std::deque<Outstanding> outstanding_;
    bool accepting_commands_ = false;
    std::uint32_t last_sequence_ = 0;  // emulation thread only
    std::atomic<bool> writer_stop_{false};

    // Results of transmissions, kept apart from rx_queue_ because that queue
    // admits one producer and these come from several threads. The flag lets
    // receive_frame(), which is called very often, look without locking.
    std::deque<NetworkFrame> results_;
    std::atomic<bool> results_waiting_{false};

    // Cross-thread slot used by request_reopen() to post a new device
    // path (and its target mode) to the emulation thread. Heap-allocated
    // because there is no std::atomic for the struct. Ownership: whichever
    // thread exchanges the pointer out of the slot (or the destructor) is
    // responsible for deleting it.
    std::atomic<PendingReopen*> pending_reopen_{nullptr};

    // Populated by process_pending_reopen() when the new SerialPort
    // fails to open. Cleared on successful reopen.
    std::string open_error_message_;

    // Guards the cross-thread read path (PiconetUi::build_view on the
    // gRPC SubscribeView thread) against the emulation thread's writes
    // to config_.device_path / serial_ / open_error_message_. Held only
    // for the duration of an atomic field swap or the construction of a
    // UiSnapshot; the heavy lifting in process_pending_reopen
    // (tear_down_active_serial, the SerialPort open, the reader-thread
    // spawn) all run outside the lock.
    mutable std::mutex ui_mutex_;
};

}  // namespace beebium
