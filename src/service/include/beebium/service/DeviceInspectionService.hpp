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

#ifndef BEEBIUM_SERVICE_DEVICE_INSPECTION_SERVICE_HPP
#define BEEBIUM_SERVICE_DEVICE_INSPECTION_SERVICE_HPP

#include "debugger.grpc.pb.h"
#include <beebium/Saa5050.hpp>
#include <beebium/devices/Mc146818Rtc.hpp>
#include <beebium/devices/Upd7002.hpp>
#include <beebium/tube/TubeConcepts.hpp>
#include <beebium/tube/TubeSocket.hpp>
#include <beebium/tube/TubeInspection.hpp>
#include <grpcpp/grpcpp.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

namespace beebium::service {

// Helper function to fill ViaState from a Via6522 instance
template<typename ViaType>
void fill_via_state(ViaType& via, ViaState* response) {
    const auto& state = via.state();

    // Port state
    response->set_ora(state.port_a.or_);
    response->set_orb(state.port_b.or_);
    response->set_ddra(state.port_a.ddr);
    response->set_ddrb(state.port_b.ddr);

    // Computed input values (port pins masked by DDR for inputs)
    response->set_ira(state.port_a.p & ~state.port_a.ddr);
    response->set_irb(state.port_b.p & ~state.port_b.ddr);

    // Timer 1 - use effective value for accurate counter
    response->set_t1c(via.effective_t1());
    response->set_t1l((static_cast<uint16_t>(state.t1lh) << 8) | state.t1ll);

    // Timer 2 - use effective value for accurate counter
    response->set_t2c(via.effective_t2());
    response->set_t2l(state.t2ll);  // Only low byte is latched

    // Control registers
    response->set_acr(state.acr.value);
    response->set_pcr(state.pcr.value);
    response->set_sr(state.sr);

    // Interrupt registers
    response->set_ifr(state.ifr.value);
    response->set_ier(state.ier.value);

    // Internal state
    response->set_t1_pending(state.t1_pending);
    response->set_t2_pending(state.t2_pending);
    response->set_t1_pb7(state.t1_pb7);

    // Control lines
    response->set_ca1(state.port_a.c1 != 0);
    response->set_ca2(state.port_a.c2 != 0);
    response->set_cb1(state.port_b.c1 != 0);
    response->set_cb2(state.port_b.c2 != 0);
}

// Convert the core trace configuration to and from its protobuf form. The
// proto carries one mute flag per register and direction; the core mask is
// indexed [register-1][direction], direction 0 = H-to-P, 1 = P-to-H.
inline void fill_trace_config_proto(const TubeInspection::TraceConfig& config,
                                    TubeTraceConfig* out) {
    out->set_mute_r1_h2p(config.mute[0][0]);
    out->set_mute_r1_p2h(config.mute[0][1]);
    out->set_mute_r2_h2p(config.mute[1][0]);
    out->set_mute_r2_p2h(config.mute[1][1]);
    out->set_mute_r3_h2p(config.mute[2][0]);
    out->set_mute_r3_p2h(config.mute[2][1]);
    out->set_mute_r4_h2p(config.mute[3][0]);
    out->set_mute_r4_p2h(config.mute[3][1]);
}

inline TubeInspection::TraceConfig trace_config_from_proto(const TubeTraceConfig& in) {
    TubeInspection::TraceConfig config;
    config.mute[0][0] = in.mute_r1_h2p();
    config.mute[0][1] = in.mute_r1_p2h();
    config.mute[1][0] = in.mute_r2_h2p();
    config.mute[1][1] = in.mute_r2_p2h();
    config.mute[2][0] = in.mute_r3_h2p();
    config.mute[2][1] = in.mute_r3_p2h();
    config.mute[3][0] = in.mute_r4_h2p();
    config.mute[3][1] = in.mute_r4_p2h();
    return config;
}

// Helper to fill TubeState from a Tube ULA's read-only diagnostic surface.
// Works for the socket's own in-process ULA and for a coprocessor extension's
// installed backend alike, so GetTubeState output is identical for both.
inline void fill_tube_state_from_inspection(const TubeInspection& ula, TubeState* response) {
    uint8_t flags = ula.control_flags();

    // Control flags.
    auto* cf = response->mutable_control_flags();
    cf->set_q((flags & TubeInspection::FLAG_Q) != 0);
    cf->set_i((flags & TubeInspection::FLAG_I) != 0);
    cf->set_j((flags & TubeInspection::FLAG_J) != 0);
    cf->set_m((flags & TubeInspection::FLAG_M) != 0);
    cf->set_v((flags & TubeInspection::FLAG_V) != 0);
    cf->set_p((flags & TubeInspection::FLAG_P) != 0);

    uint8_t threshold = (flags & TubeInspection::FLAG_V) ? 2 : 1;

    // R1 H-to-P latch: peek data register (offset 1 from coprocessor perspective).
    auto* r1_h2p = response->mutable_r1_h2p();
    r1_h2p->set_value(ula.coprocessor_peek(1));
    // Data available = coprocessor can read from H-to-P
    r1_h2p->set_data_available((ula.coprocessor_peek(0) & TubeInspection::DATA_AVAILABLE) != 0);

    // R1 P-to-H FIFO: snapshot all queued bytes, head to tail.
    auto* r1_p2h = response->mutable_r1_p2h();
    uint8_t r1_fifo[24];
    size_t r1_count = ula.fifo_snapshot(TubeInspection::Fifo::R1_P2H, r1_fifo, sizeof(r1_fifo));
    size_t r1_written = std::min(r1_count, sizeof(r1_fifo));
    r1_p2h->set_count(static_cast<uint32_t>(r1_count));
    r1_p2h->set_data(std::string(reinterpret_cast<const char*>(r1_fifo), r1_written));
    r1_p2h->set_data_available(r1_count > 0);

    // R2 H-to-P latch.
    auto* r2_h2p = response->mutable_r2_h2p();
    r2_h2p->set_value(ula.coprocessor_peek(3));
    r2_h2p->set_data_available((ula.coprocessor_peek(2) & TubeInspection::DATA_AVAILABLE) != 0);

    // R2 P-to-H latch.
    auto* r2_p2h = response->mutable_r2_p2h();
    r2_p2h->set_value(ula.host_peek(3));
    r2_p2h->set_data_available((ula.host_peek(2) & TubeInspection::DATA_AVAILABLE) != 0);

    // R3 H-to-P register.
    auto* r3_h2p = response->mutable_r3_h2p();
    r3_h2p->set_threshold(threshold);
    uint8_t coprocessor_r3_status = ula.coprocessor_peek(4);
    bool h2p_has_data = (coprocessor_r3_status & TubeInspection::DATA_AVAILABLE) != 0;
    r3_h2p->set_pending(h2p_has_data);
    uint8_t r3_h2p_fifo[2];
    size_t r3_h2p_count = ula.fifo_snapshot(TubeInspection::Fifo::R3_H2P, r3_h2p_fifo, sizeof(r3_h2p_fifo));
    r3_h2p->set_count(static_cast<uint32_t>(r3_h2p_count));
    r3_h2p->set_data(std::string(reinterpret_cast<const char*>(r3_h2p_fifo),
                                 std::min(r3_h2p_count, sizeof(r3_h2p_fifo))));

    // R3 P-to-H register.
    auto* r3_p2h = response->mutable_r3_p2h();
    r3_p2h->set_threshold(threshold);
    uint8_t host_r3_status = ula.host_peek(4);
    bool p2h_has_data = (host_r3_status & TubeInspection::DATA_AVAILABLE) != 0;
    r3_p2h->set_pending(p2h_has_data);
    uint8_t p2h_head = ula.host_peek(5);
    r3_p2h->set_count(p2h_has_data ? 1 : 0);  // Minimum visible count
    if (p2h_has_data) {
        r3_p2h->set_data(std::string(1, static_cast<char>(p2h_head)));
    }

    // R4 H-to-P latch.
    auto* r4_h2p = response->mutable_r4_h2p();
    r4_h2p->set_value(ula.coprocessor_peek(7));
    r4_h2p->set_data_available((ula.coprocessor_peek(6) & TubeInspection::DATA_AVAILABLE) != 0);

    // R4 P-to-H latch.
    auto* r4_p2h = response->mutable_r4_p2h();
    r4_p2h->set_value(ula.host_peek(7));
    r4_p2h->set_data_available((ula.host_peek(6) & TubeInspection::DATA_AVAILABLE) != 0);

    // Host status registers.
    auto* hs = response->mutable_host_status();
    hs->set_r1_status(ula.host_peek(0));
    hs->set_r2_status(ula.host_peek(2));
    hs->set_r3_status(ula.host_peek(4));
    hs->set_r4_status(ula.host_peek(6));

    // Coprocessor status registers.
    auto* ps = response->mutable_coprocessor_status();
    ps->set_r1_status(ula.coprocessor_peek(0));
    ps->set_r2_status(ula.coprocessor_peek(2));
    ps->set_r3_status(ula.coprocessor_peek(4));
    ps->set_r4_status(ula.coprocessor_peek(6));

    // Interrupts.
    auto* irq = response->mutable_interrupts();
    irq->set_hirq(ula.hirq());
    irq->set_pirq(ula.pirq());
    irq->set_pnmi_level(ula.pnmi());
    irq->set_pnmi_edge(ula.pnmi());

    // Transfer counters.
    auto& c = ula.counters();
    auto* tc = response->mutable_counters();
    tc->set_r1_h2p_writes(c.r1_h2p_writes);
    tc->set_r1_h2p_reads(c.r1_h2p_reads);
    tc->set_r2_h2p_writes(c.r2_h2p_writes);
    tc->set_r2_h2p_reads(c.r2_h2p_reads);
    tc->set_r3_h2p_writes(c.r3_h2p_writes);
    tc->set_r3_h2p_reads(c.r3_h2p_reads);
    tc->set_r4_h2p_writes(c.r4_h2p_writes);
    tc->set_r4_h2p_reads(c.r4_h2p_reads);
    tc->set_r1_p2h_writes(c.r1_p2h_writes);
    tc->set_r1_p2h_reads(c.r1_p2h_reads);
    tc->set_r2_p2h_writes(c.r2_p2h_writes);
    tc->set_r2_p2h_reads(c.r2_p2h_reads);
    tc->set_r3_p2h_writes(c.r3_p2h_writes);
    tc->set_r3_p2h_reads(c.r3_p2h_reads);
    tc->set_r4_p2h_writes(c.r4_p2h_writes);
    tc->set_r4_p2h_reads(c.r4_p2h_reads);

    // Protocol trace.
    {
        std::array<TubeInspection::TraceEntry, TubeInspection::TRACE_SIZE> buf;
        size_t count = ula.trace_snapshot(buf.data(), buf.size());
        for (size_t i = 0; i < count; ++i) {
            auto* entry = response->add_trace();
            entry->set_tag(buf[i].tag);
            entry->set_value(buf[i].value);
        }
        response->set_trace_total_count(ula.trace_count());
    }

    fill_trace_config_proto(ula.trace_config(), response->mutable_trace_config());

    response->set_enabled(true);
}

// gRPC service implementation for DeviceInspection.
// Provides access to BBC Micro device state (VIAs, CRTC, Video ULA, etc.).
// Only meaningful on the host; coprocessor has no BBC Micro devices.
template<typename MachineType>
class DeviceInspectionServiceImpl final : public DeviceInspection::Service {
public:
    explicit DeviceInspectionServiceImpl(MachineType& machine)
        : machine_(machine) {}

