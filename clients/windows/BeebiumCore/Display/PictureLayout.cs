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

namespace Beebium.Client.Display;

/// <summary>A rectangle in pixels from the top left.</summary>
public readonly record struct PixelRect(double X, double Y, double Width, double Height);

/// <summary>One band of the frame and where it goes on the drawable.</summary>
public readonly record struct PictureBand(PixelRect Source, PixelRect Target);

/// <summary>
/// Where the picture goes, from the server's geometry alone and never from a
/// mode number (client specification 6.2).
/// </summary>
public static class PictureLayout
{
    /// <summary>The BBC's PAL CRT pixel shape (6.3).</summary>
    public const double AuthenticPixelAspect = 0.96;

    /// <summary>The bands of different widths a split-screen frame may have.</summary>
    public const int MaxBands = 8;

    /// <summary>
    /// How much of the fitted height a whole multiple of the lines must fill
    /// to be preferred to filling the window.
    /// </summary>
    private const double WholeMultipleFillsAtLeast = 0.9;

    /// <summary>
    /// The picture's lines as the screen has them: a progressive frame is
    /// line-doubled, so that changing mode keeps the picture's size.
    /// </summary>
    public static uint ScreenLines(Frame frame) =>
        DisplayHeight(frame) * (frame.FieldOrder == FieldOrder.Progressive ? 2u : 1u);

    public static double Aspect(Frame frame, double pixelAspect = AuthenticPixelAspect) =>
        DisplayWidth(frame) * pixelAspect / ScreenLines(frame);

    /// <summary>
    /// The picture boxed in a drawable of this many device pixels, never
    /// stretched. Each line is a whole number of pixels high when that
    /// nearly fills the window, so all lines are alike; else it fits.
    /// </summary>
    /// <param name="margin">The share of the boxed area kept clear at each edge.</param>
    public static PixelRect Fit(Frame frame, double drawableWidth, double drawableHeight, double pixelAspect = AuthenticPixelAspect, double margin = 0)
    {
        if (frame.Width == 0 || frame.Height == 0 || drawableWidth <= 0 || drawableHeight <= 0)
        {
            return default;
        }
        var (aspect, lines) = (Aspect(frame, pixelAspect), ScreenLines(frame));
        var height = Math.Min(drawableHeight, drawableWidth / aspect) * (1 - (2 * margin));
        var whole = Math.Floor(height / lines) * lines;
        if (whole >= height * WholeMultipleFillsAtLeast)
        {
            height = whole;
        }
        var width = height * aspect;
        return new PixelRect(Math.Round((drawableWidth - width) / 2), Math.Round((drawableHeight - height) / 2), width, height);
    }

    /// <summary>The picture with its margin around it.</summary>
    public static PixelRect WithMargin(PixelRect picture, double margin)
    {
        var (x, y) = (picture.Width * margin / (1 - (2 * margin)), picture.Height * margin / (1 - (2 * margin)));
        return new(picture.X - x, picture.Y - y, picture.Width + (2 * x), picture.Height + (2 * y));
    }

    /// <summary>The frame's bands over the fitted picture, each filling its width.</summary>
    public static IReadOnlyList<PictureBand> Bands(Frame frame, PixelRect picture)
    {
        if (frame.Regions.Count <= 1)
        {
            return [new PictureBand(new PixelRect(0, 0, frame.Width, frame.Height), picture)];
        }
        return frame.Regions.Take(MaxBands).Where(r => r.EndLine > r.StartLine && r.EndLine <= frame.Height).Select(region =>
        {
            double first = region.StartLine, lines = region.EndLine - region.StartLine;
            return new PictureBand(
                new PixelRect(0, first, Math.Min(region.PixelWidth, frame.Width), lines),
                new PixelRect(picture.X, picture.Y + (picture.Height * first / frame.Height), picture.Width, picture.Height * lines / frame.Height));
        }).ToList();
    }

    // Zero from a server that does not say: the frame's own size.
    private static uint DisplayWidth(Frame frame) => frame.DisplayWidth != 0 ? frame.DisplayWidth : frame.Width;
    private static uint DisplayHeight(Frame frame) => frame.DisplayHeight != 0 ? frame.DisplayHeight : frame.Height;
}
