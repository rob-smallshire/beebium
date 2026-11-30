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

#include <array>
#include <cstdint>
#include <cstring>

#include <beebium/TeletextGrid.hpp>
#include <cmath>
#include "PixelBatch.hpp"
#include "TeletextFont.hpp"

namespace beebium {

// Teletext character set types
enum class TeletextCharset : uint8_t {
    Alpha = 0,
    ContiguousGraphics = 1,
    SeparatedGraphics = 2
};

// Pre-computed expanded font table
// teletext_expanded_font[aa][charset][char][row]
// - aa: 0 = no antialiasing, 1 = antialiased
// - charset: Alpha, ContiguousGraphics, SeparatedGraphics
// - char: 96 printable characters (0x20-0x7F)
// - row: 20 rows (10 font rows × 2 for scanline doubling)
// Each row is 12 bits wide (6 original pixels × 2 for horizontal doubling)
inline uint16_t TELETEXT_EXPANDED_FONT[2][3][96][20];

// Gamma-corrected blend table for 6→8 pixel expansion
// blend_table[a][b] = gamma_correct((a + 2*b) / 3)
inline uint8_t TELETEXT_BLEND_TABLE[16][16];

// Raw font data is defined in TeletextFont.hpp

// Initialize the expanded font and blend tables at startup
struct TeletextFontInit {
    static constexpr double GAMMA = 2.2;

    TeletextFontInit() {
        init_blend_table();
        init_expanded_font();
    }

private:
    // Get raw font byte for a character
    static uint8_t get_raw_font_byte(TeletextCharset charset, uint8_t ch, unsigned row);

    // Get graphics character row (sixel pattern)
    static uint8_t get_graphics_row(uint8_t ch, unsigned row, bool separated);

    // Expand 6-bit font row to 12 bits (horizontal pixel doubling)
    static uint16_t get_doubled_row(TeletextCharset charset, uint8_t ch, unsigned y);

    // Apply antialiasing to doubled row
    static uint16_t get_aa_row(TeletextCharset charset, uint8_t ch, unsigned y);

    // Check if character should be antialiased
    static bool should_antialias(TeletextCharset charset, uint8_t ch);

    void init_blend_table() {
        for (int a = 0; a < 16; ++a) {
            for (int b = 0; b < 16; ++b) {
                // Gamma-correct blend: (a + 2*b) / 3 in linear space
                double a_linear = std::pow(a / 15.0, GAMMA);
                double b_linear = std::pow(b / 15.0, GAMMA);
                double blended = std::pow((a_linear + b_linear * 2) / 3.0, 1.0 / GAMMA);
                TELETEXT_BLEND_TABLE[a][b] = static_cast<uint8_t>(blended * 15.0 + 0.5);
            }
        }
    }