    ~DeviceInspectionServiceImpl() override = default;

    DeviceInspectionServiceImpl(const DeviceInspectionServiceImpl&) = delete;
    DeviceInspectionServiceImpl& operator=(const DeviceInspectionServiceImpl&) = delete;

    grpc::Status GetSystemViaState(
        grpc::ServerContext* /*context*/,
        const GetSystemViaStateRequest* /*request*/,
        ViaState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // The emulation thread ticks the VIA every cycle; snapshot it with that
        // thread halted so the fields cannot tear (see docs/emulation-thread-
        // ownership.md). Cheap: a register snapshot, well under a host cycle.
        machine_.with_emulation_paused([&] {
            fill_via_state(machine_.memory().system_via, response);
        });
        return grpc::Status::OK;
    }

    grpc::Status GetUserViaState(
        grpc::ServerContext* /*context*/,
        const GetUserViaStateRequest* /*request*/,
        ViaState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        machine_.with_emulation_paused([&] {
            fill_via_state(machine_.memory().user_via, response);
        });
        return grpc::Status::OK;
    }

    grpc::Status GetCrtcState(
        grpc::ServerContext* /*context*/,
        const GetCrtcStateRequest* /*request*/,
        CrtcState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        // Snapshot the CRTC (advanced every video cycle) with the emulation
        // thread halted, so the register set and the timing counters agree.
        machine_.with_emulation_paused([&] {
            auto& crtc = machine_.memory().crtc;

            // All 18 registers (R0-R17)
            for (int i = 0; i < 18; ++i) {
                response->add_registers(crtc.reg(static_cast<uint8_t>(i)));
            }

            // Current timing state
            response->set_address_register(crtc.address_register());
            response->set_column(crtc.column());
            response->set_row(crtc.row());
            response->set_raster(crtc.raster());
            response->set_char_addr(crtc.address());

            // Computed values
            response->set_screen_start(crtc.screen_start());
            response->set_cursor_position(crtc.cursor_position());

            // Sync and display state
            response->set_in_hsync(crtc.in_hsync());
            response->set_in_vsync(crtc.in_vsync());
            response->set_display_enabled(crtc.display_enabled());

            // Beam position within the field
            const auto& video = machine_.video_binding();
            response->set_odd_field(video.field_odd());
            response->set_cycles_since_vsync(machine_.cycle_count() - video.last_vsync_cycle());
            response->set_field(video.field_count());
        });

        return grpc::Status::OK;
    }

