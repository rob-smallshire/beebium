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

// The pixel stream, golden: every PixelBatch the VideoRenderer delivers and
// every vsync-edge FieldCycle it stamps, hashed per scene, on the Model B and
// the Master 128. The scenes program the 6845 and the Video ULA directly
// (the CPU idles in a synthetic ROM, interrupts off), so the stream depends
// on nothing but the video path. A changed hash means the video output
// changed: the ring content, not merely its rendering.
//
// Re-record after a deliberate change to the video output: run
// `test_pixel_stream_golden`, and replace each failing scene's constant with
// the hash its failure prints.

#include <catch2/catch_test_macros.hpp>

#include "beebium/Machines.hpp"
#include "beebium/OutputQueue.hpp"
#include "beebium/PixelBatch.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace beebium;

static_assert(std::endian::native == std::endian::little,
              "the hashes are over the batch words as a little-endian host stores them");

namespace {

constexpr uint16_t kCode = 0xC000;

// FNV-1a over 64-bit words, a byte at a time, least significant first.
struct StreamHash {
    uint64_t value = 0xcbf29ce484222325ull;
    uint64_t batches = 0;
    uint64_t edges = 0;

    void word(uint64_t w) {
        for (int i = 0; i < 8; ++i) {
            value ^= (w >> (8 * i)) & 0xFF;
            value *= 0x100000001b3ull;
        }
    }
};

std::string hex(uint64_t v) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%016llx", static_cast<unsigned long long>(v));
    return text;
}

template <typename MachineType>
void boot_idle(MachineType& machine, size_t queue_capacity) {
    // SEI; JMP * at &C000, with the reset vector pointing at it.
    std::vector<uint8_t> mos(0x4000, 0xEA);
    mos[0] = 0x78;
    mos[1] = 0x4C;
    mos[2] = 0x01;
    mos[3] = 0xC0;
    mos[0x3FFC] = kCode & 0xFF;
    mos[0x3FFD] = kCode >> 8;
    machine.memory().load_mos(mos.data(), mos.size());
    machine.memory().enable_video_output(queue_capacity);
    machine.reset();
}

template <typename MachineType>
void crtc(MachineType& machine, const std::vector<uint8_t>& registers) {
    for (size_t r = 0; r < registers.size(); ++r) {
        machine.memory().crtc.write(0, static_cast<uint8_t>(r));
        machine.memory().crtc.write(1, registers[r]);
    }
}

template <typename MachineType>
void crtc_register(MachineType& machine, uint8_t r, uint8_t value) {
    machine.memory().crtc.write(0, r);
    machine.memory().crtc.write(1, value);
}

template <typename MachineType>
void ula(MachineType& machine, uint8_t control) {
    machine.write(0xFE20, control);
    // A palette that differs per logical colour, so every bit of a pixel
    // index shows in the stream.
    for (uint8_t i = 0; i < 16; ++i) {
        machine.write(0xFE21, static_cast<uint8_t>((i << 4) | ((i * 5 + 3) & 0x0F)));
    }
}

template <typename MachineType>
void fill_screen(MachineType& machine, uint32_t seed) {
    uint32_t x = seed;
    for (uint32_t addr = 0x3000; addr < 0x8000; ++addr) {
        x = x * 1664525u + 1013904223u;
        machine.write(static_cast<uint16_t>(addr), static_cast<uint8_t>(x >> 24));
    }
}

// Teletext: lines of control codes in turn, with text and graphics after
// them, so each attribute (colour, graphics, separated, hold, double height,
// flash, conceal, background) meets characters it changes.
template <typename MachineType>
void fill_teletext(MachineType& machine) {
    const std::array<std::vector<uint8_t>, 10> lines = {{
        {0x81, 'R', 'e', 'd', 0x82, 'G', 'r', 'n', 0x87, 'W', 'h', 't'},
        {0x91, 0x7F, 0x35, 0x6A, 0x96, 0x2C, 0x7F, 0x23},
        {0x9A, 0x93, 0x7F, 0x35, 0x6A, 0x99, 0x7F, 0x2C},
        {0x92, 0x7F, 0x9E, 0x83, 0x84, 0x85, 0x7F, 0x9F, 0x86, 0x60},
        {0x8D, 0x83, 'D', 'o', 'u', 'b', 'l', 'e'},
        {0x8D, 0x83, 'D', 'o', 'u', 'b', 'l', 'e'},
        {0x88, 'F', 'l', 'a', 's', 'h', 0x89, 'S', 't', 'e', 'a', 'd', 'y'},
        {0x84, 0x9D, 0x83, 'B', 'g', 0x9C, 'N', 'o', 'b', 'g'},
        {0x98, 'h', 'i', 'd', 0x87, 0x95, 0x9E, 0x7F, 0x9F, 0x80, 0x7F},
        {0x8C, 'N', 'o', 'r', 'm', 0x97, 0x7E, 0x7D, 0x3F},
    }};
    uint32_t x = 7;
    for (uint16_t addr = 0x7C00; addr < 0x8000; ++addr) {
        x = x * 1664525u + 1013904223u;
        machine.write(addr, static_cast<uint8_t>(0x20 + (x >> 24) % 0x60));
    }
    for (size_t row = 0; row < 24; ++row) {
        const auto& line = lines[row % lines.size()];
        for (size_t col = 0; col < line.size(); ++col) {
            machine.write(static_cast<uint16_t>(0x7C00 + row * 40 + col), line[col]);
        }
    }
}