    void init_expanded_font() {
        for (int charset_idx = 0; charset_idx < 3; ++charset_idx) {
            auto charset = static_cast<TeletextCharset>(charset_idx);
            for (int ch = 0; ch < 96; ++ch) {
                for (int y = 0; y < 20; ++y) {
                    // Non-AA version
                    TELETEXT_EXPANDED_FONT[0][charset_idx][ch][y] =
                        get_doubled_row(charset, static_cast<uint8_t>(ch + 32), y);
                    // AA version
                    TELETEXT_EXPANDED_FONT[1][charset_idx][ch][y] =
                        get_aa_row(charset, static_cast<uint8_t>(ch + 32), y);
                }
            }
        }
    }
};

// Global initializer (runs at startup)
inline TeletextFontInit g_teletext_font_init;

// Font data is now in TeletextFont.hpp with visual bit ordering (bit 5 = leftmost)
// The reverse_6bits() function converts to SAA5050's internal format (bit 0 = leftmost)

// Implementation of TeletextFontInit static methods
inline uint8_t TeletextFontInit::get_graphics_row(uint8_t ch, unsigned row, bool separated) {
    // Sixel layout: bits 0,1 = top, 2,3 = middle, 4,6 = bottom
    uint8_t lmask, rmask;
    if (row < 3) {
        lmask = 0x01;
        rmask = 0x02;
    } else if (row < 7) {
        lmask = 0x04;
        rmask = 0x08;
    } else {
        lmask = 0x10;
        rmask = 0x40;
    }

    uint8_t result = 0;
    if (ch & lmask) result |= 0x07;  // Left 3 bits
    if (ch & rmask) result |= 0x38;  // Right 3 bits

    if (separated) {
        result &= ~0x09;  // Blank columns 0 and 3
        if (row == 2 || row == 6 || row == 9) {
            result = 0;
        }
    }
    return result;
}

inline uint8_t TeletextFontInit::get_raw_font_byte(TeletextCharset charset, uint8_t ch, unsigned row) {
    if (row >= 10) return 0;
    if (ch < 32 || ch >= 128) return 0;

    if (charset == TeletextCharset::Alpha) {
        // Use pre-reversed font data (computed at compile time)
        return TELETEXT_FONT_REVERSED[ch - 32][row];
    } else if (ch & 0x20) {
        // Graphics character with bit 5 set (0x20-0x3F, 0x60-0x7F) - use sixel graphics
        bool separated = (charset == TeletextCharset::SeparatedGraphics);
        return get_graphics_row(ch, row, separated);
    } else {
        // Alpha character in graphics mode (0x40-0x5F range) - use font
        return TELETEXT_FONT_REVERSED[ch - 32][row];
    }
}

inline bool TeletextFontInit::should_antialias(TeletextCharset charset, uint8_t ch) {
    if (charset == TeletextCharset::Alpha) {
        return true;  // Always AA alpha characters
    }
    // For graphics, only AA if bit 5 is clear (actual graphics, not alpha)
    return !(ch & 0x20);
}

inline uint16_t TeletextFontInit::get_doubled_row(TeletextCharset charset, uint8_t ch, unsigned y) {
    if (y >= 20) return 0;

    // Vertical doubling: y/2 gives the original font row
    uint8_t byte = get_raw_font_byte(charset, ch, y / 2);

    // Horizontal doubling: each of 6 bits becomes 2 adjacent bits
    uint16_t w = 0;
    for (int i = 0; i < 6; ++i) {
        if (byte & (1 << i)) {
            w |= (3 << (i * 2));  // Set 2 adjacent bits
        }
    }
    return w;
}

inline uint16_t TeletextFontInit::get_aa_row(TeletextCharset charset, uint8_t ch, unsigned y) {
    if (!should_antialias(charset, ch)) {
        return get_doubled_row(charset, ch, y);
    }

    uint16_t a = get_doubled_row(charset, ch, y);
    // Adjacent row: y-1 for even rows, y+1 for odd rows
    unsigned adj_y = y - 1 + (y % 2) * 2;
    uint16_t b = get_doubled_row(charset, ch, adj_y);

    // B2's AA formula: add a pixel where current row has pixel,
    // adjacent row has pixel, but adjacent row's neighbor doesn't
    return a | (a >> 1 & b & ~(b >> 1)) | (a << 1 & b & ~(b << 1));
}

// SAA5050 Teletext character generator chip
//
// The chip keeps its own count of which of a character's ten lines it is
// drawing; it never sees the 6845's row address apart from RA0. On the BBC
// Micro three 6845 outputs drive that count:
//
//   DEW  <- VSYNC    the trailing edge clears the line count and starts the
//                    first character row (and the top half of double height)
//   LOSE <- DISPTMG  the trailing edge, at the end of each displayed line,
//                    advances the line count; the tenth ends the character row
//   CRS  <- RA0      selects a glyph line's rounded partner, which is how the
//                    two interlaced fields draw the in-between lines
//
// So a character row is ten displayed lines whatever R9 says, and the glyph
// line drawn is 2 x line + CRS of the twenty in the expanded font. With the
// standard interlace sync and video (R9=18, RA 0,2,..18 or 1,3,..19) that is
// exactly the row address; with the interlace off (R9=9, RA 0..9) it still
// walks all ten font lines rather than the top half of them.
class Saa5050 {
public:
    // Lines in a character row, counted by the chip.
    static constexpr uint8_t ROW_LINES = 10;

    Saa5050() {
        reset();
    }

    void reset() {
        m_line = 0;
        m_crs = false;
        m_frame = 0;
        m_fg = 7;
        m_bg = 0;
        m_charset = TeletextCharset::Alpha;
        m_graphics_charset = TeletextCharset::ContiguousGraphics;
        m_conceal = false;
        m_hold = false;
        m_text_visible = true;
        m_frame_flash_visible = true;
        m_any_double_height = false;
        m_raster_shift = 0;
        m_raster_offset = 0;
        m_held = {};
        m_capture_row = 0;
        m_capture_column = 0;
        m_display_started = false;
        m_picture_started = false;
        m_picture_line = 0;
        m_write_index = 0;  // No pipeline delay - output immediately
        m_read_index = 0;
        std::memset(m_output, 0, sizeof(m_output));
    }

