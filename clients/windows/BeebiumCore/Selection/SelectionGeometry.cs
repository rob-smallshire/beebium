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

using System.Text;
using Beebium.Client.Display;

namespace Beebium.Client.Selection;

/// <summary>How a selection of the screen's text reads.</summary>
public enum Interpretation
{
    /// <summary>From one character to another in reading order.</summary>
    Rows,
    /// <summary>A block of whole characters.</summary>
    Columns,
    /// <summary>Whatever is in the rectangle drawn, on the character grid or off it.</summary>
    Anywhere,
}

/// <summary>From the earlier cell to the later in reading order.</summary>
public readonly record struct RowsFlow(int StartRow, int StartColumn, int EndRow, int EndColumn)
{
    public bool Contains(int row, int column) =>
        (row > StartRow || (row == StartRow && column >= StartColumn)) && (row < EndRow || (row == EndRow && column <= EndColumn));
}

/// <summary>
/// What a drag over the screen selects, in the frame's pixels, and what of
/// a reading lies within it. The server reads the text; nothing here does.
/// </summary>
public static class SelectionGeometry
{
    /// <summary>The one band whose character grid a selection keeps to: that of its top, else the first with a grid.</summary>
    public static ScreenBandGeometry? BandFor(ScreenGeometry grid, double top)
    {
        var gridded = grid.Bands.Where(b => b.ColumnPitch > 0 && b.RowPitch > 0).ToList();
        return gridded.FirstOrDefault(b => top >= b.Top && top < b.Bottom) ?? gridded.FirstOrDefault();
    }

    /// <summary>What to ask the server to read. For rows it is of the full width, the ends being trimmed by <see cref="Trim"/>.</summary>
    public static PixelRegion RegionFor(Interpretation interpretation, FramePoint a, FramePoint b, ScreenBandGeometry? band, uint frameWidth)
    {
        if (band is null || interpretation == Interpretation.Anywhere)
        {
            return Region(Math.Floor(Math.Min(a.X, b.X)), Math.Floor(Math.Min(a.Y, b.Y)), Math.Ceiling(Math.Max(a.X, b.X)), Math.Ceiling(Math.Max(a.Y, b.Y)));
        }
        var (top, bottom) = (RowAt(band, Math.Min(a.Y, b.Y)), RowAt(band, Math.Max(a.Y, b.Y)));
        var (left, right) = (ColumnAt(band, Math.Min(a.X, b.X)), ColumnAt(band, Math.Max(a.X, b.X)));
        return interpretation == Interpretation.Rows
            ? Region(0, YOf(band, top), frameWidth, YOf(band, bottom) + band.CellHeight)
            : Region(XOf(band, left), YOf(band, top), XOf(band, right) + band.CellWidth, YOf(band, bottom) + band.CellHeight);
    }

    public static RowsFlow FlowOf(FramePoint a, FramePoint b, ScreenBandGeometry band)
    {
        var (first, last) = ((Row: RowAt(band, a.Y), Column: ColumnAt(band, a.X)), (Row: RowAt(band, b.Y), Column: ColumnAt(band, b.X)));
        if (last.CompareTo(first) < 0)
        {
            (first, last) = (last, first);
        }
        return new(first.Row, first.Column, last.Row, last.Column);
    }

    /// <summary>What to show as selected, whatever is found there; nothing for anywhere, whose rectangle says it.</summary>
    public static IReadOnlyList<PixelRegion> Range(Interpretation interpretation, FramePoint a, FramePoint b, ScreenBandGeometry? band, uint frameWidth)
    {
        if (band is null || interpretation == Interpretation.Anywhere)
        {
            return [];
        }
        if (interpretation == Interpretation.Columns)
        {
            return [RegionFor(interpretation, a, b, band, frameWidth)];
        }
        var flow = FlowOf(a, b, band);
        // A row's pitch tall each, so that rows touch.
        PixelRegion Rows(int first, double left, double right, int count = 1) => Region(left, YOf(band, first), right, YOf(band, first + count));
        var (start, end) = (XOf(band, flow.StartColumn), XOf(band, flow.EndColumn) + band.CellWidth);
        if (flow.StartRow == flow.EndRow)
        {
            return [Rows(flow.StartRow, start, end)];
        }
        var ranges = new List<PixelRegion> { Rows(flow.StartRow, start, frameWidth) };
        if (flow.EndRow - flow.StartRow > 1)
        {
            ranges.Add(Rows(flow.StartRow + 1, band.OriginX, frameWidth, flow.EndRow - flow.StartRow - 1));
        }
        ranges.Add(Rows(flow.EndRow, band.OriginX, end));
        return ranges;
    }

