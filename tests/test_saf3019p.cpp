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

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "Saf3019p.hpp"

#include <chrono>

using namespace beebium;

//////////////////////////////////////////////////////////////////////////////
// Helper: simulate CBUS bit-banging
//////////////////////////////////////////////////////////////////////////////

// The BBC sends bits by setting DATA (bit 0), then pulsing CLB (bit 1) high
// then low, all while DLEN (bit 2) is high. The SAF3019P samples DATA on
// the falling edge of CLB.
//
// PB0 = DATA, PB1 = CLB, PB2 = DLEN

static constexpr uint8_t DLEN = 0x04;  // bit 2
static constexpr uint8_t CLB  = 0x02;  // bit 1
static constexpr uint8_t DATA = 0x01;  // bit 0

// Clock one bit into the chip (DLEN must already be high)
static void clock_bit(Saf3019p& chip, int bit) {
    uint8_t data = (bit & 1) ? DATA : 0;
    // CLB high with data
    chip.write(DLEN | CLB | data);
    // CLB low (falling edge - chip samples)
    chip.write(DLEN | data);
}

// End a transmission: DLEN goes low while CLB is pulsed
static void end_transmission(Saf3019p& chip) {
    // CLB low, DLEN low
    chip.write(0x00);
    // CLB high, DLEN low (load pulse)
    chip.write(CLB);
    // CLB low, DLEN low
    chip.write(0x00);
}

// Perform a CBUS WRITE (TIME SET): 11 bits clocked with DLEN high, then load pulse.
// Bit layout: start(0), S, A0, A1, D0-D6 (7 data bits LSB first)
// Register address: S selects counter(0)/alarm(1), A0 and A1 select the pair.
//   reg 0: S=0, A0=0, A1=0  (month counter)
//   reg 1: S=1, A0=0, A1=0  (month alarm)
//   reg 2: S=0, A0=1, A1=0  (date counter)
//   ...
//   reg 7: S=1, A0=1, A1=1  (minute alarm)
static void cbus_write(Saf3019p& chip, int reg, uint8_t bcd_value) {
    // 4 address bits
    clock_bit(chip, 0);                  // start bit, LOW
    clock_bit(chip, reg & 1);            // S
    clock_bit(chip, (reg >> 1) & 1);     // A0
    clock_bit(chip, (reg >> 2) & 1);     // A1

    // 7 data bits, LSB first
    for (int i = 0; i < 7; i++) {
        clock_bit(chip, (bcd_value >> i) & 1);
    }

    end_transmission(chip);
}

// Perform a CBUS READ (TIME ADDRESS + TIME READ):
// 4 address bits clocked with DLEN high (start, S, A0, A1),
// then DLEN goes low to trigger the read, then clock out 7 data bits.
// Data shifts on CLB RISING edge during TIME READ (per SAF3019P datasheet).
static uint8_t cbus_read(Saf3019p& chip, int reg) {
    // Send TIME ADDRESS (4 bits with DLEN high)
    clock_bit(chip, 0);                  // start bit, LOW
    clock_bit(chip, reg & 1);            // S
    clock_bit(chip, (reg >> 1) & 1);     // A0
    clock_bit(chip, (reg >> 2) & 1);     // A1

    // End address phase: DLEN goes low, triggering the read
    end_transmission(chip);

    // DLEN high, CLB low (prepare for read phase)
    chip.write(DLEN);  // &04

    // Read 7 bits using the v1.26 protocol:
    // First bit available immediately, then CLB rising shifts to next
    uint8_t sr = 0;
    sr = (sr >> 1) | ((chip.read_data_bit() & 1) << 7);

    for (int i = 0; i < 6; i++) {
        chip.write(DLEN | CLB);  // CLB high (rising edge → next bit)
        sr = (sr >> 1) | ((chip.read_data_bit() & 1) << 7);
        chip.write(DLEN);        // CLB low
    }

    chip.write(0x00);  // Reset ORB
    return sr >> 1;    // Right-justify 7-bit value
}

//////////////////////////////////////////////////////////////////////////////
// BCD helper
//////////////////////////////////////////////////////////////////////////////

static uint8_t to_bcd(int value) {
    return static_cast<uint8_t>(((value / 10) << 4) | (value % 10));
}

static int from_bcd(uint8_t bcd) {
    return ((bcd >> 4) & 0x0F) * 10 + (bcd & 0x0F);
}