    // CRS (character rounding select), from the 6845's RA0. Call each tick.
    void set_crs(bool level) { m_crs = level; }

    // Feed a byte from screen memory (character code or control code)
    // dispen: 1 if display is enabled, 0 for blanking
    // cursor: true if cursor is active at this position (from CRTC)
    // Writes 2 Output entries (left and right halves of the 12-bit expanded font row)
    void byte(uint8_t value, uint8_t dispen, bool cursor = false) {
        value &= 0x7F;

        // The foreground is latched before a control code acts, so colour
        // codes are Set-After: a held mosaic in a colour code's own cell is
        // drawn in the old colour. The background is taken after, so the
        // background codes are Set-At.
        const uint8_t fg = m_fg;

        uint16_t data;  // 12-bit expanded font row
        bool flashing;  // hidden by flash in this cell's phase
        bool concealed;
        // For a control code showing a held mosaic, that mosaic's code and
        // character set; 0 when the cell shows a space.
        uint8_t shown_character = 0;
        TeletextCharset shown_charset = m_charset;

        if (value < 32) {
            // Control code - display as space (or held graphics)
            HeldMosaic shown = m_hold ? m_held : HeldMosaic{};

            // A held mosaic flashes like the text around it. The flash state
            // is the one before the code acts, so FLASH is Set-After, except
            // that STEADY is Set-At: its own cell is already steady.
            flashing = !m_text_visible && value != 0x09;

            // A colour code ends concealment only after its own cell, which
            // stays concealed; CONCEAL conceals its own cell too.
            const bool concealed_before = m_conceal;

            // Process control code (may change what the cell shows)
            process_control_code(value, shown);

            concealed = concealed_before || m_conceal;
            data = flashing || concealed ? 0 : shown.data;

            // The SAA5050 forgets the held mosaic at any control code shown
            // while hold is off.
            if (!m_hold) {
                m_held = {};
            }
            shown_character = shown.character;
            shown_charset = shown.charset;
        } else {
            // Display character using pre-computed expanded AA font
            uint8_t glyph_raster = (glyph_line() + m_raster_offset) >> m_raster_shift;

            uint16_t glyph = 0;
            if (glyph_raster < 20) {
                int charset_idx = static_cast<int>(m_charset);
                glyph = TELETEXT_EXPANDED_FONT[1][charset_idx][value - 32][glyph_raster];
            }

            // The held memory keeps the mosaic itself, whatever the flash
            // phase, so a mosaic held while flashing is shown whole once
            // STEADY is reached.
            if ((value & 0x20) && m_charset != TeletextCharset::Alpha) {
                if (!m_conceal) {
                    m_held = {glyph, value, m_charset};
                }
            }

            flashing = !m_text_visible;
            concealed = m_conceal;
            data = flashing || concealed ? 0 : glyph;
        }

        if (!dispen) {
            data = 0;
        }

        capture_cell(value, dispen, cursor, fg, flashing, concealed, shown_character, shown_charset);

        // Write 2 Output entries: left 6 bits and right 6 bits
        Output* output = &m_output[m_write_index & 7];
        output->fg = fg;
        output->bg = m_bg;
        output->data = static_cast<uint8_t>(data & 0x3F);  // Left 6 bits
        output->cursor = cursor;

        m_write_index = (m_write_index + 1) & 7;

        output = &m_output[m_write_index & 7];
        output->fg = fg;
        output->bg = m_bg;
        output->data = static_cast<uint8_t>((data >> 6) & 0x3F);  // Right 6 bits
        output->cursor = cursor;

        m_write_index = (m_write_index + 1) & 7;
    }

    // What the chip draws for one half-character: colours, six font bits and
    // whether the cursor is on it.
    struct Output {
        uint8_t fg;     // Foreground color index (0-7)
        uint8_t bg;     // Background color index (0-7)
        uint8_t data;   // 6 bits of expanded font row
        bool cursor;    // Cursor active for this half-character
    };

    // Emit pixels for half a character (8 output pixels from 6 font bits)
    void emit_pixels(PixelBatch& batch, const VideoDataPixel* palette) {
        draw_half_character(m_output[m_read_index], batch, palette);
        batch.set_type(PixelBatchType::Teletext);
        m_read_index = (m_read_index + 1) & 7;
    }

