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

using Beebium.Client.Indicators;

namespace Beebium.Client.Display;

/// <summary>Where a frame's picture goes on the drawable, and what is painted about it before it, in order.</summary>
public sealed record PicturePlan(PixelRect Picture, IReadOnlyList<(PixelRect Area, Rgb Colour)> Surround);

/// <summary>
/// A way of showing the machine's picture (client specification 6.3). What
/// is drawn, what the mouse is over and where selected text lies all follow
/// from the one plan. A new style is added to <see cref="All"/>.
/// </summary>
public abstract class DisplayStyle
{
    public static readonly DisplayStyle Standard = new StandardStyle();
    public static readonly IReadOnlyList<DisplayStyle> All = [Standard, new DebugStyle()];

    /// <summary>What the settings know it by.</summary>
    public abstract string Id { get; }
    public abstract string Name { get; }
    public abstract string Description { get; }

    /// <summary>Whether the edge margin's settings are this style's.</summary>
    public virtual bool HasEdgeMargin => false;

    public abstract PicturePlan Plan(Frame frame, double drawableWidth, double drawableHeight, VideoSettings video);

    /// <summary>The style of that id; Standard for one that is not known, which a later version may have saved.</summary>
    public static DisplayStyle Of(string? id) => All.FirstOrDefault(s => s.Id == id) ?? Standard;

    /// <summary>The picture alone, within its edge margin.</summary>
    private sealed class StandardStyle : DisplayStyle
    {
        public override string Id => "standard";
        public override string Name => "Standard";
        public override string Description => "The picture alone.";
        public override bool HasEdgeMargin => true;

        public override PicturePlan Plan(Frame frame, double drawableWidth, double drawableHeight, VideoSettings video)
        {
            PixelRect Fit(double margin) => PictureLayout.Fit(frame, drawableWidth, drawableHeight, video.PixelAspect(), margin);
            return new(Fit(video.Margin()), [(Fit(0), video.EdgeMargin())]);
        }
    }

    /// <summary>The picture and the CRTC's borders about it, each in a colour of its own, as every client paints them.</summary>
    private sealed class DebugStyle : DisplayStyle
    {
        private static readonly Rgb Top = new(0, 0, 128), Bottom = new(128, 128, 0), Left = new(128, 0, 0), Right = new(0, 128, 0);

        public override string Id => "debug";
        public override string Name => "Debug";
        public override string Description => "The machine's own borders too, each side in a colour of its own.";

        public override PicturePlan Plan(Frame frame, double drawableWidth, double drawableHeight, VideoSettings video)
        {
            var (all, picture) = PictureLayout.FitWithBorders(frame, drawableWidth, drawableHeight, video.PixelAspect());
            double right = picture.X + picture.Width, bottom = picture.Y + picture.Height;
            return new(picture,
            [
                (new(all.X, all.Y, all.Width, picture.Y - all.Y), Top),
                (new(all.X, bottom, all.Width, all.Y + all.Height - bottom), Bottom),
                (new(all.X, picture.Y, picture.X - all.X, picture.Height), Left),
                (new(right, picture.Y, all.X + all.Width - right, picture.Height), Right),
            ]);
        }
    }
}