// Run, draining the pixel queue and the edge stamps into the hash after
// every chunk; `drain` false leaves the pixel queue to fill and drop.
template <typename MachineType>
void run_hashed(MachineType& machine, StreamHash& hash, uint64_t cycles, bool drain = true) {
    auto& pixels = *machine.memory().video_output;
    auto& stamps = machine.video_binding().renderer.field_cycles();
    // Fewer cycles than the smallest queue has slots, so a drained queue
    // never drops: one batch a cycle at most.
    constexpr uint64_t kChunk = 2000;
    for (uint64_t done = 0; done < cycles; done += kChunk) {
        machine.run(std::min(kChunk, cycles - done));
        while (true) {
            auto stamp_buffers = stamps.get_consumer_buffer();
            if (stamp_buffers.empty()) break;
            for (const auto& span : {stamp_buffers.a, stamp_buffers.b}) {
                for (const FieldCycle& stamp : span) {
                    hash.word(stamp.edge);
                    hash.word(stamp.cycle);
                    hash.word(stamp.field);
                    ++hash.edges;
                }
            }
            stamps.consume(stamp_buffers.total());
        }
        if (!drain) continue;
        while (true) {
            auto buffers = pixels.get_consumer_buffer();
            if (buffers.empty()) break;
            for (const auto& span : {buffers.a, buffers.b}) {
                for (const PixelBatch& batch : span) {
                    hash.word(batch.pixels.values[0]);
                    hash.word(batch.pixels.values[1]);
                    ++hash.batches;
                }
            }
            pixels.consume(buffers.total());
        }
    }
}

// The 6845 registers R0 to R13 for the MOS's modes, screen start included.
const std::vector<uint8_t> kCrtcMode0 = {127, 80, 98, 0x28, 38, 0, 32, 34, 0x01, 7, 0x67, 8, 0x06, 0x00};
const std::vector<uint8_t> kCrtcMode3 = {127, 80, 98, 0x28, 30, 2, 25, 27, 0x01, 9, 0x67, 9, 0x08, 0x00};
const std::vector<uint8_t> kCrtcMode4 = {63, 40, 49, 0x24, 38, 0, 32, 34, 0x01, 7, 0x67, 8, 0x0B, 0x00};
const std::vector<uint8_t> kCrtcMode6 = {63, 40, 49, 0x24, 30, 2, 25, 27, 0x01, 9, 0x67, 9, 0x0C, 0x00};
const std::vector<uint8_t> kCrtcMode7 = {63, 40, 51, 0x24, 30, 2, 25, 27, 0x93, 18, 0x72, 0x13, 0x28, 0x00};

constexpr uint64_t kField = 40000;  // cycles in a 50 Hz field at 2 MHz

template <typename MachineType>
StreamHash run_scene(const std::function<void(MachineType&, StreamHash&)>& body,
                     size_t queue_capacity = OutputQueue<PixelBatch>::DEFAULT_CAPACITY) {
    MachineType machine;
    boot_idle(machine, queue_capacity);
    StreamHash hash;
    body(machine, hash);
    return hash;
}

template <typename MachineType>
void bitmap(MachineType& m, StreamHash& h, const std::vector<uint8_t>& regs, uint8_t control,
            uint64_t fields = 3) {
    fill_screen(m, 12345);
    crtc(m, regs);
    ula(m, control);
    run_hashed(m, h, fields * kField);
}

struct Expected {
    const char* name;
    uint64_t model_b;
    uint64_t master;
};

