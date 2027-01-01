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

#include "beebium/econet/PiconetBackend.hpp"

#include "beebium/econet/FourWayHandshake.hpp"
#include "beebium/econet/PiconetTrace.hpp"
#include "beebium/econet/piconet/Commands.hpp"
#include "beebium/econet/piconet/Constants.hpp"
#include "beebium/econet/piconet/Events.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace beebium {

namespace {

// Mask used to strip the scout's high control bit before placing the
// control byte into a NetworkFrame. Matches FourWayHandshake's
// CTRL_FUNCTION_MASK (0x7F).
constexpr std::uint8_t CTRL_FUNCTION_MASK = 0x7F;

// The Econet scout/data marker bit. FourWayHandshake stores ctrl bytes
// with this stripped (control_byte holds the function code, 0-127).
// On the wire, scouts and broadcasts/immediates need it set so the
// receiving station's ADLC sees the right frame type. PiconetBackend
// restores it before passing the byte to the firmware's TX/BCAST commands.
constexpr std::uint8_t WIRE_CTRL_HIGH_BIT = 0x80;

bool trace_enabled() { return piconet_trace::enabled(); }

// Records what became of a TX or BCAST. The handle joins the records of a
// transmission with each other and with the handshake's; the sequence number
// does so for a broadcast too.
void trace_tx(piconet_trace::Clock::time_point when, std::uint32_t sequence,
              std::uint32_t handle, const std::string& what) {
    piconet_trace::record(when, "tx seq=" + std::to_string(sequence) +
                                    " handle=" + std::to_string(handle) + " " + what);
}

void trace_tx(std::uint32_t sequence, std::uint32_t handle, const std::string& what) {
    trace_tx(piconet_trace::Clock::now(), sequence, handle, what);
}

// The stations, port, control byte and length of a frame.
std::string describe_frame(const NetworkFrame& frame, bool received) {
    std::string text;
    if (received) {
        // A transmission's source is the adapter's own station number.
        text = "src=" + piconet_trace::station(frame.src_net, frame.src_stn) + " ";
    }
    return text + "dest=" + piconet_trace::station(frame.dest_net, frame.dest_stn) +
           " port=" + piconet_trace::hex(frame.port) +
           " ctrl=" + piconet_trace::hex(frame.control_byte) +
           " bytes=" + std::to_string(frame.data.size());
}

// How long the writer waits before it offers the port the rest of a command
// that did not fit in the kernel's buffer.
constexpr auto WRITE_RETRY_INTERVAL = std::chrono::milliseconds(2);

// Construct a typed Unicast/Immediate NetworkFrame from a Piconet
// RX_TRANSMIT or RX_IMMEDIATE event. Returns nullopt on malformed input
// (scout < 6 bytes or data < 4 bytes).
//
// Wire-format extraction (matches piconet/board/src/econet.c frame layout):
//   scout = [dest_stn, dest_net, src_stn, src_net, ctrl, port, scout_extra...]
//   data  = [dest_stn, dest_net, src_stn, src_net, payload...]
//
// FourWayHandshake's NetworkFrame layout for incoming Unicast/Immediate
// has nf.data = [scout_extra_bytes, data_payload_bytes]; the addressing
// fields capture sender/receiver as separate uint8s.
std::optional<NetworkFrame> make_typed_frame(FrameType type,
                                             const std::vector<std::uint8_t>& scout,
                                             const std::vector<std::uint8_t>& data_frame) {
    if (scout.size() < 6 || data_frame.size() < 4) {
        return std::nullopt;
    }
    NetworkFrame nf;
    nf.type = type;
    nf.dest_stn     = scout[0];
    nf.dest_net     = scout[1];
    nf.src_stn      = scout[2];
    nf.src_net      = scout[3];
    nf.control_byte = static_cast<std::uint8_t>(scout[4] & CTRL_FUNCTION_MASK);
    nf.port         = scout[5];
    // Concatenate scout-extra (after the 6-byte scout header) and data
    // payload (after the 4-byte data header) -- matches FourWayHandshake's
    // outbound packing in handle_tx_data_after_scout_ack().
    nf.data.reserve((scout.size() - 6) + (data_frame.size() - 4));
    nf.data.insert(nf.data.end(), scout.begin() + 6, scout.end());
    nf.data.insert(nf.data.end(), data_frame.begin() + 4, data_frame.end());
    return nf;
}

// Construct a Broadcast NetworkFrame from a Piconet RX_BROADCAST event.
// Wire format: [dest=0xFF, dest_net=0xFF, src_stn, src_net, ctrl, port, payload...]
std::optional<NetworkFrame> make_broadcast_frame(const std::vector<std::uint8_t>& wire) {
    if (wire.size() < 6) return std::nullopt;
    NetworkFrame nf;
    nf.type         = FrameType::Broadcast;
    nf.dest_stn     = wire[0];
    nf.dest_net     = wire[1];
    nf.src_stn      = wire[2];
    nf.src_net      = wire[3];
    nf.control_byte = static_cast<std::uint8_t>(wire[4] & CTRL_FUNCTION_MASK);
    nf.port         = wire[5];
    if (wire.size() > 6) {
        nf.data.assign(wire.begin() + 6, wire.end());
    }
    return nf;
}

const char* describe(bool delivered) { return delivered ? "delivered" : "failed"; }

}  // namespace