    // Draw one half-character's 8 pixels, exactly as
    // draw_half_character_reference() does. Most half-characters are one
    // colour throughout -- every blank cell, every blanking and border clock
    // -- and for those all six decoded pixels are the same colour c, so the
    // expansion below is c and blend(c, c) in its fixed pattern: drawn here
    // with one blend instead of decoding six bits and blending four times.
    static void draw_half_character(const Output& output, PixelBatch& batch,
                                    const VideoDataPixel* palette) {
        const bool uniform = output.data == 0 || output.fg == output.bg;
        if (!uniform || output.cursor) {
            draw_half_character_reference(output, batch, palette);
            return;
        }
        const VideoDataPixel c = palette[output.bg];
        const VideoDataPixel cc = blend(c, c);
        auto* pixels = batch.pixels.pixels;
        pixels[0] = c;
        pixels[1] = cc;
        pixels[2] = cc;
        pixels[3] = c;
        pixels[4] = c;
        pixels[5] = cc;
        pixels[6] = cc;
        pixels[7] = c;
    }

    // Draw one half-character's 8 pixels by decoding the six font bits to
    // colours and expanding them to eight with gamma-corrected blending:
    // pixel 0=p0, 1=blend(p0,p1), 2=blend(p2,p1), 3=p2, 4=p3, 5=blend(p3,p4),
    // 6=blend(p5,p4), 7=p5. The reference draw_half_character() must match.
    static void draw_half_character_reference(const Output& output, PixelBatch& batch,
                                              const VideoDataPixel* palette) {
        VideoDataPixel bg_color = palette[output.bg];
        VideoDataPixel fg_color = palette[output.fg];
        uint8_t data = output.data;

        // Decode 6 font bits to fg/bg colors
        VideoDataPixel p[6];
        for (int i = 0; i < 6; ++i) {
            p[i] = (data >> i) & 1 ? fg_color : bg_color;
        }

        // Expand 6 pixels → 8 with weighted averaging
        // Pattern: 000 011 112 222 333 344 445 555
        batch.pixels.pixels[0] = p[0];           // Pure pixel 0
        batch.pixels.pixels[1] = blend(p[0], p[1]); // 1/3 p0 + 2/3 p1
        batch.pixels.pixels[2] = blend(p[2], p[1]); // 1/3 p2 + 2/3 p1
        batch.pixels.pixels[3] = p[2];           // Pure pixel 2
        batch.pixels.pixels[4] = p[3];           // Pure pixel 3
        batch.pixels.pixels[5] = blend(p[3], p[4]); // 1/3 p3 + 2/3 p4
        batch.pixels.pixels[6] = blend(p[5], p[4]); // 1/3 p5 + 2/3 p4
        batch.pixels.pixels[7] = p[5];           // Pure pixel 5

        // Apply cursor XOR if active (inverts RGB, same as VideoUla)
        if (output.cursor) {
            for (int i = 0; i < 8; ++i) {
                batch.pixels.pixels[i].value ^= 0x0FFF;  // Invert RGB (12-bit)
            }
        }
    }

    // Blend two pixels using the gamma-corrected table: 1/3 a + 2/3 b.
    static VideoDataPixel blend(VideoDataPixel a, VideoDataPixel b) {
        VideoDataPixel result;
        result.bits.r = TELETEXT_BLEND_TABLE[a.bits.r][b.bits.r];
        result.bits.g = TELETEXT_BLEND_TABLE[a.bits.g][b.bits.g];
        result.bits.b = TELETEXT_BLEND_TABLE[a.bits.b][b.bits.b];
        result.bits.x = 0;
        return result;
    }

    // LOSE leading edge: the start of a displayed line.
    void start_of_line() {
        if (!m_picture_started) {
            // The first displayed line of the frame: the picture's line 0.
            m_picture_started = true;
            m_picture_line = 0;
        }
        m_capture_column = 0;
        m_conceal = false;
        m_fg = 7;
        m_bg = 0;
        m_graphics_charset = TeletextCharset::ContiguousGraphics;
        m_charset = TeletextCharset::Alpha;
        m_held = {};
        m_hold = false;
        m_text_visible = true;
        m_raster_shift = 0;

        m_read_index = 0;
        m_write_index = 0;  // No pipeline delay - output immediately
        std::memset(m_output, 0, sizeof(m_output));
    }