    grpc::Status GetVideoUlaState(
        grpc::ServerContext* /*context*/,
        const GetVideoUlaStateRequest* /*request*/,
        VideoUlaState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        machine_.with_emulation_paused([&] {
            auto& ula = machine_.memory().video_ula;

            // Control register
            response->set_control(ula.control());

            // Palette (16 entries, logical -> physical)
            for (int i = 0; i < 16; ++i) {
                response->add_palette(ula.palette(static_cast<uint8_t>(i)));
            }
        });

        return grpc::Status::OK;
    }

    grpc::Status GetSaa5050State(
        grpc::ServerContext* /*context*/,
        const GetSaa5050StateRequest* /*request*/,
        Saa5050State* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        machine_.with_emulation_paused([&] {
            const auto& chip = machine_.memory().saa5050;
            auto character_set = [](TeletextCharset charset) {
                switch (charset) {
                case TeletextCharset::ContiguousGraphics:
                    return SAA5050_CHARACTER_SET_CONTIGUOUS_GRAPHICS;
                case TeletextCharset::SeparatedGraphics:
                    return SAA5050_CHARACTER_SET_SEPARATED_GRAPHICS;
                case TeletextCharset::Alpha:
                    break;
                }
                return SAA5050_CHARACTER_SET_ALPHA;
            };
            response->set_line(chip.line());
            response->set_crs(chip.crs());
            response->set_glyph_line(chip.glyph_line());
            response->set_flash_field(chip.flash_field());
            response->set_flash_visible(chip.flash_visible());
            response->set_foreground(chip.foreground());
            response->set_background(chip.background());
            response->set_character_set(character_set(chip.charset()));
            response->set_graphics_character_set(character_set(chip.graphics_charset()));
            response->set_text_hidden_by_flash(chip.text_hidden_by_flash());
            response->set_conceal(chip.conceal());
            response->set_hold(chip.hold());
            response->set_held_character(chip.held_character());
            response->set_double_height(chip.double_height());
            response->set_row_has_double_height(chip.row_has_double_height());
            response->set_double_height_bottom_half(chip.double_height_bottom_half());
        });

        return grpc::Status::OK;
    }