PiconetBackend::PiconetBackend(piconet::PiconetConfig config,
                               std::unique_ptr<piconet::SerialPort> serial,
                               SerialFactory serial_factory,
                               std::function<void()> on_async_state_change)
    : config_(std::move(config)),
      serial_(std::move(serial)),
      serial_factory_(std::move(serial_factory)),
      on_async_state_change_(std::move(on_async_state_change)) {
    if (trace_enabled()) {
        std::cerr << "PiconetBackend: constructed for device " << config_.device_path
                  << " station=" << static_cast<unsigned>(config_.initial_station) << "\n";
    }

    // If the serial port failed to open, leave the backend disconnected:
    // is_connected() will return false, send_frame()/receive_frame() are
    // no-ops, and the reader thread is never started. Capture the
    // OS-level error from the SerialPort so the UI Indicator can surface
    // it ("Cannot open device: ...") even though the backend itself is
    // alive -- this lets the ModalEditor's reopen path recover from a
    // wrong-path-at-startup without the extension needing a separate
    // "build a fresh backend" code path.
    if (!is_serial_writable()) {
        if (serial_) {
            auto why = serial_->open_error();
            if (!why.empty()) {
                std::lock_guard<std::mutex> lock(ui_mutex_);
                open_error_message_ = std::string(why);
            }
        }
        return;
    }

    // Initial handshake: tell the device our station, then put it in LISTEN
    // mode. Failures are logged via trace but do not abort -- the next
    // operation will observe the failure.
    start_io_threads();
    enqueue_command({Command::Kind::Configure,
                     piconet::format_set_station(config_.initial_station)});
    enqueue_command({Command::Kind::Configure,
                     piconet::format_set_mode(piconet::Mode::Listen)});
    current_mode_.store(piconet::Mode::Listen, std::memory_order_release);
}

PiconetBackend::~PiconetBackend() {
    // Tell the transport extension this backend is going away before any member
    // is torn down, so it drops its non-owning pointer (#167). NetworkBackend's
    // mechanism; the extension's teardown only nulls that pointer, so it is
    // safe while the reader thread (which touches the extension's UI, not this)
    // is still running and about to be joined below.
    fire_destroyed_callback();
    shutdown_.store(true, std::memory_order_relaxed);
    stop_io_threads();
    // Drop any reopen request the emulation thread never got to.
    delete pending_reopen_.exchange(nullptr, std::memory_order_acq_rel);
}

void PiconetBackend::start_io_threads() {
    {
        std::lock_guard<std::mutex> lock(tx_mutex_);
        accepting_commands_ = true;
    }
    writer_stop_.store(false, std::memory_order_relaxed);
    reader_thread_ = std::thread([this] { reader_loop(); });
    writer_thread_ = std::thread([this] { writer_loop(); });
}

void PiconetBackend::stop_io_threads() {
    {
        // Under the lock, so the writer cannot miss it between testing its
        // condition and waiting.
        std::lock_guard<std::mutex> lock(tx_mutex_);
        writer_stop_.store(true, std::memory_order_relaxed);
    }
    tx_cv_.notify_all();
    if (serial_) {
        // Closing the serial port unblocks the reader's timed read by
        // returning ReadResult{error=true}, which lets the loop exit
        // promptly even if no bytes were arriving.
        serial_->close();
    }
    if (reader_thread_.joinable()) {
        reader_thread_.join();
    }
    if (writer_thread_.joinable()) {
        writer_thread_.join();
    }
}