// Recorded from the stream with bitmap batches typed Bitmap, before the
// producer was rebuilt.
const Expected kExpected[] = {
    {"mode 0", 0x08be3d823b255831, 0x08be3d823b255831},
    {"mode 1", 0x2b3de01f3abba3e1, 0x2b3de01f3abba3e1},
    {"mode 2", 0x0c90e3d36b62024e, 0x0c90e3d36b62024e},
    {"mode 3", 0x91c921eb073722da, 0x91c921eb073722da},
    {"mode 4", 0x8ffd8706eca003f2, 0x8ffd8706eca003f2},
    {"mode 5", 0xa9234dee343ee246, 0xa9234dee343ee246},
    {"mode 6", 0xa47816c8788b1b43, 0xa47816c8788b1b43},
    {"mode 7", 0xfe8a6d93f6d39062, 0xfe8a6d93f6d39062},
    {"custom width mode 2", 0x974fc9ed93a02fc8, 0x974fc9ed93a02fc8},
    {"mode 1 not interlaced", 0xa3b21feab048d91e, 0xa3b21feab048d91e},
    {"cursor in mode 1", 0x34ecbc9dae83a949, 0x34ecbc9dae83a949},
    {"cursor in mode 7", 0x6b3df76be1eed615, 0x6b3df76be1eed615},
    {"mid-frame R9 and ULA change", 0xadcd463fb916517f, 0xadcd463fb916517f},
    {"mid-frame teletext to bitmap", 0xfb833dee15d868a9, 0xfb833dee15d868a9},
    {"batches dropped from a full queue", 0x06be696d2e5d298b, 0x06be696d2e5d298b},
};

template <typename MachineType>
std::vector<StreamHash> run_all_scenes() {
    using M = MachineType;
    using Body = std::function<void(M&, StreamHash&)>;
    std::vector<std::pair<Body, size_t>> bodies = {
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode0, 0x9C); }, 0},
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode0, 0xD8); }, 0},
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode0, 0xF4); }, 0},
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode3, 0x9C); }, 0},
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode4, 0x88); }, 0},
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode4, 0xC4); }, 0},
        {[](M& m, StreamHash& h) { bitmap(m, h, kCrtcMode6, 0x88); }, 0},
        // Sixty fields, so the flash phase turns over.
        {[](M& m, StreamHash& h) {
             fill_teletext(m);
             crtc(m, kCrtcMode7);
             ula(m, 0x4B);
             run_hashed(m, h, 60 * kField);
         }, 0},
        {[](M& m, StreamHash& h) {
             auto regs = kCrtcMode0;
             regs[1] = 64;
             regs[2] = 90;
             bitmap(m, h, regs, 0xF4);
         }, 0},
        {[](M& m, StreamHash& h) {
             auto regs = kCrtcMode0;
             regs[8] = 0x00;
             bitmap(m, h, regs, 0xD8);
         }, 0},
        {[](M& m, StreamHash& h) {
             fill_screen(m, 12345);
             crtc(m, kCrtcMode0);
             crtc_register(m, 10, 0x06);  // a steady cursor on scanlines 6 and 7
             crtc_register(m, 11, 0x07);
             crtc_register(m, 14, 0x06);
             crtc_register(m, 15, 0x55);
             ula(m, 0xF8);  // MODE 1 with all three cursor segments
             run_hashed(m, h, 3 * kField);
         }, 0},
        {[](M& m, StreamHash& h) {
             fill_teletext(m);
             crtc(m, kCrtcMode7);
             crtc_register(m, 10, 0x12);  // a steady cursor on scanlines 18 and 19
             crtc_register(m, 11, 0x13);
             crtc_register(m, 14, 0x28);
             crtc_register(m, 15, 0x6B);
             ula(m, 0x4B);
             run_hashed(m, h, 3 * kField);
         }, 0},
        {[](M& m, StreamHash& h) {
             fill_screen(m, 999);
             crtc(m, kCrtcMode0);
             ula(m, 0xD8);
             run_hashed(m, h, kField + 17000);
             crtc_register(m, 9, 9);
             ula(m, 0x88);
             run_hashed(m, h, 2 * kField);
         }, 0},
        {[](M& m, StreamHash& h) {
             fill_screen(m, 4242);
             fill_teletext(m);
             crtc(m, kCrtcMode7);
             ula(m, 0x4B);
             run_hashed(m, h, kField + 13000);
             crtc(m, kCrtcMode4);
             ula(m, 0xC4);
             run_hashed(m, h, 2 * kField);
         }, 0},
        // A queue of 4,096 slots left undrained for most of a field drops
        // batches, vsync edges among them; drained again, the stream resumes.
        {[](M& m, StreamHash& h) {
             fill_screen(m, 31337);
             crtc(m, kCrtcMode0);
             ula(m, 0xF4);
             run_hashed(m, h, kField / 2);
             run_hashed(m, h, 2 * kField, false);
             run_hashed(m, h, 2 * kField);
         }, 4096},
    };
    std::vector<StreamHash> hashes;
    for (const auto& [body, capacity] : bodies) {
        hashes.push_back(capacity == 0 ? run_scene<M>(body) : run_scene<M>(body, capacity));
    }
    return hashes;
}

