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

#pragma once

#include "beebium/FilterSnap.hpp"

#include <cstdint>
#include <cstddef>

namespace beebium {

// Forward declarations
class AudioBuffer;
class AudioFrameAssembler;

// SN76489 Programmable Sound Generator
//
// This chip provides 3 tone generators + 1 noise generator, mixed to single output.
// On the BBC Micro:
// - Input clock: 4 MHz
// - Internal clock: 250 kHz (4 MHz ÷ 16)
// - Interface: Write-only via System VIA Port A (gated by addressable latch bit 0)
//
// Register protocol:
// - Latch byte (bit 7 = 1): %1cctdddd  (cct = channel/type select, dddd = data low 4 bits)
// - Data byte  (bit 7 = 0): %0DDDDDD   (DDDDDD = data high 6 bits for tone registers)
//
// Registers:
//   0: Tone 0 frequency (10-bit)
//   1: Tone 0 volume (4-bit, inverted: 0=max, 15=silent)
//   2: Tone 1 frequency
//   3: Tone 1 volume
//   4: Tone 2 frequency
//   5: Tone 2 volume
//   6: Noise control (2-bit rate + mode)
//   7: Noise volume
//
// Frequency calculation: f_out = f_clock / (32 × N)
//   where N is 10-bit divider value (1-1023), N=0 treated as 1024
//
// Volume: 4-bit logarithmic attenuation, ~2 dB per step
//
class Sn76489 {
public:
    // Full-scale of one emitted channel: the sample value when the flip-flop is
    // high at maximum volume. The output is unipolar (0 = silence), so a single
    // channel's full swing is FULL_SCALE. It sits well below the int16 range so
    // the anti-alias filter's step overshoot (up to ~11%) and sums of the three
    // tone channels stay within range. DC removal is the consumer's job.
    static constexpr int32_t FULL_SCALE = 16384;

    // Constructor: clock_hz = input clock rate (e.g., 4000000 for 4 MHz)
    //             sample_rate = output sample rate (e.g., 48000)
    //             snap_threshold = the magnitude below which the anti-alias
    //               filter's state is snapped to exact zero (FilterSnap.hpp);
    //               zero turns the snap off, for comparison in tests
    explicit Sn76489(uint32_t clock_hz, uint32_t sample_rate,
                     double snap_threshold = FILTER_SNAP_THRESHOLD);

    // Hardware write interface (called when addressable latch enables sound writes)
    void write(uint8_t data);

    // Emulator clock advance - called at 2 MHz (CPU clock rate)
    //
    // The real hardware receives 4 MHz from the Video ULA and divides by 16
    // internally to get 250 kHz. The emulator achieves the same 250 kHz by
    // being called at 2 MHz and using a phase accumulator to divide by 8.
    //
    // Generates samples at 48 kHz via sample accumulator, each completing a
    // frame in the assembler (fields 0 and 1).
    void tick(AudioFrameAssembler& frames);

    // As above, pushing frames straight to a buffer with fields 2 and 3
    // silent.
    void tick(AudioBuffer& buffer);

    // Reset to power-on state
    void reset();

    // --- Introspection interface for debugging/gRPC ---

    struct ToneChannelState {
        uint16_t frequency;      // 10-bit divider value (0-1023)
        uint16_t counter;        // Current countdown value
        bool output_bit;         // Square wave polarity (0 or 1)
        uint8_t volume;          // 4-bit attenuation (0=max, 15=silent)
        float frequency_hz;      // Computed output frequency
        int8_t amplitude;        // Current 8-bit signed amplitude (-127 to +127)

        // DC bias metadata for accurate analog reconstruction
        // Reference: scarybeastsecurity.blogspot.com/2020/06/sampled-sound-1980s-style
        float dc_bias_v;         // Mid-point voltage for current volume setting
        float peak_v;            // Voltage when output_bit=1
        float trough_v;          // Voltage when output_bit=0
    };

    struct NoiseChannelState {
        uint8_t rate_select;     // 2-bit rate: 0=N/512, 1=N/1024, 2=N/2048, 3=Tone2
        bool white_mode;         // true=white noise, false=periodic
        uint16_t lfsr;           // 15-bit LFSR state
        uint8_t volume;          // 4-bit attenuation
        float rate_hz;           // Computed noise update rate
        int8_t amplitude;        // Current 8-bit signed amplitude

        // DC bias metadata for accurate analog reconstruction
        float dc_bias_v;         // Mid-point voltage for current volume setting
        float peak_v;            // Voltage when output_bit=1
        float trough_v;          // Voltage when output_bit=0
    };