//////////////////////////////////////////////////////////////////////////////
// What a register keeps of a TIME SET (datasheet Tables 2 and 3)
//////////////////////////////////////////////////////////////////////////////

// UC, the last data bit: HIGH to set the month counter.
static constexpr uint8_t UC = 0x40;

TEST_CASE("SAF3019P registers store every valid BCD value unchanged", "[saf3019p][fields]") {
    struct Field { int counter; int first; int last; };
    constexpr Field fields[] = {{0, 1, 12}, {2, 1, 31}, {4, 0, 23}, {6, 0, 59}};

    Saf3019p chip;
    for (const auto& field : fields) {
        for (int reg : {field.counter, field.counter + 1}) {
            for (int value = field.first; value <= field.last; ++value) {
                CAPTURE(reg, value);
                cbus_write(chip, reg, to_bcd(value) | (reg == 0 ? UC : 0));
                REQUIRE(chip.read_register(reg) == to_bcd(value));
                REQUIRE(cbus_read(chip, reg) == to_bcd(value));

                chip.write_register(reg, 0);
                chip.write_register(reg, to_bcd(value));
                REQUIRE(chip.read_register(reg) == to_bcd(value));
            }
        }
    }
}

TEST_CASE("SAF3019P registers drop the tens bits their field does not have", "[saf3019p][fields]") {
    Saf3019p chip;

    SECTION("Date and hours have UA and UB") {
        for (int reg : {2, 3, 4, 5}) {
            CAPTURE(reg);
            cbus_write(chip, reg, 0x40);
            CHECK(chip.read_register(reg) == 0x00);
            cbus_write(chip, reg, 0x71);
            CHECK(chip.read_register(reg) == 0x31);
        }
    }

    SECTION("The month has UA") {
        cbus_write(chip, 0, 0x20 | UC);
        CHECK(chip.read_register(0) == 0x00);
        cbus_write(chip, 1, 0x20);
        CHECK(chip.read_register(1) == 0x00);
        cbus_write(chip, 1, 0x19 | UC);
        CHECK(chip.read_register(1) == 0x19);
    }

    SECTION("Minutes have all three") {
        for (int reg : {6, 7}) {
            CAPTURE(reg);
            cbus_write(chip, reg, 0x7F);
            CHECK(chip.read_register(reg) == 0x7F);
            chip.write_register(reg, 0x80);
            CHECK(chip.read_register(reg) == 0x00);
        }
    }
}

TEST_CASE("SAF3019P holds the last years of the 4-bit layout", "[saf3019p][fields]") {
    Saf3019p chip;
    REQUIRE(chip.initialise({1985, 6, 15, 10, 30}));
    for (int offset : {14, 15}) {
        cbus_write(chip, 1, to_bcd(offset));
        CHECK(cbus_read(chip, 1) == to_bcd(offset));
        CHECK(chip.current_datetime().year == 1981 + offset);
    }
}

//////////////////////////////////////////////////////////////////////////////
// Counter advancement tests
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("SAF3019P counter advancement", "[saf3019p][counters]") {
    Saf3019p chip;

    SECTION("Minute rollover") {
        Saf3019p::DateTime dt{1985, 6, 15, 10, 58};
        chip.initialise(dt);

        // Advance 3 minutes
        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.hour == 11);
        REQUIRE(result.minute == 1);
    }

    SECTION("Hour rollover") {
        Saf3019p::DateTime dt{1985, 6, 15, 23, 58};
        chip.initialise(dt);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.day == 16);
        REQUIRE(result.hour == 0);
        REQUIRE(result.minute == 1);
    }

    SECTION("February always 28 days (chip limitation)") {
        Saf3019p::DateTime dt{1985, 2, 28, 23, 58};
        chip.initialise(dt);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.month == 3);
        REQUIRE(result.day == 1);
        REQUIRE(result.hour == 0);
        REQUIRE(result.minute == 1);
    }

    SECTION("February 28 days even in leap year (chip has no year awareness)") {
        // 1984 is a leap year, but the chip still wraps at 28
        Saf3019p::DateTime dt{1984, 2, 28, 23, 58};
        chip.initialise(dt);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.month == 3);
        REQUIRE(result.day == 1);
    }

    SECTION("February 29, once set, is followed by March 1 (Table 1, note)") {
        REQUIRE(chip.initialise({1984, 2, 28, 23, 58}));
        cbus_write(chip, 2, 0x29);
        CHECK(chip.current_datetime().day == 29);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.month == 3);
        REQUIRE(result.day == 1);
    }

    SECTION("30-day months: April, June, September, November") {
        Saf3019p::DateTime dt{1985, 4, 30, 23, 58};
        chip.initialise(dt);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.month == 5);
        REQUIRE(result.day == 1);
    }

    SECTION("31-day months: January, March, etc.") {
        Saf3019p::DateTime dt{1985, 1, 31, 23, 58};
        chip.initialise(dt);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.month == 2);
        REQUIRE(result.day == 1);
    }

    SECTION("December to January month rollover") {
        Saf3019p::DateTime dt{1985, 12, 31, 23, 58};
        chip.initialise(dt);

        chip.advance_by_minutes(3);

        auto result = chip.current_datetime();
        REQUIRE(result.month == 1);
        REQUIRE(result.day == 1);
        // Year register is NOT incremented by the chip
        REQUIRE(result.year == 1985);
    }
}

