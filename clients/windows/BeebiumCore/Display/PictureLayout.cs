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
    /// The picture's lines as the screen has them: a progressive frame is
    /// line-doubled, so that changing mode keeps the picture's size.
    /// </summary>
    public static uint ScreenLines(Frame frame) =>
        DisplayHeight(frame) * (frame.FieldOrder == FieldOrder.Progressive ? 2u : 1u);

    public static double Aspect(Frame frame, double pixelAspect = AuthenticPixelAspect) =>
        DisplayWidth(frame) * pixelAspect / ScreenLines(frame);

    /// <summary>
    /// The picture as large as a drawable of this many device pixels allows,
    /// never stretched and never held to a multiple of its lines, so that it
    /// follows the window smoothly (6.3). Its edges are on whole pixels.
    /// </summary>
    /// <param name="margin">The share of that area kept clear at each edge; without it, the area.</param>
    public static PixelRect Fit(Frame frame, double drawableWidth, double drawableHeight, double pixelAspect = AuthenticPixelAspect, double margin = 0)
    {
        if (frame.Width == 0 || frame.Height == 0 || drawableWidth <= 0 || drawableHeight <= 0)
        {
            return default;
        }
        return Fit(Aspect(frame, pixelAspect), drawableWidth, drawableHeight, margin);
    }

    /// <summary>The same of the picture with the CRTC's borders about it: the whole, and the picture in it.</summary>
    public static (PixelRect All, PixelRect Picture) FitWithBorders(Frame frame, double drawableWidth, double drawableHeight, double pixelAspect)
    {
        if (frame.Width == 0 || frame.Height == 0 || drawableWidth <= 0 || drawableHeight <= 0)
        {
            return default;
        }
        double width = (double)frame.LeftBorder + DisplayWidth(frame) + frame.RightBorder, height = (double)frame.TopBorder + DisplayHeight(frame) + frame.BottomBorder;
        // The borders are in the picture's own pixels and lines, so the shape changes as the numbers of those do.
        var all = Fit(Aspect(frame, pixelAspect) * (width / DisplayWidth(frame)) / (height / DisplayHeight(frame)), drawableWidth, drawableHeight, 0);
        double Across(double pixels) => Math.Round(all.X + (all.Width * pixels / width));
        double Down(double lines) => Math.Round(all.Y + (all.Height * lines / height));
        double left = Across(frame.LeftBorder), top = Down(frame.TopBorder);
        return (all, new PixelRect(left, top, Across(width - frame.RightBorder) - left, Down(height - frame.BottomBorder) - top));
    }

    private static PixelRect Fit(double aspect, double drawableWidth, double drawableHeight, double margin)
    {
        var height = Math.Min(drawableHeight, drawableWidth / aspect) * (1 - (2 * margin));
        var width = height * aspect;
        double left = Math.Round((drawableWidth - width) / 2), top = Math.Round((drawableHeight - height) / 2);
        return new PixelRect(left, top, Math.Round((drawableWidth + width) / 2) - left, Math.Round((drawableHeight + height) / 2) - top);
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
            double Edge(double line) => Math.Round(picture.Y + (picture.Height * line / frame.Height));
            return new PictureBand(
                new PixelRect(0, first, Math.Min(region.PixelWidth, frame.Width), lines),
                new PixelRect(picture.X, Edge(first), picture.Width, Edge(region.EndLine) - Edge(first)));
        }).ToList();
    }

    // Zero from a server that does not say: the frame's own size.
    private static uint DisplayWidth(Frame frame) => frame.DisplayWidth != 0 ? frame.DisplayWidth : frame.Width;
    private static uint DisplayHeight(Frame frame) => frame.DisplayHeight != 0 ? frame.DisplayHeight : frame.Height;
}
