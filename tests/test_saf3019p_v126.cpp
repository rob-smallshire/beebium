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

// Test SAF3019P emulation using the exact byte sequences produced by the
// Level 3 File Server v1.26 (Uade04.asm). This replicates DNG05, DNG30,
// DNG10, DNG00, TBSET, and TBREAD at the raw ORB byte level.

#include <catch2/catch_test_macros.hpp>
#include "Saf3019p.hpp"

using namespace beebium;

//////////////////////////////////////////////////////////////////////////////
// v1.26 CBUS protocol helpers
//
// These replicate the exact byte sequences from L3v126 Uade04.asm.
// ORB bit layout: PB0=DATA, PB1=CLB, PB2=DLEN
//
// DNG45: write byte to ORB (we call chip.write())
// DNG50: read IRB bit 0 into shift register
// DNG55: write DDRB, which the chip does not see
//////////////////////////////////////////////////////////////////////////////

// DNG30: Send one bit via CBUS. Carry (data) is inserted into bit 0 by ROL.
//   LDA #3; ROL A → &06 or &07 (CLB high, DLEN high, DATA=carry)
//   LDA #2; ROL A → &04 or &05 (CLB low, DLEN high, DATA=carry)
static void dng30_bit(Saf3019p& chip, int data_bit) {
    uint8_t d = data_bit & 1;
    chip.write(0x06 | d);  // DLEN high, CLB high, DATA
    chip.write(0x04 | d);  // DLEN high, CLB low, DATA (falling CLB edge)
}

// DNG05: Send 4-bit address. The register number is shifted left by 1
// (ASL A inserts 0 as start bit in bit 0), then 4 bits sent via DNG30.
// Before calling, DDRB is set to &07 (PB0,1,2 outputs).
static void dng05_address(Saf3019p& chip, int reg) {
    // ASL A: register << 1, inserting 0 as LSB (start bit)
    int word = (reg << 1) & 0xFF;  // 4-bit word: A1(MSB), A0, S, 0(LSB)

    // Send 4 bits LSB first via DNG30
    for (int i = 0; i < 4; i++) {
        dng30_bit(chip, word & 1);
        word >>= 1;
    }
}

// DNG10: Send load pulse (&00, &02, &00)
// DNG15 is just &00 (reset ORB)
static void dng10_load_pulse(Saf3019p& chip) {
    chip.write(0x00);  // DLEN low, CLB low
    chip.write(0x02);  // DLEN low, CLB high
    chip.write(0x00);  // DLEN low, CLB low (falling CLB edge with DLEN low)
}

// TBSET: Write raw value to register (no BCD conversion).
// For register 0, OR with &40 (UC bit).
// Sequence: DNG05 (address), DNG30 (7 data bits), DNG10 (load pulse), DNG15 (reset)
static void tbset(Saf3019p& chip, int reg, uint8_t value) {
    if (reg == 0) {
        value |= 0x40;  // Set UC bit for month register
    }

    dng05_address(chip, reg);

    // Send 7-bit data word LSB first
    uint8_t v = value;
    for (int i = 0; i < 7; i++) {
        dng30_bit(chip, v & 1);
        v >>= 1;
    }

    dng10_load_pulse(chip);
    chip.write(0x00);  // DNG15: reset ORB
}

// TOBCD: counts up in decimal mode, so 100 and over lose the hundreds.
static uint8_t to_bcd(int binary) {
    return static_cast<uint8_t>(((binary / 10 % 10) << 4) | (binary % 10));
}

static int from_bcd(uint8_t bcd) {
    return ((bcd >> 4) & 0x0F) * 10 + (bcd & 0x0F);
}

// TSET: Convert binary to BCD, then call TBSET.
static void tset(Saf3019p& chip, int reg, int binary_value) {
    tbset(chip, reg, to_bcd(binary_value));
}