TEST_CASE("SAF3019P loses no time however often it is advanced", "[saf3019p][counters]") {
    using namespace std::chrono_literals;
    Saf3019p chip;
    REQUIRE(chip.initialise({1985, 6, 15, 10, 0}));

    // A little after the clock started, so that each total is reached.
    const auto start = std::chrono::steady_clock::now();
    const auto step = GENERATE(900ms, 1500ms, 1900ms);
    constexpr int kSteps = 1000;
    for (int i = 1; i <= kSteps; ++i) chip.advance_counters(start + i * step);

    const auto total = std::chrono::duration_cast<std::chrono::seconds>(kSteps * step).count();
    CAPTURE(step.count());
    CHECK(from_bcd(chip.read_register(6)) * 60 + chip.accumulated_seconds() == total);
}

//////////////////////////////////////////////////////////////////////////////
// TIME SET addressed to the month counter (datasheet Table 3)
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("SAF3019P month counter with UC LOW resets the seconds", "[saf3019p][prescaler]") {
    Saf3019p chip;
    REQUIRE(chip.initialise({1985, 6, 15, 10, 30}));

    // The other bits do not matter, so a month sent without UC is not stored.
    for (uint8_t data : {0x00, 0x09}) {
        CAPTURE(data);
        chip.initialise({1985, 6, 15, 10, 30});

        chip.set_accumulated_seconds(29);
        cbus_write(chip, 0, data);
        CHECK(chip.accumulated_seconds() == 0);
        CHECK(chip.read_register(6) == 0x30);

        chip.set_accumulated_seconds(30);
        cbus_write(chip, 0, data);
        CHECK(chip.accumulated_seconds() == 0);
        CHECK(chip.read_register(6) == 0x31);

        CHECK(chip.read_register(0) == 0x06);
    }
}

TEST_CASE("SAF3019P month counter with UC HIGH sets the month and keeps the seconds",
          "[saf3019p][prescaler]") {
    Saf3019p chip;
    REQUIRE(chip.initialise({1985, 6, 15, 10, 30}));
    chip.set_accumulated_seconds(45);

    cbus_write(chip, 0, 0x12 | UC);

    CHECK(chip.read_register(0) == 0x12);
    CHECK(chip.read_register(6) == 0x30);
    CHECK(chip.accumulated_seconds() == 45);
}

//////////////////////////////////////////////////////////////////////////////
// Initialise tests
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("SAF3019P initialise sets all registers", "[saf3019p][init]") {
    Saf3019p chip;

    Saf3019p::DateTime dt{1985, 6, 15, 14, 30};
    chip.initialise(dt);

    SECTION("Counter registers contain correct BCD values") {
        REQUIRE(from_bcd(chip.read_register(0)) == 6);   // month
        REQUIRE(from_bcd(chip.read_register(2)) == 15);  // day
        REQUIRE(from_bcd(chip.read_register(4)) == 14);  // hour
        REQUIRE(from_bcd(chip.read_register(6)) == 30);  // minute
    }

    SECTION("Year register contains offset from 1981") {
        REQUIRE(from_bcd(chip.read_register(1)) == 4);   // 1985 - 1981 = 4
    }

    SECTION("Old month register contains current month") {
        uint8_t reg3 = chip.read_register(3);
        REQUIRE((from_bcd(reg3) & 0x0F) == 6);  // low nibble = month
    }

    SECTION("Register 5 is zero (unused)") {
        REQUIRE(chip.read_register(5) == 0x00);
    }

    SECTION("Register 7 is zero") {
        REQUIRE(chip.read_register(7) == 0x00);
    }

    SECTION("current_datetime reconstructs the original values") {
        auto result = chip.current_datetime();
        REQUIRE(result.year == 1985);
        REQUIRE(result.month == 6);
        REQUIRE(result.day == 15);
        REQUIRE(result.hour == 14);
        REQUIRE(result.minute == 30);
    }
}

