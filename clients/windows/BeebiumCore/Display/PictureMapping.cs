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

/// <summary>A point in a frame's own pixels.</summary>
public readonly record struct FramePoint(double X, double Y);

/// <summary>
/// Between a frame's pixels and the drawable they are drawn on: the exact
/// inverse of <see cref="PictureLayout"/>, each band by its own width.
/// </summary>
public sealed class PictureMapping
{
    private readonly PixelRect _place;
    private readonly IReadOnlyList<PictureBand> _bands;

    /// <param name="width">The drawable's, in device pixels.</param>
    public PictureMapping(Frame frame, double width, double height, VideoSettings video)
    {
        _place = PictureLayout.Fit(frame, width, height, video.PixelAspect(), video.Margin());
        _bands = PictureLayout.Bands(frame, _place);
        FrameWidth = frame.Width;
    }

    public uint FrameWidth { get; }

    /// <summary>The frame's pixel at a point of the drawable; null outside the picture.</summary>
    public FramePoint? FrameAt(double x, double y)
    {
        if (x < _place.X || x >= _place.X + _place.Width || y < _place.Y || y >= _place.Y + _place.Height)
        {
            return null;
        }
        foreach (var (source, target) in _bands)
        {
            if (y >= target.Y && y < target.Y + target.Height)
            {
                return new((x - target.X) / target.Width * source.Width, source.Y + ((y - target.Y) / target.Height * source.Height));
            }
        }
        return null;
    }

    /// <summary>A rectangle of the frame's pixels on the drawable, by the band its top is in.</summary>
    public PixelRect OnDrawable(PixelRegion region)
    {
        var (source, target) = _bands.FirstOrDefault(b => region.Y >= b.Source.Y && region.Y < b.Source.Y + b.Source.Height);
        if (source.Width == 0)
        {
            return default;
        }
        var (across, down) = (target.Width / source.Width, target.Height / source.Height);
        return new(target.X + (region.X * across), target.Y + ((region.Y - source.Y) * down), region.Width * across, region.Height * down);
    }
}
