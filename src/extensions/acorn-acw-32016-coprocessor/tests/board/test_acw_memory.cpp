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

// The Workstation board's RAM banks and what lies beyond them, the configuration links, and the
// switches (docs/discussion/acw-32016-board.md sections a, b, c and e).

#include "AcwTestSupport.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using ns32k::BusStatus;

TEST_CASE("RAM keeps bytes and words up to the last byte of 4 MB", "[acw][ram]") {
    FakeTube tube;
    AcwOptions options;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    CHECK(board.ram_bytes() == 4u * 1024u * 1024u);
    board.write(write_cycle(0x3FFFFE, 2), 0xBEEF);
    CHECK(board.read(read_cycle(0x3FFFFE, 2)) == 0xBEEF);
    CHECK(board.read(read_cycle(0x3FFFFF)) == 0xBE);
    board.write(write_cycle(0x1ABCDE), 0x77);
    CHECK(board.peek_ram(0x1ABCDE) == 0x77);
}

TEST_CASE("Above 4 MB writes are lost and reads find nothing driving the bus", "[acw][ram][undriven]") {
    FakeTube tube;
    AcwOptions options;
    options.undriven_byte = 0xA5;  // visible, unlike the default all ones.
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    for (uint32_t address : {0x400000u, 0x500000u, 0x7FFFFEu, 0x800000u, 0xEFFFFEu, 0xF20000u}) {
        INFO("address " << std::hex << address);
        board.write(write_cycle(address, 2), 0x1234);
        CHECK(board.read(read_cycle(address, 2)) == 0xA5A5);
    }
    // And nothing wrapped round into RAM.
    CHECK(board.peek_ram(0x000000) == 0);
    CHECK(board.peek_ram(0x100000) == 0);
}

TEST_CASE("An empty bank reads the pull-up packs' byte and loses writes", "[acw][ram]") {
    FakeTube tube;
    AcwOptions options;
    options.ram_kbytes = 1024;
    SECTION("all ones by default") {
        AcwBoard board(options, tube);
        clear_boot_latch(board);
        board.write(write_cycle(0x100000), 0x12);
        CHECK(board.read(read_cycle(0x100000)) == 0xFF);
        CHECK(board.read(read_cycle(0x3FFFFE, 2)) == 0xFFFF);
        CHECK(board.decode(0x100000, BusStatus::Data, false).device == AcwBoard::Device::EmptyBank);
    }
    SECTION("all zeros with the packs linked to 0V") {
        options.empty_bank_byte = 0x00;
        AcwBoard board(options, tube);
        clear_boot_latch(board);
        CHECK(board.read(read_cycle(0x180000)) == 0x00);
    }
    SECTION("a word that straddles the last fitted byte") {
        AcwBoard board(options, tube);
        clear_boot_latch(board);
        board.poke_ram(0x0FFFFF, 0x34);
        CHECK(board.read(read_cycle(0x0FFFFF, 2)) == 0xFF34);
        CHECK_FALSE(board.poke(0x100000, 1));  // the debugger cannot store where the CPU cannot.
        CHECK(board.poke(0x0FFFFF, 0x56));
    }
}

TEST_CASE("A size probe finds every fitted size from 512 KB to 4 MB", "[acw][ram]") {
    // Pandora's probe steps in 128 KB from 20000 and stops where a marker does not stay (section b:
    // above the fitted RAM nothing stores it); no size repeats, so nothing aliases either. This is
    // the board property the probe relies on; the Pandora banner itself is the machine suite's.
    const int kbytes = GENERATE(512, 1024, 1536, 2048, 2560, 3072, 3584, 4096);
    INFO(kbytes << " KB");
    FakeTube tube;
    AcwOptions options;
    options.ram_kbytes = kbytes;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    uint32_t found = 0;
    for (uint32_t step = 0x20000; step <= 0x800000; step += 0x20000) {
        board.write(write_cycle(0x000000), 0xAA);
        board.write(write_cycle(step), 0x55);
        if (board.read(read_cycle(step)) != 0x55 || board.read(read_cycle(0x000000)) != 0xAA) {
            found = step;
            break;
        }
    }
    CHECK(found == static_cast<uint32_t>(kbytes) * 1024u);
}

TEST_CASE("The configuration links read FF, the high byte undriven", "[acw][links]") {
    FakeTube tube;
    AcwOptions options;
    options.undriven_byte = 0xA5;
    AcwBoard board(options, tube);
    clear_boot_latch(board);
    CHECK(board.config_byte() == 0xFF);  // No shunt on S1 to S8, as both photographed boards.
    CHECK(board.read(read_cycle(0xF90000)) == 0xFF);
    CHECK(board.read(read_cycle(0xF10000)) == 0xFF);  // A19 not decoded.
    CHECK(board.read(read_cycle(0xF90000, 2)) == 0xA5FF);
    CHECK(board.profile().cpu.has_fpu);
    SECTION("the FPU follows link S1") {
        AcwOptions no_fpu = options;
        no_fpu.links = 0xFE;
        AcwBoard plain(no_fpu, tube);
        CHECK_FALSE(plain.profile().cpu.has_fpu);
    }
}