void PiconetBackend::writer_loop() {
    while (true) {
        Command command;
        {
            std::unique_lock<std::mutex> lock(tx_mutex_);
            tx_cv_.wait(lock, [this] {
                return writer_stop_.load(std::memory_order_relaxed) || !commands_.empty();
            });
            if (writer_stop_.load(std::memory_order_relaxed)) {
                return;
            }
            command = std::move(commands_.front());
            commands_.pop_front();

            if (command.kind != Command::Kind::Configure) {
                if (has_timed_out(command.queued_at)) {
                    // The guest has long since given up on it, and would be
                    // surprised to have it arrive now.
                    if (trace_enabled()) {
                        std::cerr << "PiconetBackend: a transmission waited too long "
                                     "for the adapter and was not sent\n";
                        trace_tx(command.sequence, command.handle,
                                 "not-sent reason=waited-too-long");
                    }
                    push_result_locked(command.kind, command.handle, false);
                    continue;
                }
                while (!outstanding_.empty() && has_timed_out(outstanding_.front().since)) {
                    const auto lost = pop_outstanding_locked();
                    if (trace_enabled()) {
                        std::cerr << "PiconetBackend: the adapter never reported on a "
                                     "transmission\n";
                        trace_tx(lost.sequence, lost.handle, "no-result");
                    }
                    push_result_locked(lost.kind, lost.handle, false);
                }
                // Before the first byte goes out, so the answer cannot arrive
                // ahead of the entry it belongs to.
                outstanding_.push_back({command.kind, command.handle, command.sequence,
                                        std::chrono::steady_clock::now()});
            }
        }
        const auto write_began = std::chrono::steady_clock::now();
        if (write_fully(command.line)) {
            if (trace_enabled() && command.kind != Command::Kind::Configure) {
                const auto took = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - write_began);
                trace_tx(command.sequence, command.handle,
                         "written took_us=" + std::to_string(took.count()));
            }
            continue;
        }
        if (writer_stop_.load(std::memory_order_relaxed)) {
            return;
        }
        // The adapter may have been left with part of a command, so nothing
        // more can be written to it. Closing the port also tells the reader,
        // which reports the change of state.
        if (trace_enabled()) {
            std::cerr << "PiconetBackend: serial write failed -- closing serial port\n";
        }
        serial_->close();
        fail_all_commands();
        return;
    }
}

bool PiconetBackend::write_fully(std::string_view line) {
    std::span<const std::uint8_t> rest{
        reinterpret_cast<const std::uint8_t*>(line.data()), line.size()};
    while (true) {
        const auto result = serial_->write(rest);
        if (result.error) {
            return false;
        }
        rest = rest.subspan(result.bytes);
        if (rest.empty()) {
            return true;
        }
        std::unique_lock<std::mutex> lock(tx_mutex_);
        if (tx_cv_.wait_for(lock, WRITE_RETRY_INTERVAL, [this] {
                return writer_stop_.load(std::memory_order_relaxed);
            })) {
            return false;
        }
    }
}

void PiconetBackend::enqueue_transmission(Command::Kind kind, std::string line,
                                          const NetworkFrame& frame) {
    Command command;
    command.kind = kind;
    command.line = std::move(line);
    command.handle = frame.handle;
    command.sequence = ++last_sequence_;
    if (trace_enabled()) {
        command.description = std::string(kind == Command::Kind::Broadcast ? "BCAST " : "TX ") +
                              describe_frame(frame, /*received=*/false);
    }
    enqueue_command(std::move(command));
}

