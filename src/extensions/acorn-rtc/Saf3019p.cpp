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

#include "Saf3019p.hpp"

namespace beebium {

namespace {

// The CBUS lines as the module wires them to Port B of the user VIA.
constexpr uint8_t kData = 0x01;
constexpr uint8_t kClockBurst = 0x02;
constexpr uint8_t kDataLineEnable = 0x04;

// The valid word lengths, start bit included (datasheet, "CBUS interface").
constexpr int kTimeAddressLength = 1 + 3;
constexpr int kTimeSetLength = 1 + 10;

// A TIME READ sends seven bits, LA to UC (Fig. 4).
constexpr int kTimeReadLength = 7;

// UC, the last data bit of a TIME SET, which selects special functions.
constexpr uint8_t kUc = 0x40;

// The data bits each pair of counter and register holds (Tables 2 and 3): all
// four units bits, and as many of the tens bits UA, UB and UC as the field
// needs. Indexed by the address bits A0 and A1.
constexpr std::array<uint8_t, 4> kFieldMask = {
    0x1F,  // month: UA
    0x3F,  // date: UA, UB
    0x3F,  // hours: UA, UB
    0x7F,  // minutes: UA, UB, UC
};

}  // namespace

Saf3019p::Saf3019p()
    : last_advance_time_(std::chrono::steady_clock::now()) {
    registers_.fill(0);
}

//////////////////////////////////////////////////////////////////////////////
// CBUS protocol
//////////////////////////////////////////////////////////////////////////////

void Saf3019p::write(uint8_t lines) {
    const uint8_t rising = static_cast<uint8_t>(lines & ~lines_);
    const uint8_t falling = static_cast<uint8_t>(lines_ & ~lines);
    lines_ = lines;

    if (rising & kDataLineEnable) begin_transmission();
    if (falling & kDataLineEnable) end_transmission();

    const bool enabled = (lines & kDataLineEnable) != 0;
    if (enabled && bus_ == Bus::Sending) {
        // Each clock pulse of a TIME READ brings out the next bit (Fig. 4).
        if (rising & kClockBurst) ++bits_sent_;
    } else if (falling & kClockBurst) {
        // DATA is set up before the clock falls and held after it (Fig. 3).
        // With DLEN LOW the same edge ends the load pulse (Fig. 2).
        if (enabled) {
            receive_bit((lines & kData) != 0);
        } else {
            load_word();
        }
    }
}

void Saf3019p::begin_transmission() {
    if (bus_ == Bus::Addressed) {
        bus_ = Bus::Sending;
        bits_sent_ = 0;
    } else {
        word_ = 0;
        word_length_ = 0;
    }
}

void Saf3019p::end_transmission() {
    if (bus_ == Bus::Sending) bus_ = Bus::Receiving;
}

void Saf3019p::receive_bit(bool bit) {
    // Bits past the longest valid word are counted once, which is enough to
    // make the word invalid.
    if (word_length_ > kTimeSetLength) return;
    if (bit) word_ = static_cast<uint16_t>(word_ | (1u << word_length_));
    ++word_length_;
}

void Saf3019p::load_word() {
    const uint16_t word = std::exchange(word_, uint16_t{0});
    const int length = std::exchange(word_length_, 0);

    // The word format check: the chip shares the bus with others, and takes
    // only words of its own two lengths whose start bit is LOW (Fig. 2).
    const bool started = (word & 1) == 0;
    if (!started || (length != kTimeAddressLength && length != kTimeSetLength)) return;

    // The address bits follow in the order S, A0, A1, then the data from LA
    // to UC (Figs 4 and 5).
    const int reg = (word >> 1) & 0x07;
    const bool is_read = length == kTimeAddressLength;
    uint8_t value;
    {
        std::lock_guard lock(mutex_);
        if (is_read) {
            value = read_register(reg);
            read_value_ = value;
            bus_ = Bus::Addressed;
        } else {
            value = static_cast<uint8_t>((word >> kTimeAddressLength) & 0x7F);
            time_set(reg, value);
        }
        minute_signal_ = false;
    }
    if (activity_callback_) activity_callback_(is_read, reg, value);
}

void Saf3019p::time_set(int reg, uint8_t data) {
    if (reg == 0 && (data & kUc) == 0) {
        // Table 3: addressed to the month counter, UC LOW resets the prescaler
        // and the seconds counter, whatever the other bits are. From 30
        // seconds on it also moves the minutes counter on.
        if (accumulated_seconds_ >= 30) advance_one_minute();
        accumulated_seconds_ = 0;
        last_advance_time_ = std::chrono::steady_clock::now();
        return;
    }

    // For the month register UC chooses whether the comparator looks at the
    // date. The comparator is not modelled, so that bit is not kept.
    write_register(reg, data);
}

uint8_t Saf3019p::read_data_bit() const {
    // DATA is an open drain output: it is HIGH unless the chip pulls it LOW.
    if (bus_ == Bus::Sending) {
        return bits_sent_ < kTimeReadLength ? (read_value_ >> bits_sent_) & 1 : 1;
    }
    return minute_signal_ ? 0 : 1;
}

//////////////////////////////////////////////////////////////////////////////
// Counter advancement
//////////////////////////////////////////////////////////////////////////////

void Saf3019p::advance_counters(std::chrono::steady_clock::time_point now) {
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        now - last_advance_time_);

