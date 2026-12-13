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

#ifndef BEEBIUM_PIXEL_BATCH_HPP
#define BEEBIUM_PIXEL_BATCH_HPP

#include <bit>
#include <cstdint>

namespace beebium {

// Pixel batch types - stored in pixels[0].x field
enum class PixelBatchType : uint8_t {
    Nothing = 0,      // No video data (blanking)
    Bitmap = 1,       // Standard bitmap modes (0-6)
    Teletext = 2,     // Mode 7 teletext
};

// Video data flags - stored in pixels[1].x field
enum VideoDataFlag : uint8_t {
    VIDEO_FLAG_NONE = 0,
    VIDEO_FLAG_HSYNC = 0x01,      // Horizontal sync active
    VIDEO_FLAG_VSYNC = 0x02,      // Vertical sync active
    VIDEO_FLAG_DISPLAY = 0x04,    // Display enable (visible area)
    VIDEO_FLAG_INTERLACE = 0x08,  // Interlace mode active (frame is two fields)
    VIDEO_FLAG_ODD_FIELD = 0x10,  // Odd field (vs even) in interlace mode
};

// A single pixel with 4-bit RGB and 4-bit metadata
// Layout: bits 0-3: blue, 4-7: green, 8-11: red, 12-15: x (metadata)
struct VideoDataPixelBits {
    uint16_t b : 4;  // Blue (0-15)
    uint16_t g : 4;  // Green (0-15)
    uint16_t r : 4;  // Red (0-15)
    uint16_t x : 4;  // Metadata/type field
};

union VideoDataPixel {
    VideoDataPixelBits bits;
    uint16_t value;

    constexpr VideoDataPixel() : value(0) {}
    constexpr VideoDataPixel(uint16_t v) : value(v) {}
    constexpr VideoDataPixel(uint8_t r, uint8_t g, uint8_t b, uint8_t x = 0)
        : value(static_cast<uint16_t>((b & 0xF) | ((g & 0xF) << 4) |
                                       ((r & 0xF) << 8) | ((x & 0xF) << 12))) {}
};
static_assert(sizeof(VideoDataPixel) == 2, "VideoDataPixel must be 2 bytes");

// 8 pixels packed together (16 bytes) - represents 0.5us of video output
// Can be accessed as two 64-bit values for efficient copying
union PixelBatchArray {
    VideoDataPixel pixels[8];
    uint64_t values[2];

    constexpr PixelBatchArray() : values{0, 0} {}
};
static_assert(sizeof(PixelBatchArray) == 16, "PixelBatchArray must be 16 bytes");

// Optional debug metadata (enabled at compile time)
#ifndef BEEBIUM_VIDEO_TRACK_METADATA
#define BEEBIUM_VIDEO_TRACK_METADATA 0
#endif

#if BEEBIUM_VIDEO_TRACK_METADATA
struct PixelBatchMetadata {
    uint16_t screen_address = 0;  // Screen memory address being read
    uint16_t crtc_address = 0;    // CRTC memory address output
    uint8_t raster_line = 0;      // Current raster line within character
    uint8_t flags = 0;            // Debug flags
};
#endif

// A batch of 8 pixels - 0.5us of video output
// Emitted by the core at 2MHz rate (one per CPU clock cycle)
struct PixelBatch {
    PixelBatchArray pixels;
#if BEEBIUM_VIDEO_TRACK_METADATA
    PixelBatchMetadata metadata;
#endif

    // Set the data type in pixels[0].x
    void set_type(PixelBatchType type) {
        pixels.pixels[0].bits.x = static_cast<uint8_t>(type);
    }

    PixelBatchType type() const {
        return static_cast<PixelBatchType>(pixels.pixels[0].bits.x);
    }

    // Set flags using two 4-bit fields (8 bits total):
    // pixels[1].x = low nibble (HSYNC, VSYNC, DISPLAY, INTERLACE)
    // pixels[3].x = high nibble (ODD_FIELD and future flags)
    void set_flags(uint8_t flags) {
        pixels.pixels[1].bits.x = flags & 0x0F;         // Low nibble
        pixels.pixels[3].bits.x = (flags >> 4) & 0x0F;  // High nibble
    }

    uint8_t flags() const {
        return (pixels.pixels[1].bits.x & 0x0F) |
               ((pixels.pixels[3].bits.x & 0x0F) << 4);
    }

    // Convenience flag accessors
    bool hsync() const { return (flags() & VIDEO_FLAG_HSYNC) != 0; }
    bool vsync() const { return (flags() & VIDEO_FLAG_VSYNC) != 0; }
    bool display_enable() const { return (flags() & VIDEO_FLAG_DISPLAY) != 0; }
    bool odd_field() const { return (flags() & VIDEO_FLAG_ODD_FIELD) != 0; }

    // Pixel count stored in pixels[2].x (1-8, number of valid pixels)
    // This allows variable-width batches for different video modes:
    // - Mode 0: 8 pixels per batch (1bpp, 8 pixels/byte)
    // - Mode 1: 4 pixels per batch (2bpp, 4 pixels/byte)
    // - Mode 2: 2 pixels per batch (4bpp, 2 pixels/byte)
    // - Teletext: 8 pixels per batch (fixed)
    void set_pixel_count(uint8_t count) {
        pixels.pixels[2].bits.x = count & 0x0F;
    }

    uint8_t pixel_count() const {
        uint8_t count = pixels.pixels[2].bits.x;
        return (count > 0 && count <= 8) ? count : 8;  // Default to 8 if not set
    }