void PiconetBackend::enqueue_command(Command command) {
    const auto now = piconet_trace::Clock::now();
    const auto sequence = command.sequence;
    const auto handle = command.handle;
    const std::string description = command.description;
    {
        std::lock_guard<std::mutex> lock(tx_mutex_);
        const bool room = command.kind == Command::Kind::Configure ||
                          commands_.size() < MAX_QUEUED_COMMANDS;
        if (!accepting_commands_ || !room) {
            if (trace_enabled()) {
                std::cerr << "PiconetBackend: command refused: "
                          << (accepting_commands_ ? "too many are waiting"
                                                  : "the serial port is closed")
                          << "\n";
                if (command.kind != Command::Kind::Configure) {
                    trace_tx(now, sequence, handle, "refused " + description);
                }
            }
            push_result_locked(command.kind, command.handle, false);
            return;
        }
        command.queued_at = std::chrono::steady_clock::now();
        commands_.push_back(std::move(command));
    }
    tx_cv_.notify_all();
    if (!description.empty()) {
        trace_tx(now, sequence, handle, "queued " + description);
    }
}

void PiconetBackend::fail_all_commands() {
    std::lock_guard<std::mutex> lock(tx_mutex_);
    accepting_commands_ = false;
    auto trace_abandoned = [](const auto& command) {
        if (trace_enabled() && command.kind != Command::Kind::Configure) {
            trace_tx(command.sequence, command.handle, "abandoned reason=port-closed");
        }
    };
    for (const auto& command : outstanding_) {
        trace_abandoned(command);
        push_result_locked(command.kind, command.handle, false);
    }
    outstanding_.clear();
    for (const auto& command : commands_) {
        trace_abandoned(command);
        push_result_locked(command.kind, command.handle, false);
    }
    commands_.clear();
}

void PiconetBackend::on_tx_result(piconet::TxResult result) {
    const auto now = piconet_trace::Clock::now();
    const bool delivered = result == piconet::TxResult::Ok;
    std::lock_guard<std::mutex> lock(tx_mutex_);
    if (outstanding_.empty()) {
        if (trace_enabled()) {
            std::cerr << "PiconetBackend: ignoring a TX_RESULT with nothing outstanding\n";
            piconet_trace::record(now, "tx unmatched-result result=" +
                                           std::string(piconet::to_string(result)));
        }
        return;
    }
    const bool late = has_timed_out(outstanding_.front().since);
    const auto answered = pop_outstanding_locked();
    if (trace_enabled()) {
        std::cerr << "PiconetBackend: "
                  << (answered.kind == Command::Kind::Broadcast ? "broadcast"
                                                                : "transmission")
                  << " " << answered.handle << " " << describe(delivered)
                  << (late ? ", reported too late" : "") << "\n";
        trace_tx(now, answered.sequence, answered.handle,
                 "result=" + std::string(piconet::to_string(result)) + (late ? " late" : ""));
    }
    push_result_locked(answered.kind, answered.handle, delivered && !late);
}

void PiconetBackend::on_received(const char* event, std::optional<NetworkFrame> frame) {
    const auto now = piconet_trace::Clock::now();
    std::string what;
    if (trace_enabled()) {
        what = std::string("rx ") + event + " " +
               (frame ? describe_frame(*frame, /*received=*/true) : "dropped=malformed");
    }
    if (frame && !rx_queue_.try_enqueue(std::move(*frame))) {
        what += " dropped=queue-full";
    }
    if (trace_enabled()) {
        piconet_trace::record(now, what);
    }
}

void PiconetBackend::push_result_locked(Command::Kind kind, std::uint32_t handle,
                                        bool delivered) {
    if (kind != Command::Kind::Transmit) {
        return;
    }
    NetworkFrame result;
    result.type = delivered ? FrameType::Ack : FrameType::Nack;
    result.handle = handle;
    results_.push_back(std::move(result));
    results_waiting_.store(true, std::memory_order_release);
}

PiconetBackend::Outstanding PiconetBackend::pop_outstanding_locked() {
    const Outstanding oldest = outstanding_.front();
    outstanding_.pop_front();
    if (!outstanding_.empty()) {
        outstanding_.front().since = std::chrono::steady_clock::now();
    }
    return oldest;
}

bool PiconetBackend::has_timed_out(std::chrono::steady_clock::time_point since) const {
    return std::chrono::steady_clock::now() - since > config_.result_timeout;
}