    /// <summary>The part of a reading within a flow, and its text: a line for each row, those with nothing included.</summary>
    public static (IReadOnlyList<ScreenTextRun> Runs, string Text) Trim(IEnumerable<ScreenTextRun> runs, ScreenBandGeometry band, RowsFlow flow)
    {
        var kept = new List<(int Row, ScreenTextRun Run)>();
        foreach (var run in runs)
        {
            var row = RowAt(band, run.Bounds.Y);
            var step = run.CellWidth > 0 ? run.CellWidth : band.ColumnPitch;
            var characters = run.Text.EnumerateRunes().ToList();
            var within = Enumerable.Range(0, characters.Count).Where(i => flow.Contains(row, ColumnAt(band, run.Bounds.X + (i * step) + (step / 2)))).ToList();
            if (within.Count == 0)
            {
                continue;
            }
            var trimmed = new ScreenTextRun
            {
                Text = string.Concat(within.Select(i => characters[i].ToString())),
                Bounds = new() { X = run.Bounds.X + ((uint)within[0] * step), Y = run.Bounds.Y, Width = (uint)within.Count * step, Height = run.Bounds.Height },
                CellWidth = run.CellWidth,
                CellHeight = run.CellHeight,
            };
            trimmed.Cells.AddRange(within.Where(i => i < run.Cells.Count).Select(i => run.Cells[i]));
            kept.Add((row, trimmed));
        }
        kept = kept.OrderBy(k => k.Row).ThenBy(k => k.Run.Bounds.X).ToList();
        var lines = Enumerable.Range(flow.StartRow, flow.EndRow - flow.StartRow + 1)
            .Select(row => string.Concat(kept.Where(k => k.Row == row).Select(k => k.Run.Text)));
        return (kept.Select(k => k.Run).ToList(), string.Join('\n', lines));
    }

    /// <summary>The cells a copy will take: those read, from a run's first character that is no space to its last.</summary>
    public static IReadOnlyList<PixelRegion> CellsRead(IEnumerable<ScreenTextRun> runs) => runs.SelectMany(run =>
    {
        if (run.Cells.Count == 0)
        {
            // Teletext, whose every cell is exact.
            return new[] { run.Bounds };
        }
        var characters = run.Text.EnumerateRunes().ToList();
        var real = Enumerable.Range(0, Math.Min(run.Cells.Count, characters.Count)).Where(i => run.Cells[i].Matched && characters[i] != new Rune(' ')).ToList();
        return real.Count == 0 ? [] : run.Cells.Take(real[^1] + 1).Skip(real[0]).Where(c => c.Matched).Select(c => c.Bounds);
    }).ToList();

    private static int RowAt(ScreenBandGeometry band, double y) => (int)Math.Max(0, Math.Floor((Math.Floor(y) - band.OriginY) / band.RowPitch));
    private static int ColumnAt(ScreenBandGeometry band, double x) => (int)Math.Max(0, Math.Floor((Math.Floor(x) - band.OriginX) / band.ColumnPitch));
    private static double YOf(ScreenBandGeometry band, int row) => band.OriginY + ((double)row * band.RowPitch);
    private static double XOf(ScreenBandGeometry band, int column) => band.OriginX + ((double)column * band.ColumnPitch);

    private static PixelRegion Region(double left, double top, double right, double bottom) =>
        new() { X = (uint)Math.Max(0, left), Y = (uint)Math.Max(0, top), Width = (uint)Math.Max(0, right - left), Height = (uint)Math.Max(0, bottom - top) };
}
