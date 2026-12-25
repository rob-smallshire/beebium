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

using System.Globalization;
using Beebium.Client.Indicators;

namespace Beebium.Client.Display;

public enum PixelShape
{
    /// <summary>A PAL television's.</summary>
    Authentic,
    /// <summary>Square.</summary>
    Crisp,
}

/// <summary>
/// How a window shows its machine's picture (client specification 6.3, 6.6).
/// Colours are kept as they are written, "#rrggbb"; one that is not so is
/// taken for the default.
/// </summary>
public sealed record VideoSettings
{
    public const int MaxEdgeMarginPercent = 10;
    public static readonly VideoSettings Default = new();

    public PixelShape Pixels { get; init; }

    /// <summary>The <see cref="DisplayStyle"/>, by its id.</summary>
    public string StyleId { get; init; } = DisplayStyle.Standard.Id;

    /// <summary>What surrounds the picture where the window has another shape.</summary>
    public string BoxingColour { get; init; } = "#0F0F0F";

    /// <summary>A border at each edge of the picture, in hundredths of it.</summary>
    public int EdgeMarginPercent { get; init; } = 2;
    public string EdgeMarginColour { get; init; } = "#000000";

    internal static string Text(Rgb colour) => $"#{colour.R:X2}{colour.G:X2}{colour.B:X2}";

    public DisplayStyle Style() => DisplayStyle.Of(StyleId);
    public Rgb Boxing() => Colour(BoxingColour) ?? Colour(Default.BoxingColour)!.Value;
    public Rgb EdgeMargin() => Colour(EdgeMarginColour) ?? Colour(Default.EdgeMarginColour)!.Value;
    public VideoSettings WithBoxing(Rgb colour) => this with { BoxingColour = Text(colour) };
    public VideoSettings WithEdgeMargin(Rgb colour) => this with { EdgeMarginColour = Text(colour) };

    public double PixelAspect() => Pixels == PixelShape.Crisp ? 1 : PictureLayout.AuthenticPixelAspect;
    public double Margin() => Math.Clamp(EdgeMarginPercent, 0, MaxEdgeMarginPercent) / 100.0;

    private static Rgb? Colour(string? text) =>
        text is ['#', .. { Length: 6 } digits] && int.TryParse(digits, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var rgb)
            ? new Rgb((byte)(rgb >> 16), (byte)(rgb >> 8), (byte)rgb) : null;
}
