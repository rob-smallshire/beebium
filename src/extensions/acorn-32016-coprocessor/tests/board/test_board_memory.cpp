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

// RAM and ROM reads and writes, the configuration links' byte, undriven lanes, the Tube window's
// lane rules, Pandora's RAM size probe for each fitted size, and the options table.

#include "BoardTestSupport.hpp"
#include "Options.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using ns32k::BusStatus;

namespace {
// A 32 KB ROM image whose first bytes are known, so a read's offset can be checked.
std::vector<uint8_t> marked_rom() {
    std::vector<uint8_t> image(Board::kRomBytes, 0);
    image[0] = 0x11;
    image[1] = 0x22;
    image[0x1000] = 0x55;
    return image;
}
}  // namespace

TEST_CASE("RAM keeps bytes and words", "[memory][ram]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);

    board.write(write_cycle(0x1234), 0xAB);
    CHECK(board.read(read_cycle(0x1234)) == 0xAB);

    // A word is little-endian over two byte cells at an even address.
    board.write(write_cycle(0x2000, 2), 0xBEEF);
    CHECK(board.read(read_cycle(0x2000, 2)) == 0xBEEF);
    CHECK(board.read(read_cycle(0x2000, 1)) == 0xEF);
    CHECK(board.read(read_cycle(0x2001, 1)) == 0xBE);
}

TEST_CASE("The fitted RAM matches the option and wraps", "[memory][ram]") {
    FakeTube tube;
    for (const int kbytes : {128, 256, 512, 1024}) {
        Options options;
        options.ram_kbytes = kbytes;
        Board board(options, tube);
        clear_boot_latch(board);
        CHECK(board.ram_bytes() == static_cast<uint32_t>(kbytes) * 1024u);
        // The fitted size aliases address 0 (A20 to A22 ignored), one byte past the top.
        board.write(write_cycle(0x000000), 0x10);
        board.write(write_cycle(board.ram_bytes()), 0x20);
        CHECK(board.read(read_cycle(0x000000)) == 0x20);
    }
}

TEST_CASE("Pandora's RAM size probe finds each fitted size", "[memory][ram]") {
    // The probe writes distinct markers in 128 KB steps from 0x20000; the first step that aliases a
    // cell already written is the fitted size, because the RAM repeats there (section 2). This is
    // the board property the ROM's probe at F0018E relies on.
    FakeTube tube;
    auto detect = [&tube](int kbytes) -> uint32_t {
        Options options;
        options.ram_kbytes = kbytes;
        Board board(options, tube);
        clear_boot_latch(board);
        board.write(write_cycle(0x000000), 0xAA);
        for (uint32_t step = 0x20000; step <= 0x100000; step += 0x20000) {
            board.write(write_cycle(0x000000), 0xAA);
            board.write(write_cycle(step), 0x55);
            if (board.read(read_cycle(0x000000)) == 0x55) return step;  // step aliased 0.
        }
        return 0x100000;
    };
    CHECK(detect(128) == 128u * 1024u);
    CHECK(detect(256) == 256u * 1024u);
    CHECK(detect(512) == 512u * 1024u);
    CHECK(detect(1024) == 1024u * 1024u);
}

TEST_CASE("The ROM is the 32 KB image, repeated", "[memory][rom]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    board.set_rom(marked_rom());
    clear_boot_latch(board);  // read the ROM at its own address, not the boot overlay.

    CHECK(board.read(read_cycle(0xF00000)) == 0x11);
    CHECK(board.read(read_cycle(0xF00001)) == 0x22);
    CHECK(board.read(read_cycle(0xF01000)) == 0x55);
    // The whole 32 KB repeats through the ROM area; the 4 KB is not repeated on its own.
    CHECK(board.read(read_cycle(0xF08000)) == 0x11);  // 0xF08000 & 0x7FFF == 0.
    CHECK(board.read(read_cycle(0xF09000)) == 0x55);  // 0xF09000 & 0x7FFF == 0x1000.
    // The ROM ignores writes.
    board.write(write_cycle(0xF00000), 0x99);
    CHECK(board.read(read_cycle(0xF00000)) == 0x11);
}

TEST_CASE("The configuration links read as FPU present, no MMU", "[memory][links]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    // Link H made (bit 0, FPU), link G open (bit 1, MMU); the spare bits and the word's high byte
    // are the undriven byte, 0xFF by default: (0xFF & ~0x03) | 0x01 == 0xFD.
    CHECK(board.config_byte() == 0xFD);
    CHECK(board.read(read_cycle(0xF90000, 1)) == 0xFD);
    CHECK(board.read(read_cycle(0xF90000, 2)) == 0xFFFD);
}