void PiconetBackend::reader_loop() {
    std::string line_buffer;
    std::array<std::uint8_t, 512> buf{};

    // Periodically check the device path still exists; USB hot-unplug
    // (yanking the cable mid-session) makes /dev/tty.usbmodem* disappear
    // but does not necessarily produce a read error if the firmware is
    // silent (e.g. SET_MODE STOP) and the read sits in select() with
    // nothing to do. The stat() poll catches that case; the read-error
    // branch below catches the case where a read was in flight when the
    // device went away. Both paths close the serial port so is_open()
    // and is_connected() flip to false promptly.
    auto last_stat = std::chrono::steady_clock::now();
    constexpr auto STAT_INTERVAL = std::chrono::seconds(1);

    while (!shutdown_.load(std::memory_order_relaxed)) {
        auto result = serial_->read({buf.data(), buf.size()});
        if (result.error) {
            // Serial closed or hangup -- could be intentional (close()
            // from emulation thread / destructor) or device hot-unplug.
            // Either way close the fd so is_open() reflects reality
            // promptly. close() is atomic and idempotent.
            if (trace_enabled()) {
                std::cerr << "PiconetBackend: read error on "
                          << config_.device_path
                          << " -- closing serial port\n";
            }
            serial_->close();
            fail_all_commands();
            // is_connected() just flipped to false; kick
            // WatchEconetStatus subscribers (sequence bump) and the
            // per-extension View stream (UI mark_dirty via the
            // callback). notify_state_changed() gates on shutdown_,
            // so the destructor's racing close() doesn't trigger a
            // pointless push.
            notify_state_changed();
            return;
        }
        if (result.would_block) {
            // Idle tick: if the device path has disappeared, treat as
            // hot-unplug. Two implementations share the same outer
            // shape (STAT_INTERVAL cadence, serial_->close() + async
            // callback on detection) but use platform-specific device-
            // existence checks.
            auto now = std::chrono::steady_clock::now();
            if (now - last_stat >= STAT_INTERVAL) {
                last_stat = now;
#ifdef _WIN32
                // Extract the "COMn" portion from the configured device
                // path. QueryDosDeviceW on the bare name returns the
                // backing device-object path (e.g. \Device\USBSER000)
                // while the USB-CDC adapter is plugged, and fails with
                // ERROR_FILE_NOT_FOUND once it is unplugged. Skip the
                // poll entirely for non-COM paths (named-pipe tests)
                // so they don't get falsely flagged as unplugged.
                std::string com_name;
                {
                    const std::string& path = config_.device_path;
                    std::string_view sv(path);
                    if (sv.size() >= 4 && sv[0] == '\\' && sv[1] == '\\' &&
                        (sv[2] == '.' || sv[2] == '?') && sv[3] == '\\') {
                        sv.remove_prefix(4);
                    }
                    bool looks_like_com = sv.size() >= 4 &&
                        (sv[0] == 'C' || sv[0] == 'c') &&
                        (sv[1] == 'O' || sv[1] == 'o') &&
                        (sv[2] == 'M' || sv[2] == 'm');
                    if (looks_like_com) {
                        std::size_t digits_begin = 3;
                        std::size_t digits_end = digits_begin;
                        while (digits_end < sv.size() &&
                               sv[digits_end] >= '0' && sv[digits_end] <= '9') {
                            ++digits_end;
                        }
                        if (digits_end > digits_begin &&
                            digits_end == sv.size()) {
                            com_name.assign(sv.data(), sv.size());
                        }
                    }
                }
                if (!com_name.empty()) {
                    std::wstring wide(com_name.size(), L'\0');
                    for (std::size_t i = 0; i < com_name.size(); ++i) {
                        wide[i] = static_cast<wchar_t>(com_name[i]);
                    }
                    std::array<wchar_t, MAX_PATH> target{};
                    DWORD got = ::QueryDosDeviceW(
                        wide.c_str(), target.data(),
                        static_cast<DWORD>(target.size()));
                    if (got == 0 && ::GetLastError() == ERROR_FILE_NOT_FOUND) {
                        if (trace_enabled()) {
                            std::cerr << "PiconetBackend: device path "
                                      << config_.device_path
                                      << " no longer resolves -- treating as hot-unplug\n";
                        }
                        serial_->close();
                        fail_all_commands();
                        notify_state_changed();
                        return;
                    }
                }
#else
                struct stat st;
                if (::stat(config_.device_path.c_str(), &st) != 0 &&
                    (errno == ENOENT || errno == ENODEV)) {
                    if (trace_enabled()) {
                        std::cerr << "PiconetBackend: device path "
                                  << config_.device_path
                                  << " no longer exists -- treating as hot-unplug\n";
                    }
                    serial_->close();
                    fail_all_commands();
                    notify_state_changed();
                    return;
                }
#endif
            }
            continue;
        }

        line_buffer.append(reinterpret_cast<const char*>(buf.data()), result.bytes);

        // Drain every complete line currently buffered. The firmware emits
        // events terminated by '\n'; we tolerate a trailing '\r' before it.
        while (true) {
            auto newline = line_buffer.find(piconet::EVENT_TERMINATOR);
            if (newline == std::string::npos) break;

            std::string_view line(line_buffer.data(), newline);
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }

            auto event = piconet::parse_event_line(line);
            std::visit([this](auto&& ev) {
                using T = std::decay_t<decltype(ev)>;
                if constexpr (std::is_same_v<T, piconet::RxTransmitEvent>) {
                    on_received("RX_TRANSMIT",
                                make_typed_frame(FrameType::Unicast, ev.scout, ev.data));
                } else if constexpr (std::is_same_v<T, piconet::RxImmediateEvent>) {
                    on_received("RX_IMMEDIATE",
                                make_typed_frame(FrameType::Immediate, ev.scout, ev.data));
                } else if constexpr (std::is_same_v<T, piconet::RxBroadcastEvent>) {
                    on_received("RX_BROADCAST", make_broadcast_frame(ev.data));
                } else if constexpr (std::is_same_v<T, piconet::TxResultEvent>) {
                    if (ev.result != piconet::TxResult::Ok && trace_enabled()) {
                        std::cerr << "PiconetBackend: TX failed: "
                                  << piconet::to_string(ev.result) << "\n";
                    }
                    on_tx_result(ev.result);
                } else if constexpr (std::is_same_v<T, piconet::ErrorEvent>) {
                    if (trace_enabled()) {
                        std::cerr << "PiconetBackend: device ERROR: " << ev.message << "\n";
                    }
                } else if constexpr (std::is_same_v<T, piconet::UnknownEvent>) {
                    if (trace_enabled()) {
                        std::cerr << "PiconetBackend: unknown event line: "
                                  << ev.raw_line << "\n";
                    }
                }
                // StatusEvent, ReplyResultEvent, MonitorEvent: nothing to
                // forward in phase 4. Status will inform diagnostics in
                // phase 5; the others have no consumer.
            }, event);

            line_buffer.erase(0, newline + 1);
        }
    }
}

