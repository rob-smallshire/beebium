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

using Beebium.Client.Display;
using Beebium.Client.Keyboard;
using Beebium.Client.Selection;

namespace Beebium.Tests.Selection;

/// <summary>What a drag over the screen selects: client specification 6.5.</summary>
public sealed class SelectionGeometryTests
{
    // Mode 6: eight lines of character on a pitch of ten.
    private static readonly ScreenBandGeometry Band = new() { Top = 0, Bottom = 250, CellWidth = 8, CellHeight = 8, ColumnPitch = 8, RowPitch = 10 };

    private static ScreenTextRun Run(string text, uint column, uint row, string unmatched = "")
    {
        var run = new ScreenTextRun { Text = text, CellWidth = 8, CellHeight = 8, Bounds = new() { X = column * 8, Y = row * 10, Width = (uint)text.Length * 8, Height = 8 } };
        run.Cells.AddRange(text.Select((c, i) => new ScreenTextCell { Bounds = new() { X = (column + (uint)i) * 8, Y = row * 10, Width = 8, Height = 8 }, Matched = !unmatched.Contains(c) }));
        return run;
    }

    [Fact]
    public void Rows_run_from_the_earlier_character_to_the_later_whichever_way_the_drag_went()
    {
        var (a, b) = (new FramePoint(20, 5), new FramePoint(10, 25));
        Assert.Equal(new RowsFlow(0, 2, 2, 1), SelectionGeometry.FlowOf(a, b, Band));
        Assert.Equal(SelectionGeometry.FlowOf(a, b, Band), SelectionGeometry.FlowOf(b, a, Band));
        Assert.Equal(
            [new() { X = 16, Y = 0, Width = 304, Height = 10 }, new() { X = 0, Y = 10, Width = 320, Height = 10 }, new() { X = 0, Y = 20, Width = 16, Height = 10 }],
            SelectionGeometry.Range(Interpretation.Rows, a, b, Band, 320));
        Assert.Equal(new() { X = 0, Y = 0, Width = 320, Height = 28 }, SelectionGeometry.RegionFor(Interpretation.Rows, a, b, Band, 320));
    }

    [Fact]
    public void Columns_are_whole_characters_and_anywhere_is_the_rectangle_drawn()
    {
        var (a, b) = (new FramePoint(20.5, 25), new FramePoint(9.5, 5));
        Assert.Equal(new() { X = 8, Y = 0, Width = 16, Height = 28 }, SelectionGeometry.RegionFor(Interpretation.Columns, a, b, Band, 320));
        Assert.Equal(new() { X = 9, Y = 5, Width = 12, Height = 20 }, SelectionGeometry.RegionFor(Interpretation.Anywhere, a, b, Band, 320));
        Assert.Empty(SelectionGeometry.Range(Interpretation.Anywhere, a, b, Band, 320));
    }

    [Fact]
    public void A_reading_is_trimmed_to_the_rows_selected_and_blank_ones_are_lines()
    {
        var (runs, text) = SelectionGeometry.Trim([Run("WORLD", 1, 2), Run("HELLO", 0, 0), Run("AFTER", 0, 3)], Band, new(0, 2, 2, 2));
        Assert.Equal("LLO\n\nWO", text);
        Assert.Equal([16u, 8u], runs.Select(r => r.Bounds.X));
        // One character may be two of UTF-16's.
        var teletext = new ScreenTextRun { Text = "\U0001FB00\U0001FB01A", Bounds = new() { Width = 24, Height = 8 } };
        Assert.Equal("\U0001FB01A", SelectionGeometry.Trim([teletext], Band, new(0, 1, 0, 9)).Text);
    }

    [Fact]
    public void Only_what_a_copy_takes_is_lit()
    {
        Assert.Equal([8u, 24u], SelectionGeometry.CellsRead([Run(" A?B ", 0, 0, unmatched: "?")]).Select(r => r.X));
        Assert.Empty(SelectionGeometry.CellsRead([Run("   ", 0, 0)]));
        var teletext = new ScreenTextRun { Text = "AB", Bounds = new() { Width = 24, Height = 20 } };
        Assert.Equal([teletext.Bounds], SelectionGeometry.CellsRead([teletext]));
    }

    [Fact]
    public void A_selection_keeps_to_the_grid_of_the_band_it_begins_in()
    {
        var teletext = new ScreenBandGeometry { Top = 100, Bottom = 200, ColumnPitch = 12, RowPitch = 20 };
        var grid = new ScreenGeometry { Bands = { new ScreenBandGeometry { Top = 0, Bottom = 100 }, teletext, new ScreenBandGeometry { Top = 200, Bottom = 300, ColumnPitch = 8, RowPitch = 8 } } };
        Assert.Equal(teletext, SelectionGeometry.BandFor(grid, 150));
        Assert.Equal(teletext, SelectionGeometry.BandFor(grid, 50));
        Assert.Equal(200u, SelectionGeometry.BandFor(grid, 250)!.Top);
        Assert.Null(SelectionGeometry.BandFor(new(), 0));
    }

    [Fact]
    public void A_point_on_the_drawable_and_its_pixel_are_each_others()
    {
        var split = new Frame
        {
            Width = 640, Height = 256, DisplayWidth = 640, DisplayHeight = 256, FieldOrder = FieldOrder.Progressive,
            Regions = { new DisplayRegion { StartLine = 0, EndLine = 64, PixelWidth = 640 }, new DisplayRegion { StartLine = 64, EndLine = 256, PixelWidth = 160 } },
        };
        var mapping = new PictureMapping(split, 1500, 1100, VideoSettings.Default);
        foreach (var region in new[] { new PixelRegion { X = 600, Y = 10, Width = 8, Height = 8 }, new PixelRegion { X = 150, Y = 100, Width = 8, Height = 8 } })
        {
            var rect = mapping.OnDrawable(region);
            var point = mapping.FrameAt(rect.X + 0.01, rect.Y + 0.01)!.Value;
            Assert.Equal((region.X, region.Y), ((uint)point.X, (uint)point.Y));
        }
        Assert.Null(mapping.FrameAt(1, 1));
    }

    [Theory]
    [InlineData(HostModifiers.None, false, null)]
    [InlineData(HostModifiers.Shift, false, null)]
    [InlineData(HostModifiers.Alt, false, Interpretation.Rows)]
    [InlineData(HostModifiers.Alt | HostModifiers.Control, false, Interpretation.Columns)]
    [InlineData(HostModifiers.Alt | HostModifiers.Shift, false, Interpretation.Anywhere)]
    [InlineData(HostModifiers.None, true, Interpretation.Rows)]
    [InlineData(HostModifiers.Alt, true, Interpretation.Columns)]
    [InlineData(HostModifiers.Shift, true, Interpretation.Anywhere)]
    public void The_modifiers_held_say_how_a_drag_selects(HostModifiers held, bool isTextMode, Interpretation? expected) =>
        Assert.Equal(expected, SelectionKeys.Starts(held, isTextMode) ? SelectionKeys.For(held, isTextMode) : null);
}