template <typename MachineType>
void check_scenes(const char* machine_name, uint64_t Expected::*expected) {
    const auto hashes = run_all_scenes<MachineType>();
    REQUIRE(hashes.size() == std::size(kExpected));
    for (size_t i = 0; i < hashes.size(); ++i) {
        INFO(machine_name << ", " << kExpected[i].name << ": " << hashes[i].batches << " batches, "
                          << hashes[i].edges << " edges, hash " << hex(hashes[i].value));
        CHECK(hashes[i].batches > 0);
        CHECK(hex(hashes[i].value) == hex(kExpected[i].*expected));
    }
}

// Step until the queue holds a batch, and return the first; the queue is
// drained first, so it is the first batch after whatever came before.
template <typename MachineType>
PixelBatch next_batch(MachineType& machine) {
    auto& pixels = *machine.memory().video_output;
    pixels.consume(pixels.get_consumer_buffer().total());
    for (int i = 0; i < 8; ++i) {
        machine.step();
        auto buffers = pixels.get_consumer_buffer();
        if (!buffers.empty()) return buffers.a[0];
    }
    FAIL("no batch delivered");
    return {};
}

// Step to the next batch that is displayed (or, with `displayed` false, not).
template <typename MachineType>
PixelBatch next_batch_displayed(MachineType& machine, bool displayed) {
    for (int i = 0; i < 200; ++i) {
        PixelBatch batch = next_batch(machine);
        if (batch.display_enable() == displayed) return batch;
    }
    FAIL("no such batch");
    return {};
}

}  // namespace

TEST_CASE("Each batch carries the geometry and mode in effect when it is drawn",
          "[video][metadata]") {
    ModelB m;
    boot_idle(m, OutputQueue<PixelBatch>::DEFAULT_CAPACITY);
    fill_screen(m, 1);
    crtc(m, kCrtcMode0);
    ula(m, 0xD8);  // MODE 1
    m.run(kField + 9000);

    PixelBatch batch = next_batch_displayed(m, true);
    CHECK(batch.type() == PixelBatchType::Bitmap);
    CHECK(batch.char_scanlines() == 8);
    CHECK(batch.display_clocks() == 8);
    CHECK(batch.pixel_count() == 4);

    SECTION("R9 changed mid-frame") {
        crtc_register(m, 9, 9);
        batch = next_batch(m);
        CHECK(batch.char_scanlines() == 10);
        crtc_register(m, 9, 18);
        batch = next_batch(m);
        CHECK(batch.char_scanlines() == 19);
    }
    SECTION("the ULA's clock and line width changed mid-frame") {
        m.write(0xFE20, 0xC4);  // MODE 5: 1 MHz, four pixels
        batch = next_batch_displayed(m, true);
        CHECK(batch.display_clocks() == 16);
        CHECK(batch.pixel_count() == 4);
        m.write(0xFE20, 0x9C);  // MODE 0: 2 MHz, eight pixels
        batch = next_batch_displayed(m, true);
        CHECK(batch.display_clocks() == 8);
        CHECK(batch.pixel_count() == 8);
    }
    SECTION("teletext turned on and off mid-frame") {
        m.write(0xFE20, 0x4B);
        batch = next_batch(m);
        CHECK(batch.type() == PixelBatchType::Teletext);
        CHECK(batch.display_clocks() == 8);
        m.write(0xFE20, 0xD8);
        batch = next_batch_displayed(m, true);
        CHECK(batch.type() == PixelBatchType::Bitmap);
        CHECK(batch.display_clocks() == 8);
    }
    SECTION("the type follows the display signal, line by line") {
        for (int line = 0; line < 4; ++line) {
            batch = next_batch_displayed(m, false);
            CHECK(batch.type() == PixelBatchType::Nothing);
            CHECK(batch.pixel_count() == 4);
            batch = next_batch_displayed(m, true);
            CHECK(batch.type() == PixelBatchType::Bitmap);
        }
    }
}

TEST_CASE("Pixel stream is unchanged on the Model B", "[video][golden]") {
    check_scenes<ModelB>("Model B", &Expected::model_b);
}

TEST_CASE("Pixel stream is unchanged on the Master 128", "[video][golden]") {
    check_scenes<Master128>("Master 128", &Expected::master);
}