TEST_CASE("SAF3019P initialise sets the leap flag as the file server writes it",
          "[saf3019p][init][leap]") {
    Saf3019p chip;
    const auto old_month = [&](Saf3019p::DateTime dt) {
        REQUIRE(chip.initialise(dt));
        return chip.read_register(3);
    };

    // The month plus 16, in BCD, until 29 February of a leap year.
    CHECK(old_month({1984, 1, 15, 10, 0}) == 0x17);
    CHECK(old_month({1984, 2, 28, 10, 0}) == 0x18);

    // Otherwise the month alone.
    CHECK(old_month({1984, 2, 29, 10, 0}) == 0x02);
    CHECK(old_month({1984, 3, 15, 10, 0}) == 0x03);
    CHECK(old_month({1984, 12, 15, 10, 0}) == 0x12);
    CHECK(old_month({1985, 1, 15, 10, 0}) == 0x01);
}

TEST_CASE("SAF3019P initialise rejects unrepresentable years", "[saf3019p][init]") {
    Saf3019p chip;

    SECTION("Year 1980 (before 1981) is rejected") {
        Saf3019p::DateTime dt{1980, 6, 15, 10, 0};
        REQUIRE_FALSE(chip.initialise(dt));
    }

    SECTION("Year 2001 (offset 20, wraps) is rejected") {
        Saf3019p::DateTime dt{2001, 6, 15, 10, 0};
        REQUIRE_FALSE(chip.initialise(dt));
    }

    SECTION("Year 1981 (offset 0) is accepted") {
        Saf3019p::DateTime dt{1981, 1, 1, 0, 0};
        REQUIRE(chip.initialise(dt));
    }

    SECTION("Year 1996 (offset 15) is accepted") {
        Saf3019p::DateTime dt{1996, 1, 1, 0, 0};
        REQUIRE(chip.initialise(dt));
    }

    SECTION("Year 1997 (offset 16) is rejected for 4-bit layout") {
        Saf3019p::DateTime dt{1997, 1, 1, 0, 0};
        REQUIRE_FALSE(chip.initialise(dt));
    }
}

//////////////////////////////////////////////////////////////////////////////
// CBUS protocol tests
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("SAF3019P CBUS write and readback", "[saf3019p][cbus]") {
    Saf3019p chip;

    SECTION("Write to alarm register 7 and read back") {
        cbus_write(chip, 7, to_bcd(13));

        uint8_t value = cbus_read(chip, 7);
        REQUIRE(from_bcd(value) == 13);
    }

    SECTION("Write zero to register 7 and read back") {
        cbus_write(chip, 7, 0x00);

        uint8_t value = cbus_read(chip, 7);
        REQUIRE(value == 0x00);
    }

    SECTION("Write to register 1 (year) and read back") {
        cbus_write(chip, 1, to_bcd(4));  // year offset 4 = 1985

        uint8_t value = cbus_read(chip, 1);
        REQUIRE(from_bcd(value) == 4);
    }
}

TEST_CASE("SAF3019P CBUS read of counter registers", "[saf3019p][cbus]") {
    Saf3019p chip;
    Saf3019p::DateTime dt{1985, 6, 15, 14, 30};
    chip.initialise(dt);

    SECTION("Read month register via CBUS") {
        uint8_t value = cbus_read(chip, 0);
        REQUIRE(from_bcd(value) == 6);
    }

    SECTION("Read day register via CBUS") {
        uint8_t value = cbus_read(chip, 2);
        REQUIRE(from_bcd(value) == 15);
    }

    SECTION("Read hour register via CBUS") {
        uint8_t value = cbus_read(chip, 4);
        REQUIRE(from_bcd(value) == 14);
    }

    SECTION("Read minute register via CBUS") {
        uint8_t value = cbus_read(chip, 6);
        REQUIRE(from_bcd(value) == 30);
    }
}