    // LOSE trailing edge: the end of a displayed line. Advances the line
    // count; the tenth line ends the character row, so the cells that follow
    // belong to the next row of the grid, and a row that asked for double
    // height is followed by its bottom half.
    void end_of_line() {
        m_bg = 0;
        ++m_picture_line;

        if (++m_line < ROW_LINES) {
            return;
        }
        m_line = 0;
        ++m_capture_row;

        if (m_any_double_height) {
            if (m_raster_offset == 0) {
                // Transition from top half to bottom half
                m_raster_offset = 20;
            } else {
                // Transition from bottom half back to top
                m_raster_offset = 0;
                m_any_double_height = false;
            }
        }
    }

    // DEW leading edge: a field has ended. Publishes the captured page and
    // steps the flash cycle.
    void vsync() {
        if (m_teletext_grid) {
            m_teletext_grid->swap();
        }
        m_capture_row = 0;
        m_display_started = false;
        m_picture_started = false;
        ++m_frame;
        if (m_frame >= 64) {
            m_frame = 0;
        }
        m_frame_flash_visible = m_frame >= 16;
    }

    // DEW trailing edge: the next field begins on the first line of its first
    // character row, in the top half of any double height. Clearing here
    // rather than on the leading edge keeps the count in step even when lines
    // are displayed during VSYNC.
    void end_of_vsync() {
        m_line = 0;
        m_any_double_height = false;
        m_raster_offset = 0;
    }

    // Attach a grid to capture displayed cells into, or nullptr to stop.
    //
    // Capture is a parallel path: it records what each cell displayed after
    // control codes have been resolved, and does not touch the pixel output.
    // When no grid is attached the cost is one null check per character.
    void set_teletext_grid(TeletextGrid* grid) { m_teletext_grid = grid; }

    [[nodiscard]] TeletextGrid* teletext_grid() const { return m_teletext_grid; }

    // State accessors
    [[nodiscard]] uint8_t foreground() const { return m_fg; }
    [[nodiscard]] uint8_t background() const { return m_bg; }
    // The chip's own line within the character row, 0-9.
    [[nodiscard]] uint8_t line() const { return m_line; }
    [[nodiscard]] bool crs() const { return m_crs; }
    // The line of the twenty-line expanded glyph being drawn: each font line
    // and its rounded partner, the partner chosen by CRS.
    [[nodiscard]] uint8_t glyph_line() const {
        return static_cast<uint8_t>(2 * m_line + (m_crs ? 1 : 0));
    }
    [[nodiscard]] TeletextCharset charset() const { return m_charset; }
    // The set the graphics codes select at this point of the line: contiguous
    // or separated (Contiguous/Separated Graphics).
    [[nodiscard]] TeletextCharset graphics_charset() const { return m_graphics_charset; }
    // Text is hidden by Flash at this point of the line: the Flash attribute
    // is set and the flash cycle is in its hidden phase.
    [[nodiscard]] bool text_hidden_by_flash() const { return !m_text_visible; }
    // The flash cycle: the field count, 0-63, stepped at each DEW leading edge
    // (vsync()), and whether flashing characters show on this field (they are
    // hidden for the first 16 fields of the cycle).
    [[nodiscard]] uint8_t flash_field() const { return m_frame; }
    [[nodiscard]] bool flash_visible() const { return m_frame_flash_visible; }
    // Conceal Display and Hold Graphics, as set at this point of the line, and
    // the character code of the mosaic Hold Graphics shows.
    [[nodiscard]] bool conceal() const { return m_conceal; }
    [[nodiscard]] bool hold() const { return m_hold; }
    [[nodiscard]] uint8_t held_character() const { return m_held.character; }
    // Double Height: set at this point of the line, set anywhere on the row so
    // far, and whether this row is the bottom half of a double-height row.
    [[nodiscard]] bool double_height() const { return m_raster_shift != 0; }
    [[nodiscard]] bool row_has_double_height() const { return m_any_double_height; }
    [[nodiscard]] bool double_height_bottom_half() const { return m_raster_offset != 0; }

private:
    // The mosaic Hold Graphics shows: the glyph line it drew, its code and
    // the character set it was drawn in, which keeps its separation. A
    // character of 0 means nothing is held.
    struct HeldMosaic {
        uint16_t data = 0;  // 12-bit expanded font row
        uint8_t character = 0;
        TeletextCharset charset = TeletextCharset::ContiguousGraphics;
    };