    if (elapsed.count() > 0) {
        // Move on by the whole seconds counted, so that the fraction left over
        // is part of the next second.
        last_advance_time_ += elapsed;
        accumulated_seconds_ += static_cast<int>(elapsed.count());

        std::lock_guard lock(mutex_);
        while (accumulated_seconds_ >= 60) {
            accumulated_seconds_ -= 60;
            advance_one_minute();
        }
    }
}

void Saf3019p::advance_by_minutes(int minutes) {
    std::lock_guard lock(mutex_);
    for (int i = 0; i < minutes; i++) {
        advance_one_minute();
    }
}

void Saf3019p::advance_one_minute() {
    // Each transfer to the minutes counter sets DATA LOW, unless a
    // transmission has the bus; the next instruction sets it HIGH again.
    if ((lines_ & kDataLineEnable) == 0) minute_signal_ = true;

    // Increment minutes (register 6)
    int min = from_bcd(registers_[6]);
    min++;
    if (min >= 60) {
        min = 0;
        // Carry to hours (register 4)
        int hour = from_bcd(registers_[4]);
        hour++;
        if (hour >= 24) {
            hour = 0;
            // Carry to date (register 2)
            int day = from_bcd(registers_[2]);
            day++;
            if (day > days_in_current_month()) {
                day = 1;
                // Carry to month (register 0)
                int month = from_bcd(registers_[0]);
                month++;
                if (month > 12) {
                    month = 1;
                    // No year carry -- the chip has no year counter
                }
                registers_[0] = to_bcd(month);
            }
            registers_[2] = to_bcd(day);
        }
        registers_[4] = to_bcd(hour);
    }
    registers_[6] = to_bcd(min);
}

int Saf3019p::days_in_current_month() const {
    // SAF3019P month-length table from datasheet Table 1.
    // February is ALWAYS 28 days -- the chip has no year awareness.
    int month = from_bcd(registers_[0]);
    switch (month) {
        case 2:
            return 28;  // Always 28 -- no leap year support in hardware
        case 4: case 6: case 9: case 11:
            return 30;
        default:
            return 31;
    }
}

//////////////////////////////////////////////////////////////////////////////
// Initialisation
//////////////////////////////////////////////////////////////////////////////

std::optional<RegisterLayout> register_layout_from_name(std::string_view name) {
    if (name == "4bit-year-in-r1") return RegisterLayout::FourBitYearInR1;
    if (name == "7bit-year-in-r7") return RegisterLayout::SevenBitYearInR7;
    if (name == "7bit-year-in-r1r5") return RegisterLayout::SevenBitYearInR1R5;
    return std::nullopt;
}

std::pair<int, int> Saf3019p::year_range(RegisterLayout layout) {
    // Ranges follow the year-storage width of each software convention:
    //   4-bit year offset in R1  -> 1981..1996
    //   7-bit 2-digit year in R7 -> 1981..2099
    //   7-bit year offset in R1R5-> 1981..2108
    switch (layout) {
        case RegisterLayout::FourBitYearInR1:
            return {1981, 1996};
        case RegisterLayout::SevenBitYearInR7:
            return {1981, 2099};
        case RegisterLayout::SevenBitYearInR1R5:
            return {1981, 2108};
    }
    return {1981, 1996};  // unreachable; keeps the compiler happy
}