//////////////////////////////////////////////////////////////////////////////
// Dongle detection test
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("SAF3019P passes the file server's dongle detection", "[saf3019p][dongle]") {
    Saf3019p chip;

    // The Level 3 File Server's RTC routine (Uade04) loads A with &71, which
    // is 113, and its write routine converts that to BCD by counting in
    // decimal mode. The count passes 99, so what reaches the chip is &13. It
    // then reads the register, converts from BCD and expects 13 (&0D).
    cbus_write(chip, 7, 0x13);
    CHECK(from_bcd(cbus_read(chip, 7)) == 0x0D);

    // Then it writes zero and expects zero back.
    cbus_write(chip, 7, 0x00);
    CHECK(cbus_read(chip, 7) == 0x00);
}

//////////////////////////////////////////////////////////////////////////////
// Word format and the DATA line (datasheet, "CBUS interface", Figs 2 to 4)
//////////////////////////////////////////////////////////////////////////////

// Sends the low `length` bits of `word`, first bit lowest, and a load pulse.
static void send_word(Saf3019p& chip, uint32_t word, int length) {
    for (int i = 0; i < length; ++i) clock_bit(chip, static_cast<int>((word >> i) & 1));
    end_transmission(chip);
}

TEST_CASE("SAF3019P ignores words that are not its own", "[saf3019p][cbus][format]") {
    Saf3019p chip;
    chip.write_register(7, 0x25);
    int instructions = 0;
    chip.set_activity_callback([&](bool, int, uint8_t) { ++instructions; });

    SECTION("Only 4 and 11 bits are valid lengths") {
        // Start bit LOW, then the address of register 7, then data.
        constexpr uint32_t word = 0x5E;
        for (int length = 0; length <= 32; ++length) {
            if (length == 4 || length == 11) continue;
            CAPTURE(length);
            send_word(chip, word, length);
            CHECK(instructions == 0);
            CHECK(chip.read_register(7) == 0x25);
        }
    }

    SECTION("The start bit must be LOW") {
        send_word(chip, 0x5F, 11);
        send_word(chip, 0x0F, 4);
        CHECK(instructions == 0);
        CHECK(chip.read_register(7) == 0x25);
    }

    SECTION("A load pulse with no word does nothing") {
        end_transmission(chip);
        end_transmission(chip);
        CHECK(instructions == 0);
    }

    // The next word of the chip's own is taken as usual.
    instructions = 0;
    cbus_write(chip, 7, 0x42);
    CHECK(instructions == 1);
    CHECK(cbus_read(chip, 7) == 0x42);
}

TEST_CASE("SAF3019P takes a word after one cut short", "[saf3019p][cbus][format]") {
    Saf3019p chip;
    clock_bit(chip, 0);
    clock_bit(chip, 1);
    chip.write(0x00);  // DLEN LOW, with no load pulse

    cbus_write(chip, 7, 0x05);
    CHECK(cbus_read(chip, 7) == 0x05);
}

TEST_CASE("SAF3019P releases DATA after the seven bits of a TIME READ", "[saf3019p][cbus]") {
    Saf3019p chip;
    chip.write_register(7, 0x00);
    send_word(chip, 0x0E, 4);
    chip.write(DLEN);
    for (int i = 0; i < 7; ++i) {
        CHECK(chip.read_data_bit() == 0);
        chip.write(DLEN | CLB);
        if (i < 6) chip.write(DLEN);
    }
    CHECK(chip.read_data_bit() == 1);
    chip.write(0x00);
    CHECK(chip.read_data_bit() == 1);
}

TEST_CASE("SAF3019P sets DATA LOW as each minute begins", "[saf3019p][cbus][minute]") {
    Saf3019p chip;
    REQUIRE(chip.initialise({1985, 6, 15, 14, 30}));
    REQUIRE(chip.read_data_bit() == 1);

    SECTION("until a TIME SET") {
        chip.advance_by_minutes(1);
        CHECK(chip.read_data_bit() == 0);
        cbus_write(chip, 7, 0x00);
        CHECK(chip.read_data_bit() == 1);
    }

    SECTION("until a TIME ADDRESS and TIME READ, which reads true") {
        chip.advance_by_minutes(1);
        CHECK(chip.read_data_bit() == 0);
        CHECK(cbus_read(chip, 6) == 0x31);
        CHECK(chip.read_data_bit() == 1);
    }

    SECTION("but not while a transmission has the bus") {
        chip.write(DLEN);
        chip.advance_by_minutes(1);
        CHECK(chip.read_data_bit() == 1);
        chip.write(0x00);
        CHECK(chip.read_data_bit() == 1);
    }
}