    // Scanlines per character row, from CRTC R9 + 1, in pixels[4].x and
    // pixels[5].x. Carried per batch because the CRTC can be reprogrammed
    // mid-frame, so this is the geometry in effect for these pixels rather
    // than for the frame. Reading text off the screen needs it and the video
    // path does not; a value beyond 5 bits cannot arise, R9 being 5 bits wide.
    void set_char_scanlines(uint8_t scanlines) {
        pixels.pixels[4].bits.x = scanlines & 0x0F;
        pixels.pixels[5].bits.x = (scanlines >> 4) & 0x0F;
    }

    uint8_t char_scanlines() const {
        return static_cast<uint8_t>((pixels.pixels[4].bits.x & 0x0F) |
                                    ((pixels.pixels[5].bits.x & 0x0F) << 4));
    }

    // The number of 16MHz pixel clocks this batch occupies on the line, in
    // pixels[6].x (low nibble) and pixels[7].x (high nibble). This is the
    // physical width of the batch independent of how many logical pixels it
    // carries: 8 for a 2MHz character clock (Modes 0-2, and each teletext
    // half-character), 16 for a 1MHz character clock (Modes 3-6). Carried per
    // batch because the Video ULA clock select can change mid-frame, and it is
    // the physical width in effect for these pixels rather than for the frame.
    // The frame renderer needs it to size custom-width modes and borders in a
    // single uniform 16MHz grid; the value 16 needs five bits, hence two
    // nibbles as char_scanlines does.
    void set_display_clocks(uint8_t clocks) {
        pixels.pixels[6].bits.x = clocks & 0x0F;
        pixels.pixels[7].bits.x = (clocks >> 4) & 0x0F;
    }

    // Defaults to 8 (a 2MHz-clock batch) when unset, so a batch built without
    // this datum keeps the original one-batch-is-eight-pixels behaviour.
    uint8_t display_clocks() const {
        uint8_t v = static_cast<uint8_t>((pixels.pixels[6].bits.x & 0x0F) |
                                         ((pixels.pixels[7].bits.x & 0x0F) << 4));
        return v != 0 ? v : 8;
    }

    // The metadata as whole words. Pixel i's x nibble is bits
    // 16 * (i % 4) + 12 to 16 * (i % 4) + 15 of pixels.values[i / 4], so each
    // field above sits at a fixed place in one of the two words, and a
    // producer can OR the metadata into pixels it has built with clear x
    // nibbles, with no read-modify-write of the nibbles one by one. The
    // accessors above read and write the same bits.
    static constexpr uint64_t kMetadataBits = 0xF000'F000'F000'F000ull;
    // The bits of word 0 that hold the flags.
    static constexpr uint64_t kFlagsBits = 0xF000'0000'F000'0000ull;

    // Word 0's flag nibbles (pixels 1 and 3), as set_flags() sets them.
    static constexpr uint64_t flags_word(uint8_t flags) {
        return (static_cast<uint64_t>(flags & 0x0F) << 28) |
               (static_cast<uint64_t>((flags >> 4) & 0x0F) << 60);
    }

    // Word 1 in full: char_scanlines (pixels 4 and 5) and display_clocks
    // (pixels 6 and 7), as set_char_scanlines() and set_display_clocks() set
    // them.
    static constexpr uint64_t geometry_word(uint8_t char_scanlines, uint8_t display_clocks) {
        return (static_cast<uint64_t>(char_scanlines & 0x0F) << 12) |
               (static_cast<uint64_t>((char_scanlines >> 4) & 0x0F) << 28) |
               (static_cast<uint64_t>(display_clocks & 0x0F) << 44) |
               (static_cast<uint64_t>((display_clocks >> 4) & 0x0F) << 60);
    }

    // Fill all 8 pixels with a single color (for blanking, borders, etc.)
    void fill(VideoDataPixel color) {
        for (int i = 0; i < 8; ++i) {
            pixels.pixels[i] = color;
        }
    }

    // Clear to black
    void clear() {
        pixels.values[0] = 0;
        pixels.values[1] = 0;
    }
};

static_assert(std::endian::native == std::endian::little,
              "PixelBatch's metadata words assume pixel 0 in the low bits of values[0]");

#if BEEBIUM_VIDEO_TRACK_METADATA
static_assert(sizeof(PixelBatch) == 24, "PixelBatch with metadata must be 24 bytes");
#else
static_assert(sizeof(PixelBatch) == 16, "PixelBatch must be 16 bytes");
#endif

// The emulated cycle of one vsync rising edge in the pixel stream, numbered by
// the edges the stream's consumer sees (the first is 0), and the machine's
// field count from that edge on. VideoRenderer publishes one per edge
// alongside the pixel queue; FrameRenderer stamps each frame with the cycle
// and field of the edge that completed it.
struct FieldCycle {
    uint64_t edge = 0;
    uint64_t cycle = 0;
    uint64_t field = 0;
};

// Standard BBC Micro physical colors (as 4-bit RGB values)
// The BBC has 8 physical colors: 0-7 map to 3-bit RGB
namespace bbc_colors {
    constexpr VideoDataPixel BLACK   {0, 0, 0};
    constexpr VideoDataPixel RED     {15, 0, 0};
    constexpr VideoDataPixel GREEN   {0, 15, 0};
    constexpr VideoDataPixel YELLOW  {15, 15, 0};
    constexpr VideoDataPixel BLUE    {0, 0, 15};
    constexpr VideoDataPixel MAGENTA {15, 0, 15};
    constexpr VideoDataPixel CYAN    {0, 15, 15};
    constexpr VideoDataPixel WHITE   {15, 15, 15};

    // Physical color lookup table (index 0-7)
    constexpr VideoDataPixel PALETTE[8] = {
        BLACK, RED, GREEN, YELLOW, BLUE, MAGENTA, CYAN, WHITE
    };
}

} // namespace beebium

#endif // BEEBIUM_PIXEL_BATCH_HPP