bool Saf3019p::initialise(const DateTime& dt) {
    // Validate the year against the active layout's representable range.
    auto [min_year, max_year] = year_range(layout_);
    if (dt.year < min_year || dt.year > max_year) return false;

    std::lock_guard lock(mutex_);

    // Counter registers (same for all layouts)
    registers_[0] = to_bcd(dt.month);
    registers_[2] = to_bcd(dt.day);
    registers_[4] = to_bcd(dt.hour);
    registers_[6] = to_bcd(dt.minute);

    // Register 3: the old month, with &10 added while 29 February is still to
    // come in a leap year. The file server's SETMFX adds it in binary and then
    // converts the sum to BCD, so February is &18 and not &12.
    bool is_leap = (dt.year % 4 == 0);  // SAF3019P-era leap test: divisible by 4
    bool before_feb29 = (dt.month == 1) || (dt.month == 2 && dt.day < 29);
    registers_[3] = to_bcd(is_leap && before_feb29 ? dt.month | 0x10 : dt.month);

    // Year and dongle registers depend on layout
    switch (layout_) {
        case RegisterLayout::FourBitYearInR1: {
            int year_offset = dt.year - 1981;
            registers_[1] = to_bcd(year_offset);  // BCD offset in reg 1
            registers_[5] = 0x00;                  // Unused
            registers_[7] = 0x00;                  // Dongle detection
            break;
        }
        case RegisterLayout::SevenBitYearInR7: {
            int two_digit_year = dt.year % 100;
            registers_[1] = 0x00;                  // Unused
            registers_[5] = 0x00;                  // Dongle detection
            registers_[7] = static_cast<uint8_t>(two_digit_year);
            break;
        }
        case RegisterLayout::SevenBitYearInR1R5: {
            // BeebMaster Y2KFIX: year = 1981 + reg1 + (reg5 * 16)
            int year_offset = dt.year - 1981;
            registers_[1] = to_bcd(year_offset & 0x0F);         // Low 4 bits
            registers_[5] = to_bcd((year_offset >> 4) & 0x07);  // High 3 bits
            registers_[7] = 0x00;                                 // Dongle detection
            break;
        }
    }

    // Reset prescaler
    accumulated_seconds_ = 0;
    last_advance_time_ = std::chrono::steady_clock::now();

    return true;
}

//////////////////////////////////////////////////////////////////////////////
// Register access
//////////////////////////////////////////////////////////////////////////////

uint8_t Saf3019p::read_register(int reg) const {
    if (reg < 0 || reg > 7) return 0;
    return registers_[static_cast<size_t>(reg)];
}

void Saf3019p::write_register(int reg, uint8_t data) {
    if (reg < 0 || reg > 7) return;
    const auto index = static_cast<size_t>(reg);
    registers_[index] = data & kFieldMask[index / 2];
}

Saf3019p::DateTime Saf3019p::current_datetime() const {
    std::lock_guard lock(mutex_);

    int year = 0;
    switch (layout_) {
        case RegisterLayout::FourBitYearInR1:
            year = 1981 + from_bcd(registers_[1]);
            break;
        case RegisterLayout::SevenBitYearInR7: {
            int two_digit = registers_[7];
            year = (two_digit >= 81) ? (1900 + two_digit) : (2000 + two_digit);
            break;
        }
        case RegisterLayout::SevenBitYearInR1R5: {
            int year_offset = from_bcd(registers_[1]) + (from_bcd(registers_[5]) * 16);
            year = 1981 + year_offset;
            break;
        }
    }

    return {
        .year = year,
        .month = from_bcd(registers_[0]),
        .day = from_bcd(registers_[2]),
        .hour = from_bcd(registers_[4]),
        .minute = from_bcd(registers_[6])
    };
}

//////////////////////////////////////////////////////////////////////////////
// BCD conversion
//////////////////////////////////////////////////////////////////////////////

uint8_t Saf3019p::to_bcd(int binary) {
    return static_cast<uint8_t>(((binary / 10) << 4) | (binary % 10));
}

int Saf3019p::from_bcd(uint8_t bcd) {
    return ((bcd >> 4) & 0x0F) * 10 + (bcd & 0x0F);
}

}  // namespace beebium