    // Output entry stores 6 bits of font data plus colors and cursor state
    // Each character produces 2 Output entries (left half and right half)
    // Record what this cell displayed, into the attached grid.
    //
    // Called after control-code processing, so the attributes are the ones in
    // effect at this cell. For a control code the cell records the code itself
    // plus is_control_code, and for one displaying held graphics the character
    // is the held graphics code -- what a reader sees is what was on screen.
    //
    // Runs on every scanline of a character row, overwriting the same cell with
    // identical values each time. Capturing only the first scanline would be
    // cheaper, but "first" is not a fixed raster number: interlaced fields
    // start at different rasters, so a raster == 0 guard would silently capture
    // nothing on alternate fields. Correctness first; the writes are small and
    // land in cache.
    void capture_cell(uint8_t value, uint8_t dispen, bool cursor, uint8_t fg, bool flashing,
                      bool concealed, uint8_t shown_character, TeletextCharset shown_charset) {
        if (!m_teletext_grid || !dispen) {
            return;
        }

        // end_of_line() advances m_capture_row on every tenth displayed line,
        // so the count need not be zero when the first teletext cell of the
        // frame is drawn. The renderer resets its write
        // position when display enable rises, so the pixels of the first
        // displayed row land at grid row 0. Snap the capture row back to zero at
        // the first displayed cell of the frame so the captured grid and the
        // rendered pixels agree on which row is which.
        if (!m_display_started) {
            m_capture_row = 0;
            m_display_started = true;
            // Say where that row began on the picture: this line, less the
            // lines of the row already drawn. The band need not start on a
            // row boundary, so its grid cannot be assumed to start at its top.
            m_teletext_grid->set_row_origin(m_picture_line - m_line);
        }

        TeletextCell cell;
        cell.fg = fg;
        cell.bg = m_bg;
        cell.concealed = concealed;
        cell.flashing = flashing;
        cell.cursor = cursor;
        cell.double_height_top = (m_raster_shift == 1 && m_raster_offset == 0);
        cell.double_height_bottom = (m_raster_shift == 1 && m_raster_offset != 0);

        if (value < 32) {
            cell.is_control_code = true;
            if (shown_character != 0) {
                // Displaying the held mosaic rather than a space, in the
                // character set it was drawn in.
                cell.character = shown_character;
                cell.charset = to_cell_charset(shown_charset);
            } else {
                cell.character = value;
                cell.charset = to_cell_charset(m_charset);
            }
        } else {
            cell.character = value;
            cell.charset = to_cell_charset(m_charset);
        }

        m_teletext_grid->set_cell(m_capture_row, m_capture_column, cell);
        ++m_capture_column;
    }

    static TeletextCellCharset to_cell_charset(TeletextCharset charset) {
        switch (charset) {
            case TeletextCharset::ContiguousGraphics:
                return TeletextCellCharset::ContiguousGraphics;
            case TeletextCharset::SeparatedGraphics:
                return TeletextCellCharset::SeparatedGraphics;
            case TeletextCharset::Alpha:
            default:
                return TeletextCellCharset::Alpha;
        }
    }