    ToneChannelState get_tone_channel_state(size_t channel) const;
    NoiseChannelState get_noise_channel_state() const;

    // Compute DC bias and voltage levels for a given volume setting
    // This is public to allow tests to verify the computation directly
    static void compute_voltage_levels(uint8_t volume, float& dc_bias,
                                       float& peak, float& trough);

    // Query current latched register
    uint8_t latched_register() const { return latched_reg_; }

    // Debug: trace recent writes to the chip
    static constexpr size_t WRITE_TRACE_SIZE = 64;
    struct WriteTraceEntry {
        uint8_t data;
        bool is_latch;     // true if this was a latch byte (bit 7 set)
        uint8_t reg_type;  // channel_type for latch bytes
    };
    const WriteTraceEntry* get_write_trace() const { return write_trace_; }
    size_t get_write_trace_count() const { return write_trace_count_; }
    void clear_write_trace() { write_trace_count_ = 0; }

    // True when channel c's low-pass holds no signal: every history value is
    // exact zero, as it is from reset and again shortly after the channel
    // falls silent. A channel at rest fed zero is not filtered at all.
    bool filter_at_rest(int channel) const {
        for (int s = 0; s < kFilterStages; ++s) {
            if (lp_x1_[channel][s] != 0.0 || lp_x2_[channel][s] != 0.0 ||
                lp_y1_[channel][s] != 0.0 || lp_y2_[channel][s] != 0.0) {
                return false;
            }
        }
        return true;
    }

private:
    // --- Internal state ---

    struct ToneChannel {
        uint16_t frequency;      // 10-bit divider value (0-1023)
        uint16_t counter;        // Down-counter, reloads from frequency
        bool output_bit;         // Square wave flip-flop
        uint8_t volume;          // 4-bit attenuation (0-15)
    };

    struct NoiseChannel {
        uint8_t rate_select;     // 2-bit rate select (0-3)
        bool white_mode;         // true=white, false=periodic
        uint16_t lfsr;           // 15-bit linear feedback shift register
        uint8_t volume;          // 4-bit attenuation (0-15)
        uint16_t counter;        // Down-counter for noise rate
        bool output_bit;         // Current noise output
    };

    ToneChannel tone_[3];        // 3 tone generators
    NoiseChannel noise_;         // Noise generator
    uint8_t latched_reg_;        // Last latched register (0-7)

    // --- Timing accumulators ---
    //
    // Real hardware: 4 MHz input clock ÷16 = 250 kHz internal
    // Emulator: tick() called at 2 MHz (CPU rate), phase accumulator ÷8 = 250 kHz

    uint64_t phase_accumulator_;
    uint64_t phase_increment_;   // (2^32) / 8 for emulator's 2MHz→250kHz

    uint32_t clock_hz_;
    uint32_t sample_rate_;
    double snap_threshold_;

    // --- Anti-alias low-pass and decimation ---
    //
    // Each of the four channels is generated at the internal rate (clock/16),
    // low-passed, then decimated to the output sample rate by fractional
    // averaging. Point sampling would fold the ultrasonic carrier and the
    // sample-update images back into the audible band; the low-pass removes them
    // first. The filter is two cascaded second-order Butterworth low-pass
    // sections (a 4th-order response), designed by the bilinear transform for
    // the actual internal and output rates, so no coefficients are hard-coded.

    static constexpr int kAudioChannels = 4;  // tone 0-2 + noise
    static constexpr int kFilterStages = 2;   // cascaded biquads -> 4th order

    // Per-volume unipolar high level at the emitted full scale, computed from the
    // -2 dB/step law: level_table_[v] = FULL_SCALE * 10^(-0.1 v), 0 at v = 15.
    double level_table_[16];

    // Biquad low-pass coefficients (Direct Form I), shared by all channels.
    double lp_b0_, lp_b1_, lp_b2_, lp_a1_, lp_a2_;
    // Per-channel, per-stage history.
    double lp_x1_[kAudioChannels][kFilterStages];
    double lp_x2_[kAudioChannels][kFilterStages];
    double lp_y1_[kAudioChannels][kFilterStages];
    double lp_y2_[kAudioChannels][kFilterStages];
    // Fractional-average decimation state (shared count, per-channel accumulator).
    double decim_acc_[kAudioChannels];
    double decim_count_;
    double decim_ratio_;