    grpc::Status GetAddressableLatchState(
        grpc::ServerContext* /*context*/,
        const GetAddressableLatchStateRequest* /*request*/,
        AddressableLatchState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        machine_.with_emulation_paused([&] {
            auto& latch = machine_.memory().addressable_latch;

            // Raw 8-bit value
            response->set_value(latch.value);

            // Decoded fields
            response->set_screen_base(latch.screen_base());
            response->set_sound_write_enable(latch.sound_write_enabled());
            response->set_speech_read((latch.value & 0x02) == 0);  // Bit 1, active low
            response->set_speech_write((latch.value & 0x04) == 0);  // Bit 2, active low
            response->set_keyboard_write(latch.keyboard_enabled());
            response->set_caps_lock_led(latch.caps_lock_led());
            response->set_shift_lock_led(latch.shift_lock_led());
        });

        return grpc::Status::OK;
    }

    grpc::Status GetSoundGeneratorState(
        grpc::ServerContext* /*context*/,
        const GetSoundGeneratorStateRequest* /*request*/,
        SoundGeneratorState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        machine_.with_emulation_paused([&] {
            auto& chip = machine_.memory().sound_chip;

            // Always return chip-native ordering: Tone0, Tone1, Tone2, Noise
            // MOS channel mapping is a client-side concern

            // Tone channels (indices 0, 1, 2)
            for (int i = 0; i < 3; ++i) {
                auto tone = chip.get_tone_channel_state(static_cast<size_t>(i));
                auto* channel = response->add_channels();

                channel->set_channel_id(static_cast<uint32_t>(i));
                channel->set_channel_name("Tone" + std::to_string(i));
                channel->set_frequency_divider(tone.frequency);
                channel->set_counter(tone.counter);
                channel->set_output_bit(tone.output_bit);
                channel->set_volume(tone.volume);
                channel->set_frequency_hz(tone.frequency_hz);
            }

            // Noise channel (index 3)
            auto noise = chip.get_noise_channel_state();
            auto* noise_channel = response->add_channels();

            noise_channel->set_channel_id(3);
            noise_channel->set_channel_name("Noise");
            noise_channel->set_noise_rate(noise.rate_select);
            noise_channel->set_white_noise(noise.white_mode);
            noise_channel->set_lfsr_state(noise.lfsr);
            noise_channel->set_volume(noise.volume);
            noise_channel->set_frequency_hz(noise.rate_hz);

            // Latched register
            response->set_latched_register(chip.latched_register());
        });

        return grpc::Status::OK;
    }