    // Act on a control code. `shown` is what the code's own cell shows:
    // the held mosaic, or nothing.
    void process_control_code(uint8_t code, HeldMosaic& shown) {
        switch (code) {
            case 0x01: case 0x02: case 0x03:
            case 0x04: case 0x05: case 0x06: case 0x07:
                // Alpha colors
                m_fg = code;
                m_charset = TeletextCharset::Alpha;
                m_conceal = false;
                // Forgets the held mosaic after showing it in this cell.
                m_held = {};
                break;

            case 0x08:
                // Flash
                m_text_visible = m_frame_flash_visible;
                break;

            case 0x09:
                // Steady
                m_text_visible = true;
                break;

            case 0x0C:
                // Normal Height
                // A change of height forgets the held mosaic, in this cell.
                if (m_raster_shift != 0) {
                    shown = {};
                    m_held = {};
                }
                m_raster_shift = 0;
                break;

            case 0x0D:
                // Double Height
                if (m_raster_shift != 1) {
                    shown = {};
                    m_held = {};
                }
                m_any_double_height = true;
                m_raster_shift = 1;
                break;

            case 0x11: case 0x12: case 0x13:
            case 0x14: case 0x15: case 0x16: case 0x17:
                // Graphics colors
                m_fg = code & 7;
                m_conceal = false;
                m_charset = m_graphics_charset;
                break;

            case 0x18:
                // Conceal Display: Set-At, so a held mosaic in this cell is
                // concealed too (see byte()).
                m_conceal = true;
                break;

            case 0x19:
                // Contiguous Graphics
                m_graphics_charset = TeletextCharset::ContiguousGraphics;
                if (m_charset == TeletextCharset::SeparatedGraphics) {
                    m_charset = m_graphics_charset;
                }
                break;

            case 0x1A:
                // Separated Graphics
                m_graphics_charset = TeletextCharset::SeparatedGraphics;
                if (m_charset == TeletextCharset::ContiguousGraphics) {
                    m_charset = m_graphics_charset;
                }
                break;

            case 0x1C:
                // Black Background
                m_bg = 0;
                break;

            case 0x1D:
                // New Background
                m_bg = m_fg;
                break;

            case 0x1E:
                // Hold Graphics
                m_hold = true;
                shown = m_held;
                break;

            case 0x1F:
                // Release Graphics
                m_hold = false;
                break;

            default:
                // Other codes (NUL, End Box, Start Box, etc.) - no action
                break;
        }
    }

    uint8_t get_glyph_row(uint8_t ch, uint8_t row) const {
        if (row >= 10) return 0;

        if (m_charset == TeletextCharset::Alpha || (ch & 0x20)) {
            // Alpha character - use pre-reversed font table (compile-time computed)
            return TELETEXT_FONT_REVERSED[ch - 32][row];
        } else {
            // Graphics character - generate from sixel bits
            return get_graphics_row(ch, row);
        }
    }

    uint8_t get_graphics_row(uint8_t ch, uint8_t row) const {
        // Sixel layout: bits 0,1 = top, 2,3 = middle, 4,6 = bottom
        uint8_t lmask, rmask;
        if (row < 3) {
            lmask = 0x01;
            rmask = 0x02;
        } else if (row < 7) {
            lmask = 0x04;
            rmask = 0x08;
        } else {
            lmask = 0x10;
            rmask = 0x40;
        }

        uint8_t result = 0;
        if (ch & lmask) result |= 0x07;  // Left 3 bits
        if (ch & rmask) result |= 0x38;  // Right 3 bits

        // Apply separation for separated graphics
        if (m_charset == TeletextCharset::SeparatedGraphics) {
            // Blank columns 0 and 3, blank rows 2, 6, 9
            result &= ~0x09;  // Blank columns 0 and 3
            if (row == 2 || row == 6 || row == 9) {
                result = 0;
            }
        }

        return result;
    }

    // Output delay buffer (4-slot delay for 2us LOSE-to-display)
    Output m_output[8] = {};
    uint8_t m_write_index = 0;  // No pipeline delay
    uint8_t m_read_index = 0;

    // Line timing: the chip's own line within the character row (0-9),
    // cleared by DEW and advanced by LOSE, and CRS from the 6845's RA0.
    uint8_t m_line = 0;
    bool m_crs = false;
    uint8_t m_frame = 0;

    // Current colors
    uint8_t m_fg = 7;
    uint8_t m_bg = 0;

    // Character set state
    TeletextCharset m_charset = TeletextCharset::Alpha;
    TeletextCharset m_graphics_charset = TeletextCharset::ContiguousGraphics;

    // Graphics hold state
    HeldMosaic m_held;

    TeletextGrid* m_teletext_grid = nullptr;
    uint8_t m_capture_row = 0;
    uint8_t m_capture_column = 0;
    // Whether display enable has risen this frame, so the border rows that
    // set_raster() counted before the picture began can be discounted (see
    // capture_cell). Reset at vsync and in reset().
    bool m_display_started = false;
    // Displayed lines since the first displayed line of the frame -- the
    // picture line the frame renderer counts as y -- so the grid can say where
    // its rows lie. Restarts at the first displayed line after DEW's leading
    // edge.
    bool m_picture_started = false;
    int32_t m_picture_line = 0;

    // Double height state
    uint8_t m_raster_shift = 0;
    uint8_t m_raster_offset = 0;
    bool m_any_double_height = false;

    // Display state
    bool m_conceal = false;
    bool m_hold = false;
    bool m_text_visible = true;
    bool m_frame_flash_visible = true;
};

} // namespace beebium