    // Compute the shared low-pass coefficients and decimation ratio from the
    // configured clock and output rates.
    void configure_resampler();
    // Run channel c's cascaded low-pass over one internal-rate sample.
    double apply_lowpass(int channel, double x);

    // --- Helper methods ---

    // Update chip state at 250 kHz rate
    void update_250khz_state();

    // Update tone channel counters and flip-flops
    void update_tone_channels();

    // Update noise channel counter and LFSR
    void update_noise_channel();

    // Generate white noise bit (15-bit LFSR with taps at bits 0,1)
    uint8_t next_white_noise_bit();

    // Generate periodic noise bit (15-cycle pattern)
    uint8_t next_periodic_noise_bit();

    // Relative signed amplitude for introspection (state.amplitude): the swing
    // on a 0-127 scale, independent of the emitted sample's full-scale. Volume
    // 15 = 0. This is a "how loud" indicator, not the wire sample value.
    int8_t get_tone_amplitude(size_t channel) const;
    int8_t get_noise_amplitude() const;

    // Unipolar output level for one channel at the emitted full scale:
    // FULL_SCALE while the flip-flop is high, 0 (silence) while low, on the same
    // -2 dB/step law as the volume table but computed in floating point (not
    // scaled up from the 7-bit table). The mean of a fast channel tracks volume.
    double channel_level(uint8_t volume, bool output_bit) const {
        return output_bit ? level_table_[volume] : 0.0;
    }

    // Logarithmic volume table: 4-bit register → 8-bit signed amplitude
    // Formula: amplitude[v] = round(127 × 10^(-0.1v))
    // Volume 15 = silence (0), Volume 0 = maximum (127)
    static constexpr int8_t VOLUME_TABLE[16] = {
        127,  // 0:   0 dB  (max amplitude)
        101,  // 1:  -2 dB
         80,  // 2:  -4 dB
         64,  // 3:  -6 dB
         51,  // 4:  -8 dB
         40,  // 5: -10 dB
         32,  // 6: -12 dB
         25,  // 7: -14 dB
         20,  // 8: -16 dB
         16,  // 9: -18 dB
         13,  // 10: -20 dB
         10,  // 11: -22 dB
          8,  // 12: -24 dB
          6,  // 13: -26 dB
          5,  // 14: -28 dB
          0   // 15: silence
    };

    // Noise LFSR period constants
    static constexpr uint16_t LFSR_INIT = 0x4000;  // Initial LFSR state (bit 14 set)
    static constexpr uint16_t LFSR_MASK = 0x7FFF;  // 15-bit mask

    // Noise rate dividers (from 250 kHz internal clock)
    // Rate 0: 32 (7812.5 Hz), Rate 1: 64 (3906.25 Hz), Rate 2: 128 (1953.125 Hz)
    // Formula: 1 << (5 + rate) - matches MAME and B2
    static constexpr uint16_t NOISE_RATE_DIVIDERS[3] = {32, 64, 128};

    // DC bias voltage constants (from hardware measurements)
    // Reference: scarybeastsecurity.blogspot.com/2020/06/sampled-sound-1980s-style
    // The SN76489 output is centered around ~3V, not 0V. This matters for
    // sampled sound techniques that modulate volume to encode PCM data.
    static constexpr float DC_BIAS_SILENT_V = 0.8f;    // Silent channel voltage

    // Per-volume swing (peak-to-peak voltage) for each attenuation level
    // Derived from 2dB attenuation curve; may need refinement from hardware measurements
    // Formula: swing[v] = 0.8 * 10^(-0.1 * v) for v in [0,14], swing[15] = 0
    static constexpr float VOLUME_SWING_V[16] = {
        0.800f,  //  0: max volume, full swing
        0.635f,  //  1: -2dB
        0.505f,  //  2: -4dB
        0.401f,  //  3: -6dB
        0.318f,  //  4: -8dB
        0.253f,  //  5: -10dB
        0.201f,  //  6: -12dB
        0.160f,  //  7: -14dB
        0.127f,  //  8: -16dB
        0.101f,  //  9: -18dB
        0.080f,  // 10: -20dB
        0.064f,  // 11: -22dB
        0.050f,  // 12: -24dB
        0.040f,  // 13: -26dB
        0.032f,  // 14: -28dB
        0.000f   // 15: silent
    };

    // Debug write trace
    WriteTraceEntry write_trace_[WRITE_TRACE_SIZE] = {};
    size_t write_trace_count_ = 0;
};

} // namespace beebium
