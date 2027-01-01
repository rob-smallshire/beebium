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

// test_acorn_rtc_user_port.cpp
// Drives the Acorn RTC as the user VIA does, through update_port_b(), with the
// data direction register exactly as a file server leaves it: outputs for a
// whole run of register writes, and bit 0 an input only while reading.

#include <catch2/catch_test_macros.hpp>

#include <AcornRtcExtension.hpp>

#include <cstdint>

using namespace beebium;

namespace {

class UserPort {
public:
    // The port as a VIA reset leaves it: every bit an input, the output
    // register clear.
    explicit UserPort(AcornRtcExtension& rtc) : rtc_(rtc) { drive(); }

    void set_direction(std::uint8_t ddr) {
        ddr_ = ddr;
        drive();
    }

    void write_register(int reg, std::uint8_t value) {
        send_address(reg);
        for (int i = 0; i < 7; ++i) send_bit((value >> i) & 1);
        load_pulse();
    }

    std::uint8_t read_register(int reg) {
        set_direction(0x07);
        send_address(reg);
        set_direction(0x06);
        load_pulse();
        output(0x04);
        std::uint8_t value = drive() & 1;
        for (int i = 1; i < 7; ++i) {
            value = static_cast<std::uint8_t>(value | ((output(0x06) & 1) << i));
            output(0x04);
        }
        output(0x00);
        return value;
    }

private:
    std::uint8_t drive() { return rtc_.update_port_b(orb_, ddr_); }
    std::uint8_t output(std::uint8_t orb) {
        orb_ = orb;
        return drive();
    }
    void send_bit(int bit) {
        output(static_cast<std::uint8_t>(0x06 | bit));
        output(static_cast<std::uint8_t>(0x04 | bit));
    }
    void send_address(int reg) {
        for (int i = 0; i < 4; ++i) send_bit(((reg << 1) >> i) & 1);
    }
    void load_pulse() {
        output(0x00);
        output(0x02);
        output(0x00);
    }

    AcornRtcExtension& rtc_;
    std::uint8_t orb_ = 0;
    std::uint8_t ddr_ = 0;
};

constexpr std::uint8_t kMonthCounterBit = 0x40;

}  // namespace

TEST_CASE("acorn-rtc takes consecutive register writes with DDRB left at outputs",
          "[acorn-rtc][user-port]") {
    AcornRtcExtension rtc;
    rtc.chip().set_layout(RegisterLayout::SevenBitYearInR7);
    REQUIRE(rtc.chip().initialise({2026, 12, 31, 23, 58}));
    UserPort port(rtc);

    // The Level 3 File Server 1.26 sets the clock in this order, programming
    // the data direction register once, before the first write.
    port.set_direction(0x07);
    port.write_register(7, 27);
    port.write_register(0, 0x01 | kMonthCounterBit);
    port.write_register(3, 0x01);
    port.write_register(6, 0x21);
    port.write_register(4, 0x10);
    port.write_register(2, 0x15);

    CHECK(port.read_register(7) == 27);
    CHECK(port.read_register(0) == 0x01);
    CHECK(port.read_register(3) == 0x01);
    CHECK(port.read_register(6) == 0x21);
    CHECK(port.read_register(4) == 0x10);
    CHECK(port.read_register(2) == 0x15);
}

TEST_CASE("acorn-rtc takes a write after a read once DDRB returns to outputs",
          "[acorn-rtc][user-port]") {
    AcornRtcExtension rtc;
    rtc.chip().set_layout(RegisterLayout::SevenBitYearInR7);
    REQUIRE(rtc.chip().initialise({2026, 6, 15, 10, 20}));
    UserPort port(rtc);

    CHECK(port.read_register(4) == 0x10);
    CHECK(port.read_register(6) == 0x20);

    port.set_direction(0x07);
    port.write_register(4, 0x11);
    port.write_register(6, 0x35);

    CHECK(port.read_register(4) == 0x11);
    CHECK(port.read_register(6) == 0x35);
    CHECK(port.read_register(2) == 0x15);
}