// TBREAD (DNG00): Read raw value from register (no BCD conversion).
// Sequence:
//   1. DNG05: send address (DDRB=&07)
//   2. DDRB=&06 (PB0 input)
//   3. DNG10: load pulse
//   4. Write &04 (DLEN high, CLB low)
//   5. Read first bit (DNG50)
//   6. Loop 6x: write &06 (CLB high), DNG50, write &04 (CLB low)
//   7. Write &00 (reset)
//   8. Return SR >> 1
static uint8_t tbread(Saf3019p& chip, int reg) {
    // DNG05: send address
    dng05_address(chip, reg);

    // DNG10: load pulse
    dng10_load_pulse(chip);

    // Write &04: DLEN high, CLB low
    chip.write(0x04);

    // DNG50: read first bit (LA)
    // In the real BBC, OSBYTE 150 reads IRB which calls update_port_b.
    // Here we just read the data bit directly.
    uint8_t sr = 0;
    uint8_t bit = chip.read_data_bit();
    sr = (sr >> 1) | (bit << 7);  // ROR into SR (bit 0 → bit 7, shifted right)

    // Loop 6 times: CLB high, read, CLB low
    for (int i = 0; i < 6; i++) {
        chip.write(0x06);  // DLEN high, CLB high
        bit = chip.read_data_bit();
        sr = (sr >> 1) | (bit << 7);
        chip.write(0x04);  // DLEN high, CLB low (falling edge → next bit)
    }

    chip.write(0x00);  // DNG15: reset ORB

    // The 6502 code does LSR A on SR to get the final 7-bit value
    // (7 bits were shifted into the top 7 positions of the 8-bit SR)
    return sr >> 1;
}

// TREAD: Read BCD register, convert to binary.
static int tread(Saf3019p& chip, int reg) {
    uint8_t bcd = tbread(chip, reg);
    return from_bcd(bcd);
}

//////////////////////////////////////////////////////////////////////////////
// Tests
//////////////////////////////////////////////////////////////////////////////

TEST_CASE("v1.26 dongle detection on register 5", "[saf3019p][v126][dongle]") {
    Saf3019p chip;

    // DONGLE (Uade04) passes &71, which is 113, to TSET. TOBCD makes that &13,
    // and the value read back must be &0D. The second test, with zero, is
    // compiled out.
    tset(chip, 5, 0x71);
    CHECK(chip.read_register(5) == 0x13);
    CHECK((tread(chip, 5) ^ 0x0D) == 0);
}

TEST_CASE("v1.26 RDDONG reads all registers correctly (Acorn layout)", "[saf3019p][v126][rddong]") {
    Saf3019p chip;
    Saf3019p::DateTime dt{1985, 10, 26, 1, 21};
    REQUIRE(chip.initialise(dt));

    int mins = tread(chip, 6);
    REQUIRE(mins == 21);

    int hrs = tread(chip, 4);
    REQUIRE(hrs == 1);

    int days = tread(chip, 2);
    REQUIRE(days == 26);

    int months = tread(chip, 0);
    REQUIRE(months == 10);

    int oldmonth_raw = tread(chip, 3);
    REQUIRE((oldmonth_raw & 0x0F) == 10);

    // Acorn layout: year in reg 1, reg 7 = 0
    REQUIRE(tread(chip, 1) == 4);  // 1985 - 1981 = 4
    REQUIRE(tbread(chip, 7) == 0);
}

TEST_CASE("v1.26 RDDONG reads all registers correctly (V126 layout)", "[saf3019p][v126][rddong][layout]") {
    Saf3019p chip;
    chip.set_layout(RegisterLayout::SevenBitYearInR7);
    Saf3019p::DateTime dt{1985, 10, 26, 1, 21};
    REQUIRE(chip.initialise(dt));

    int mins = tread(chip, 6);
    REQUIRE(mins == 21);

    int hrs = tread(chip, 4);
    REQUIRE(hrs == 1);

    int days = tread(chip, 2);
    REQUIRE(days == 26);

    int months = tread(chip, 0);
    REQUIRE(months == 10);

    int oldmonth_raw = tread(chip, 3);
    REQUIRE((oldmonth_raw & 0x0F) == 10);

    // V126 layout: year in reg 7 is 2-digit year (binary), reg 1 = 0
    REQUIRE(tbread(chip, 7) == 85);  // 1985 → 2-digit year 85
    REQUIRE(tbread(chip, 1) == 0);   // Unused in V126

    // current_datetime should decode year from reg 7
    auto result = chip.current_datetime();
    REQUIRE(result.year == 1985);
}