TEST_CASE("The Workstation's settings take their values and refuse others", "[acw][options]") {
    AcwOptions defaults;
    CHECK(defaults.clock_mhz == 10);
    CHECK(defaults.ram_kbytes == 4096);
    CHECK(defaults.refresh_clocks == 64);
    CHECK(defaults.wait == AcwOptions::Wait::Auto);

    AcwOptions o;
    CHECK(set_acw_option(o, "clock", "8"));
    CHECK(o.clock_mhz == 8);
    CHECK(set_acw_option(o, "ram", "1536"));
    CHECK(o.ram_kbytes == 1536);
    CHECK(set_acw_option(o, "refresh", "128"));
    CHECK(o.refresh_clocks == 128);
    CHECK(set_acw_option(o, "wait", "off"));
    CHECK(o.wait == AcwOptions::Wait::Off);
    CHECK(set_acw_option(o, "rom", "/somewhere/pandora.rom"));
    CHECK(set_acw_option(o, "nmi.nesting", "off"));  // a chip switch, shared with the co-processor.

    AcwOptions r;
    for (const auto& [key, value] : {std::pair{"clock", "6"}, std::pair{"clock", "12"}, std::pair{"ram", "128"},
                                     std::pair{"ram", "1000"}, std::pair{"ram", "4608"}, std::pair{"ram", "8192"},
                                     std::pair{"refresh", "32"}, std::pair{"refresh", "256"},
                                     std::pair{"wait", "1"}, std::pair{"wait", "yes"}, std::pair{"cpu", "10"}}) {
        INFO(key << "=" << value);
        CHECK_FALSE(set_acw_option(r, key, value));
    }
    // Every default reads back as a value the table itself accepts.
    for (const AcwOptionRow& row : acw_option_table()) {
        INFO(row.key);
        AcwOptions fresh;
        const std::string text = row.get(defaults);
        CHECK(row.set(fresh, text));
    }
}

TEST_CASE("The wait state follows the manual's rule unless forced", "[acw][options][timing]") {
    AcwOptions o;
    CHECK(o.wait_states() == 1);  // 10 MHz, a 20 MHz crystal: "link if Xtal is > 16Mhz".
    o.clock_mhz = 8;
    CHECK(o.wait_states() == 0);
    o.wait = AcwOptions::Wait::On;
    CHECK(o.wait_states() == 1);
    o.clock_mhz = 10;
    o.wait = AcwOptions::Wait::Off;
    CHECK(o.wait_states() == 0);
}

TEST_CASE("The board's profile carries the clock, refresh and wait state to the core", "[acw][timing]") {
    struct Case {
        int clock;
        int refresh;
        AcwOptions::Wait wait;
        int bus_extra;
    };
    const Case c = GENERATE(Case{10, 64, AcwOptions::Wait::Auto, 1}, Case{8, 64, AcwOptions::Wait::Auto, 0},
                            Case{10, 128, AcwOptions::Wait::Off, 0}, Case{8, 128, AcwOptions::Wait::On, 1});
    INFO(c.clock << " MHz, refresh " << c.refresh);
    AcwOptions o;
    o.clock_mhz = c.clock;
    o.refresh_clocks = c.refresh;
    o.wait = c.wait;
    FakeTube tube;
    AcwBoard board(o, tube);
    const BoardProfile p = board.profile();
    CHECK(p.clock_mhz == c.clock);
    CHECK(p.timing.refresh_count == c.refresh);
    CHECK(p.timing.bus_extra == c.bus_extra);
    CHECK(board.traits(0xFFFFF0, BusStatus::Data, false).extra_clocks == 0);  // booting: ROM.
    clear_boot_latch(board);
    CHECK(board.traits(0xFFFFF0, BusStatus::Data, false).extra_clocks == 2);  // 150 ns at 8 or 10.
}

TEST_CASE("The chip revision is offered on this board too, and reaches the core", "[acw][options][revision]") {
    AcwOptions o;
    CHECK(o.revision == ns32k::ChipRevision::KD);
    REQUIRE(set_acw_option(o, "chip_revision", "R/E"));
    CHECK(o.revision == ns32k::ChipRevision::RE);
    FakeTube tube;
    AcwBoard board(o, tube);
    CHECK(board.profile().cpu.revision == ns32k::ChipRevision::RE);
}

// Its waits come from the TCU on every cycle (wait); the manual shows no link for the ROM alone.
TEST_CASE("This board has no ROM wait setting", "[acw][options]") {
    AcwOptions o;
    CHECK_FALSE(set_acw_option(o, "rom_wait", "1"));
}