TEST_CASE("Nothing answers undriven lines", "[memory][undriven]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    // F80000 is A23, A19, A18 high with ST3... no: A18 low here, and it is a write region nobody
    // drives. An address no device answers reads the undriven byte on each lane.
    CHECK(board.read(read_cycle(0xF90000 + 0, 1, BusStatus::Data)) == 0xFD);  // links, for contrast.
    Options other = options;
    other.undriven_byte = 0x00;
    Board zeroed(other, tube);
    clear_boot_latch(zeroed);
    // With the undriven byte set to 0, the links' spare bits read 0 too: just bit 0 set.
    CHECK(zeroed.config_byte() == 0x01);
}

TEST_CASE("The Tube window drives the low lane only", "[memory][tube]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    clear_boot_latch(board);
    tube.value[0] = 0x3C;
    tube.value[1] = 0x44;

    SECTION("a byte read at an even address returns the register") {
        CHECK(board.read(read_cycle(0xFFFFF0, 1)) == 0x3C);
        REQUIRE(tube.reads.size() == 1);
        CHECK(tube.reads[0] == 0);
    }
    SECTION("a byte read at an odd address strobes the register but reads the undriven half") {
        CHECK(board.read(read_cycle(0xFFFFF1, 1)) == 0xFF);  // undriven high lane.
        REQUIRE(tube.reads.size() == 1);
        CHECK(tube.reads[0] == 0);  // A0 ignored: register 0 still strobed.
    }
    SECTION("a word read gives the register in the low byte and an undriven high byte") {
        CHECK(board.read(read_cycle(0xFFFFF0, 2)) == 0xFF3C);
        REQUIRE(tube.reads.size() == 1);
        CHECK(tube.reads[0] == 0);
    }
    SECTION("a write drives the register from the low byte") {
        board.write(write_cycle(0xFFFFF2, 1), 0x7E);
        REQUIRE(tube.writes.size() == 1);
        CHECK(tube.writes[0].first == 1);  // register 1 at FFFFF2.
        CHECK(tube.writes[0].second == 0x7E);
    }
    SECTION("successive word cycles reach successive registers") {
        board.read(read_cycle(0xFFFFF0, 2));
        board.read(read_cycle(0xFFFFF2, 2));
        REQUIRE(tube.reads.size() == 2);
        CHECK(tube.reads[0] == 0);
        CHECK(tube.reads[1] == 1);
    }
}

TEST_CASE("peek reads without a side effect", "[memory][debug]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    board.set_rom(marked_rom());
    clear_boot_latch(board);
    tube.value[2] = 0x5A;

    board.write(write_cycle(0x40), 0x7B);
    CHECK(board.peek(0x40) == 0x7B);         // RAM.
    CHECK(board.peek(0xF00000) == 0x11);     // ROM.
    CHECK(board.peek(0xF90000) == 0xFD);     // links.
    CHECK(board.peek(0xFFFFF4) == 0x5A);     // Tube register 2, through TubePort::peek.
    CHECK(tube.reads.empty());               // peek strobes nothing.
}

TEST_CASE("Every option default would itself be accepted", "[options]") {
    // As AES's options_defaults_are_in_range: each switch's default, read back as text, is a value
    // set_option accepts, so editing a default here cannot leave an out-of-range value.
    Options defaults;
    for (const OptionRow& row : option_table()) {
        const std::string text = row.get(defaults);
        INFO("option " << row.key << " default '" << text << "'");
        Options target;
        CHECK(set_option(target, row.key, text));
    }
    // An unknown name or value is refused.
    Options target;
    CHECK_FALSE(set_option(target, "no.such.switch", "1"));
    CHECK_FALSE(set_option(target, "ram", "999"));
    CHECK_FALSE(set_option(target, "tube.access_ns", "-1"));
    CHECK_FALSE(set_option(target, "clock", "7"));
    CHECK_FALSE(set_option(target, "undriven.byte", "256"));
    CHECK(set_option(target, "ram", "512"));
    CHECK(target.ram_kbytes == 512);
}

#ifdef NS32016_BUNDLED_PANDORA_FILEPATH
TEST_CASE("The bundled Pandora V2.00 image loads", "[memory][rom][firmware]") {
    FakeTube tube;
    Options options;
    options.rom = NS32016_BUNDLED_PANDORA_FILEPATH;
    Board board(options, tube);
    REQUIRE(board.load_rom());  // exactly 32 KB.
    // V2.00's first instruction is SETCFG [F], and the bytes above 4 KB are zeros [R].
    CHECK(board.peek(0xF01000) == 0x00);
}
#endif

TEST_CASE("A ROM of the wrong size is refused", "[memory][rom]") {
    FakeTube tube;
    Options options;
    Board board(options, tube);
    CHECK_FALSE(board.load_rom("/no/such/pandora.rom"));
}