void PiconetBackend::send_frame(const NetworkFrame& frame) {
    // Nothing here asks whether the port is open. enqueue_command() refuses a
    // transmission when it is not, and reports it as failed.
    switch (frame.type) {
        case FrameType::Unicast: {
            // FourWayHandshake packs nf.data as:
            //   [scout_extra_bytes (count = scout_payload_size(ctrl)), data_payload].
            // Piconet's TX command takes scout_extra and data as separate
            // base64 fields, so we split them here.
            const int extra_size =
                FourWayHandshake::scout_payload_size(frame.control_byte);
            std::span<const std::uint8_t> all{frame.data.data(), frame.data.size()};
            std::span<const std::uint8_t> scout_extra;
            std::span<const std::uint8_t> data = all;
            if (extra_size > 0 &&
                static_cast<std::size_t>(extra_size) <= all.size()) {
                scout_extra = all.subspan(0, extra_size);
                data = all.subspan(extra_size);
            } else if (extra_size > 0 && trace_enabled()) {
                std::cerr << "PiconetBackend: Unicast ctrl 0x" << std::hex
                          << static_cast<int>(frame.control_byte)
                          << " expects " << std::dec << extra_size
                          << " scout-extra bytes but data has only "
                          << all.size() << "; sending all as data field\n";
            }
            enqueue_transmission(Command::Kind::Transmit, piconet::format_tx(
                frame.dest_stn, frame.dest_net,
                static_cast<std::uint8_t>(frame.control_byte | WIRE_CTRL_HIGH_BIT),
                frame.port,
                data, scout_extra), frame);
            break;
        }

        case FrameType::Immediate: {
            // Immediates do not carry scout-extra (FourWayHandshake handles
            // ctrl 0x02-0x05 as Unicast scouts, not Immediates). Send via
            // TX with port=0 and an empty scout_extra field.
            enqueue_transmission(Command::Kind::Transmit, piconet::format_tx(
                frame.dest_stn, frame.dest_net,
                static_cast<std::uint8_t>(frame.control_byte | WIRE_CTRL_HIGH_BIT),
                /*port=*/0,
                std::span<const std::uint8_t>{frame.data.data(), frame.data.size()},
                {}), frame);
            break;
        }

        case FrameType::Broadcast: {
            // Piconet stamps the source station from its own SET_STATION value
            // and the dest is hardcoded 0xFF. The BCAST data field is the
            // bytes that come after the 4-byte address header on the wire,
            // i.e. [ctrl, port, payload...]. FourWayHandshake's nf.data
            // contains only the payload (ctrl/port are in the named fields),
            // so we prepend them here.
            // Size to the final length and fill by index (no realloc path for
            // GCC's optimiser to mis-analyse as -Wfree-nonheap-object).
            std::vector<std::uint8_t> wire_data(2 + frame.data.size());
            wire_data[0] = static_cast<std::uint8_t>(frame.control_byte | WIRE_CTRL_HIGH_BIT);
            wire_data[1] = frame.port;
            if (!frame.data.empty()) {
                std::memcpy(wire_data.data() + 2, frame.data.data(), frame.data.size());
            }
            enqueue_transmission(Command::Kind::Broadcast, piconet::format_bcast(wire_data),
                                 frame);
            break;
        }

        case FrameType::Ack:
            // The wire-level four-way handshake has already completed inside
            // Piconet's firmware before the host sees TX_RESULT. Synthesised
            // Acks from FourWayHandshake have nowhere to go.
            break;

        case FrameType::ImmReply:
            // Replies to inbound immediate operations cannot be delivered:
            // Piconet's firmware does not support host-driven in-handshake
            // replies (the REPLY path was abandoned upstream -- see
            // docs/discussion/piconet-feasibility.md, "Immediate Operations
            // Limitation"). Drop silently.
            if (trace_enabled()) {
                std::cerr << "PiconetBackend: dropping ImmReply (Piconet's "
                             "REPLY path is unsupported by firmware)\n";
            }
            break;

        case FrameType::Nack:
            // AUN-only; not used in practice.
            break;

        case FrameType::RawFrame:
            // FourWayHandshake should never hand a RawFrame to a backend
            // operating in aun_mode. Defensive drop.
            if (trace_enabled()) {
                std::cerr << "PiconetBackend: dropping unexpected RawFrame "
                             "(should not occur in aun_mode)\n";
            }
            break;
    }
}