TEST_CASE("v1.26 WRDONG writes all registers correctly", "[saf3019p][v126][wrdong]") {
    Saf3019p chip;

    // WRDONG write order (v1.26): 7(year via TBSET), 0(month via TSET),
    // SETMFX→3, 6(mins via TSET), 4(hrs via TSET), 2(days via TSET)

    tbset(chip, 7, 4);   // Year offset 4 = 1985 (binary to reg 7)
    tset(chip, 0, 10);   // October (BCD + UC bit to reg 0)
    tset(chip, 3, 10);   // Old month (BCD to reg 3)
    tset(chip, 6, 21);   // Minutes
    tset(chip, 4, 1);    // Hours
    tset(chip, 2, 26);   // Day

    REQUIRE(tread(chip, 6) == 21);
    REQUIRE(tread(chip, 4) == 1);
    REQUIRE(tread(chip, 2) == 26);
    REQUIRE(tread(chip, 0) == 10);
    REQUIRE(tbread(chip, 7) == 4);
}

TEST_CASE("V126 layout: year range extended to 1981-2080", "[saf3019p][v126][layout]") {
    Saf3019p chip;
    chip.set_layout(RegisterLayout::SevenBitYearInR7);

    SECTION("Year 2026 is representable") {
        Saf3019p::DateTime dt{2026, 4, 2, 10, 30};
        REQUIRE(chip.initialise(dt));
        REQUIRE(tbread(chip, 7) == 26);  // 2026 → 2-digit year 26
        auto result = chip.current_datetime();
        REQUIRE(result.year == 2026);
    }

    SECTION("Year 2080 is representable") {
        Saf3019p::DateTime dt{2080, 1, 1, 0, 0};
        REQUIRE(chip.initialise(dt));
        REQUIRE(tbread(chip, 7) == 80);  // 2080 → 2-digit year 80
    }

    SECTION("Year 2099 is representable (2-digit 99)") {
        Saf3019p::DateTime dt{2099, 1, 1, 0, 0};
        REQUIRE(chip.initialise(dt));
        REQUIRE(tbread(chip, 7) == 99);
    }

    SECTION("Year 1980 is out of range") {
        Saf3019p::DateTime dt{1980, 1, 1, 0, 0};
        REQUIRE_FALSE(chip.initialise(dt));
    }

    SECTION("Year 1985 stores as 85") {
        Saf3019p::DateTime dt{1985, 6, 15, 10, 0};
        REQUIRE(chip.initialise(dt));
        REQUIRE(tbread(chip, 7) == 85);
        auto result = chip.current_datetime();
        REQUIRE(result.year == 1985);
    }

    SECTION("Acorn layout rejects year 2026") {
        chip.set_layout(RegisterLayout::FourBitYearInR1);
        Saf3019p::DateTime dt{2026, 4, 2, 10, 30};
        REQUIRE_FALSE(chip.initialise(dt));
    }
}

TEST_CASE("v1.26 TBSET sets every month", "[saf3019p][v126][uc]") {
    Saf3019p chip;
    for (int month = 1; month <= 12; ++month) {
        tset(chip, 0, month);  // sent with UC HIGH
        CHECK(tread(chip, 0) == month);
    }
}