    grpc::Status GetRealTimeClockState(
        grpc::ServerContext* /*context*/,
        const GetRealTimeClockStateRequest* /*request*/,
        RealTimeClockState* response) override
    {
        if constexpr (requires { machine_.memory().rtc.peek_register(uint8_t{0}); }) {
            std::lock_guard<std::mutex> lock(mutex_);
            // The clock is written on the emulation thread; read it whole.
            machine_.with_emulation_paused([&] {
                const auto& rtc = machine_.memory().rtc;
                std::string registers(Mc146818Rtc::REGISTER_COUNT, '\0');
                for (uint8_t reg = 0; reg < Mc146818Rtc::REGISTER_COUNT; ++reg) {
                    registers[reg] = static_cast<char>(rtc.peek_register(reg));
                }
                response->set_present(true);
                response->set_chip("CDP6818");
                response->set_registers(std::move(registers));
                response->set_address_register(rtc.address());
            });
        } else {
            response->set_present(false);
        }
        return grpc::Status::OK;
    }

    grpc::Status GetAnalogueConverterState(
        grpc::ServerContext* /*context*/,
        const GetAnalogueConverterStateRequest* /*request*/,
        AnalogueConverterState* response) override
    {
        if constexpr (requires { machine_.memory().analogue_converter(); }) {
            std::lock_guard<std::mutex> lock(mutex_);
            // The converter is written on the emulation thread; read it whole.
            machine_.with_emulation_paused([&] {
                const Upd7002& adc = std::as_const(machine_.memory()).analogue_converter();
                response->set_present(true);
                response->set_chip("uPD7002");
                response->set_status(adc.status());
                response->set_result(adc.result());
                response->set_channel(static_cast<uint32_t>(adc.channel()));
                response->set_twelve_bit(adc.twelve_bit());
                response->set_flag(adc.flag());
                response->set_busy(adc.busy());
                response->set_eoc_level(adc.eoc_level());
                response->set_clocks_remaining(adc.clocks_remaining());
                for (int channel = 0; channel < Upd7002::CHANNEL_COUNT; ++channel) {
                    response->add_input_levels(adc.input_level(channel));
                }
            });
        } else {
            response->set_present(false);
        }
        return grpc::Status::OK;
    }

    grpc::Status GetTubeState(
        grpc::ServerContext* /*context*/,
        const GetTubeStateRequest* /*request*/,
        TubeState* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        // Halt the emulation thread across the whole snapshot: the Tube ULA's
        // registers, counters and protocol-trace ring (up to 1024 entries) are
        // written on that thread on every Tube access, so an unsynchronised
        // read tears both the ring's index math and its bytes.
        machine_.with_emulation_paused([&] {
            auto& tube = fitted_tube_socket(machine_.memory());

            if (!tube.enabled()) {
                response->set_enabled(false);
                return;
            }

            // Full state from the backend's diagnostic surface, whether that is
            // the socket's own in-process ULA or a coprocessor extension's
            // installed backend.
            if (const auto* insp = tube.tube_inspection()) {
                fill_tube_state_from_inspection(*insp, response);
                return;
            }

            // Backend offers no inspection surface.
            response->set_enabled(true);
        });

        return grpc::Status::OK;
    }

    grpc::Status SetTubeTraceConfig(
        grpc::ServerContext* /*context*/,
        const SetTubeTraceConfigRequest* request,
        SetTubeTraceConfigResponse* response) override
    {
        std::lock_guard<std::mutex> lock(mutex_);

        // The trace mask is read on the emulation thread for every Tube access,
        // so apply it with that thread paused, like the other inspection writes.
        machine_.with_emulation_paused([&] {
            auto& tube = fitted_tube_socket(machine_.memory());
            if (!tube.enabled()) {
                response->set_enabled(false);
                return;
            }
            tube.set_tube_trace_config(trace_config_from_proto(request->config()));
            response->set_enabled(true);
            if (const auto* insp = tube.tube_inspection()) {
                fill_trace_config_proto(insp->trace_config(), response->mutable_config());
            }
        });

        return grpc::Status::OK;
    }

private:
    MachineType& machine_;
    std::mutex mutex_;
};

} // namespace beebium::service

#endif // BEEBIUM_SERVICE_DEVICE_INSPECTION_SERVICE_HPP