std::optional<NetworkFrame> PiconetBackend::receive_frame() {
    // Serialise any user-initiated reopen with the emulation thread's
    // own reads of serial_. receive_frame() is the natural tick entry
    // point: the emulation thread is here every frame, never simultaneously
    // with send_frame(), and the reopen is a no-op on the common path.
    process_pending_reopen();

    NetworkFrame frame;
    if (results_waiting_.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(tx_mutex_);
        frame = std::move(results_.front());
        results_.pop_front();
        results_waiting_.store(!results_.empty(), std::memory_order_release);
        return frame;
    }
    if (rx_queue_.try_dequeue(frame)) {
        return frame;
    }
    return std::nullopt;
}

void PiconetBackend::on_station_id_changed(std::uint8_t new_station_id) {
    if (!is_serial_writable()) {
        return;
    }
    config_.initial_station = new_station_id;  // Keep config in sync for diagnostics.
    enqueue_command({Command::Kind::Configure, piconet::format_set_station(new_station_id)});
}

void PiconetBackend::set_mode(piconet::Mode mode) {
    {
        // Called on a gRPC thread, while the emulation thread may be
        // replacing serial_.
        std::lock_guard<std::mutex> lock(ui_mutex_);
        if (!is_serial_writable()) {
            return;
        }
    }
    enqueue_command({Command::Kind::Configure, piconet::format_set_mode(mode)});
    const piconet::Mode prev = current_mode_.exchange(mode, std::memory_order_acq_rel);
    // is_connected() flips when we cross the Listen boundary in either
    // direction, so WatchEconetStatus subscribers need to be kicked.
    // Transitions between two non-Listen modes (Stop <-> Monitor) leave
    // is_connected() unchanged.
    if ((prev == piconet::Mode::Listen) != (mode == piconet::Mode::Listen)) {
        bump_backend_status_sequence();
    }
}