namespace {

struct FileServerDate {
    int year;
    int month;
    int day;
};

// WRDONG, with SETMFX: the old month goes to register 3, with &10 added in a
// leap year before 29 February.
void wrdong(Saf3019p& chip, const FileServerDate& date, int hour, int minute) {
    const bool leap_pending =
        date.year % 4 == 0 && (date.month == 1 || (date.month == 2 && date.day < 29));
    tbset(chip, 7, static_cast<uint8_t>(date.year));
    tset(chip, 0, date.month);
    tset(chip, 3, date.month | (leap_pending ? 0x10 : 0));
    tset(chip, 6, minute);
    tset(chip, 4, hour);
    tset(chip, 2, date.day);
}

// RDDONG, with its year and leap year corrections. They are written back to
// the chip, as the file server does.
FileServerDate rddong(Saf3019p& chip) {
    const int minute = tread(chip, 6);
    const int hour = tread(chip, 4);
    FileServerDate date{0, 0, tread(chip, 2)};
    date.month = tread(chip, 0);
    const int old_month = tread(chip, 3);
    date.year = tbread(chip, 7);

    bool corrected = false;
    if (date.month < (old_month & 0x0F)) {
        date.year = (date.year + 1) % 100;
        corrected = true;
    } else if ((old_month & 0x10) != 0 && date.month >= 3) {
        if (--date.day == 0) {
            --date.month;
            date.day = date.month == 2 ? 29 : (date.month == 4 || date.month == 6 ||
                                               date.month == 9 || date.month == 11) ? 30 : 31;
        }
        corrected = true;
    }
    if (corrected) wrdong(chip, date, hour, minute);
    return date;
}

void check_date(const FileServerDate& date, int year, int month, int day) {
    CHECK(date.year == year);
    CHECK(date.month == month);
    CHECK(date.day == day);
}

}  // namespace

TEST_CASE("v1.26 passes 28 February of a leap year to the 29th", "[saf3019p][v126][leap]") {
    Saf3019p chip;
    chip.set_layout(RegisterLayout::SevenBitYearInR7);
    wrdong(chip, {28, 2, 28}, 23, 59);
    check_date(rddong(chip), 28, 2, 28);

    chip.advance_by_minutes(1);
    check_date(rddong(chip), 28, 2, 29);
    check_date(rddong(chip), 28, 2, 29);  // the correction is kept

    chip.advance_by_minutes(24 * 60);
    check_date(rddong(chip), 28, 3, 1);
    check_date(rddong(chip), 28, 3, 1);
    CHECK(tread(chip, 4) == 0);
    CHECK(tread(chip, 6) == 0);
}

TEST_CASE("v1.26 passes February of a leap year on a clock set by the host",
          "[saf3019p][v126][leap]") {
    Saf3019p chip;
    chip.set_layout(RegisterLayout::SevenBitYearInR7);

    SECTION("from 28 February") {
        REQUIRE(chip.initialise({2028, 2, 28, 23, 59}));
        check_date(rddong(chip), 28, 2, 28);
        chip.advance_by_minutes(1);
        check_date(rddong(chip), 28, 2, 29);
        chip.advance_by_minutes(24 * 60);
        check_date(rddong(chip), 28, 3, 1);
    }

    SECTION("from January") {
        REQUIRE(chip.initialise({2028, 1, 31, 23, 59}));
        check_date(rddong(chip), 28, 1, 31);
        chip.advance_by_minutes(1);
        check_date(rddong(chip), 28, 2, 1);
        chip.advance_by_minutes(28 * 24 * 60);
        check_date(rddong(chip), 28, 2, 29);
    }
}

TEST_CASE("v1.26 passes the end of a year", "[saf3019p][v126][leap]") {
    Saf3019p chip;
    chip.set_layout(RegisterLayout::SevenBitYearInR7);
    wrdong(chip, {27, 12, 31}, 23, 59);
    chip.advance_by_minutes(1);
    check_date(rddong(chip), 28, 1, 1);
    check_date(rddong(chip), 28, 1, 1);
}
