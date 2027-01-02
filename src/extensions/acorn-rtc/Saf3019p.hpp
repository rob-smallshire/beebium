// Copyright © 2027 Robert Smallshire <robert@smallshire.org.uk>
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

#ifndef BEEBIUM_SAF3019P_HPP
#define BEEBIUM_SAF3019P_HPP

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

namespace beebium {

// Register layout describes how the BBC software uses the SAF3019P's alarm
// registers for year storage and dongle detection. The chip hardware is the
// same; only the software convention differs.
enum class RegisterLayout {
    // 4-bit year in register 1: BCD offset from 1981 (0-15).
    // Dongle detection on register 7. Register 5 unused.
    // Used by original Acorn FS (v0.90, v1.01-v1.07, v1.24).
    // Range: 1981-1996.
    FourBitYearInR1,

    // 7-bit year in register 7: binary 2-digit year (0-99).
    // Dongle detection on register 5. Register 1 unused.
    // Used by L3 FS v1.26 and similar revisions.
    // Range: 1981-2099.
    SevenBitYearInR7,

    // 7-bit year split across registers 1 and 5: offset from 1981,
    // low 4 bits in register 1, high 3 bits in register 5.
    // Reconstructed as: year = 1981 + reg1 + (reg5 * 16).
    // Dongle detection on register 7.
    // Used by BeebMaster Y2KFIX. Range: 1981-2108.
    SevenBitYearInR1R5,
};

// The layout a manifest `layout` value names ("4bit-year-in-r1",
// "7bit-year-in-r7", "7bit-year-in-r1r5"), or nullopt for any other value.
std::optional<RegisterLayout> register_layout_from_name(std::string_view name);

// Faithful emulation of the Signetics/Philips SAF3019P CMOS clock/timer IC.
//
// The chip provides:
//   - 4 time counter registers (month, date, hours, minutes) in BCD
//   - 4 alarm/storage registers (repurposed by Acorn for year, old month, etc.)
//   - CBUS serial protocol for register access
//   - Internal counter advancement with specific month-length rules
//     (February is always 28 days -- no year awareness)
//
// Counters advance at wall-clock rate via advance_counters(), or
// deterministically via advance_by_minutes() for testing.
class Saf3019p {
public:
    struct DateTime {
        int year;    // full year, e.g. 1985
        int month;   // 1-12
        int day;     // 1-31
        int hour;    // 0-23
        int minute;  // 0-59
    };

    Saf3019p();

    // --- CBUS protocol interface ---

    // Gives the chip the levels now on the bus lines: DATA on bit 0, CLB on
    // bit 1 and DLEN on bit 2. The chip acts on the edges between one call
    // and the next (datasheet Figs 2 to 5).
    void write(uint8_t lines);

    // The level the chip leaves on DATA: the current bit of a TIME READ;
    // otherwise LOW from a minute's start until the next instruction, and
    // HIGH when the chip is not pulling the line down.
    uint8_t read_data_bit() const;

    // --- Counter advancement ---

    // Advance the counters to the given time, by default the present. A
    // fraction of a second is kept until it makes a whole one.
    void advance_counters(
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

    // Advance counters by a specific number of minutes (for testing).
    void advance_by_minutes(int minutes);

    // --- Register layout ---

    void set_layout(RegisterLayout layout) { layout_ = layout; }
    RegisterLayout layout() const { return layout_; }

    // The inclusive [min_year, max_year] full-year range representable under a
    // given register layout. Single source of truth for both initialise()'s
    // validation and callers that report the valid range (e.g. SetTime).
    static std::pair<int, int> year_range(RegisterLayout layout);

    // --- Startup initialisation ---

    // Initialise all 8 registers from a DateTime using the current layout.
    // Returns false if the year is outside the layout's year_range().
    bool initialise(const DateTime& dt);

    // --- Register access (for gRPC / debugging) ---

    uint8_t read_register(int reg) const;

    // Stores a value in a register directly. The register keeps the data bits
    // its field has (datasheet Tables 2 and 3) and drops the rest: no value is
    // checked or adjusted.
    void write_register(int reg, uint8_t data);

    // What the battery keeps: the eight registers, as they are, with none of
    // the side effects a write through the bus has.
    std::array<uint8_t, 8> battery_image() const {
        std::lock_guard lock(mutex_);
        return registers_;
    }
    void load_battery_image(const std::array<uint8_t, 8>& registers) {
        std::lock_guard lock(mutex_);
        registers_ = registers;
    }

    // Decode current register state into a DateTime.
    DateTime current_datetime() const;

    // --- Activity callback ---

    // Called when a CBUS register read or write completes.
    // is_read: true for read, false for write.
    // reg: register number (0-7).
    // value: the register's contents, or the seven data bits of a TIME SET.
    using ActivityCallback = std::function<void(bool is_read, int reg, uint8_t value)>;

    void set_activity_callback(ActivityCallback cb) { activity_callback_ = std::move(cb); }

    // --- Prescaler access (for testing) ---

    int accumulated_seconds() const { return accumulated_seconds_; }
    void set_accumulated_seconds(int seconds) { accumulated_seconds_ = seconds; }

private:
    // What the chip does with the next DLEN = HIGH transmission.
    enum class Bus {
        Receiving,  // takes in a word
        Addressed,  // has a TIME ADDRESS, so sends the TIME READ
        Sending,    // is sending it now
    };

    void begin_transmission();
    void end_transmission();
    void receive_bit(bool bit);
    void load_word();
    void time_set(int reg, uint8_t data);

    uint8_t lines_ = 0;           // the bus levels last given to write()
    Bus bus_ = Bus::Receiving;
    uint16_t word_ = 0;           // the word received so far, first bit lowest
    int word_length_ = 0;
    uint8_t read_value_ = 0;      // what the TIME READ sends, LA lowest
    int bits_sent_ = 0;
    bool minute_signal_ = false;  // DATA held LOW since a minute began

    // Register layout (software convention for year/dongle storage)
    RegisterLayout layout_ = RegisterLayout::FourBitYearInR1;

    // 8 BCD registers
    std::array<uint8_t, 8> registers_{};

    // Wall-clock tracking for counter advancement
    std::chrono::steady_clock::time_point last_advance_time_;
    int accumulated_seconds_ = 0;

    // Thread safety for register access (gRPC vs emulation thread)
    mutable std::mutex mutex_;

    // Activity callback (called outside mutex lock)
    ActivityCallback activity_callback_;

    // Internal counter advancement
    void advance_one_minute();
    int days_in_current_month() const;

    static uint8_t to_bcd(int binary);
    static int from_bcd(uint8_t bcd);
};

}  // namespace beebium

#endif  // BEEBIUM_SAF3019P_HPP