void PiconetBackend::request_reopen(std::string new_path,
                                    piconet::Mode target_mode) {
    if (!serial_factory_) {
        // Backend was constructed without a factory (typically a test
        // that doesn't exercise reopen). Silently drop -- the UI layer
        // gates the edit affordance, so production never lands here.
        return;
    }
    auto* next = new PendingReopen{std::move(new_path), target_mode};
    auto* old = pending_reopen_.exchange(next, std::memory_order_acq_rel);
    delete old;  // Coalesce: a stale request the emulation thread hasn't
                 // consumed is superseded by the newer one.
}

void PiconetBackend::process_pending_reopen() {
    auto pending = take_pending_reopen();
    if (!pending || !serial_factory_) {
        return;
    }

    tear_down_active_serial();

    {
        std::lock_guard<std::mutex> lock(ui_mutex_);
        config_.device_path = pending->path;
    }
    auto fresh = serial_factory_(pending->path);
    if (!fresh || !fresh->is_open()) {
        install_failed_serial(std::move(fresh));
    } else {
        install_open_serial(std::move(fresh), pending->target_mode);
    }
    notify_state_changed();
}

std::optional<PiconetBackend::PendingReopen>
PiconetBackend::take_pending_reopen() {
    PendingReopen* pending =
        pending_reopen_.exchange(nullptr, std::memory_order_acq_rel);
    if (!pending) {
        return std::nullopt;
    }
    PendingReopen out = std::move(*pending);
    delete pending;
    return out;
}

void PiconetBackend::tear_down_active_serial() {
    stop_io_threads();
    fail_all_commands();
}

void PiconetBackend::install_failed_serial(
    std::unique_ptr<piconet::SerialPort> fresh) {
    std::string why;
    if (fresh) {
        auto why_view = fresh->open_error();
        why = why_view.empty() ? std::string("unknown error")
                               : std::string(why_view);
    } else {
        why = "serial factory returned null";
    }
    {
        std::lock_guard<std::mutex> lock(ui_mutex_);
        open_error_message_ = std::move(why);
        serial_ = std::move(fresh);
    }
    current_mode_.store(piconet::Mode::Stop, std::memory_order_release);
}

void PiconetBackend::install_open_serial(
    std::unique_ptr<piconet::SerialPort> fresh, piconet::Mode target_mode) {
    {
        std::lock_guard<std::mutex> lock(ui_mutex_);
        open_error_message_.clear();
        serial_ = std::move(fresh);
    }

    // A manual device-path re-point lands in Stop: the user is re-pointing
    // a disabled adapter and Enable is a deliberate next step. A discovery
    // Retry passes Listen so the station comes up live in the one action.
    //
    // shutdown_ is not touched by tear_down_active_serial (that
    // sequence drives the reader out via read-error, not via the
    // shutdown flag) but reset defensively before spawning fresh threads.
    shutdown_.store(false, std::memory_order_relaxed);
    start_io_threads();
    enqueue_command({Command::Kind::Configure,
                     piconet::format_set_station(config_.initial_station)});
    enqueue_command({Command::Kind::Configure,
                     piconet::format_set_mode(target_mode)});
    current_mode_.store(target_mode, std::memory_order_release);
}

PiconetBackend::UiSnapshot PiconetBackend::ui_snapshot() const {
    UiSnapshot snap;
    {
        std::lock_guard<std::mutex> lock(ui_mutex_);
        snap.device_path = config_.device_path;
        snap.serial_open = serial_ && serial_->is_open();
        snap.open_error_message = open_error_message_;
    }
    snap.listening =
        current_mode_.load(std::memory_order_acquire) == piconet::Mode::Listen;
    return snap;
}

void PiconetBackend::notify_state_changed() {
    if (shutdown_.load(std::memory_order_relaxed)) {
        return;
    }
    bump_backend_status_sequence();
    if (on_async_state_change_) {
        on_async_state_change_();
    }
}

}  // namespace beebium
