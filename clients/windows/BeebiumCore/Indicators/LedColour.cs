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

namespace Beebium.Client.Indicators;

public readonly record struct Rgb(byte R, byte G, byte B)
{
    public static readonly Rgb Grey = new(128, 128, 128);

    internal static Rgb From(double r, double g, double b)
    {
        static byte Byte(double c) => (byte)Math.Round(Math.Clamp(c, 0, 1) * 255);
        return new Rgb(Byte(r), Byte(g), Byte(b));
    }
}

/// <summary>
/// An LED's colour from its metadata: "#rrggbb", "rgb(...)", "hsl(...)" or a
/// wavelength, "625nm", drawn with the other clients' arithmetic so that
/// LEDs of different hues look equally bright. Anything else is grey.
/// </summary>
public static class LedColour
{
    private readonly record struct Lab(double L, double A, double B);

    // Lightness by wavelength, the macOS client's, tuned there by eye.
    private static readonly (double Wavelength, double L)[] Lightness =
        [(380, 60), (480, 65), (520, 75), (568, 75), (590, 80), (625, 65), (780, 60)];

    public static Rgb Parse(string text)
    {
        text = text.Trim().ToLowerInvariant();
        if (text.StartsWith('#'))
        {
            return text.Length == 7 && int.TryParse(text.AsSpan(1), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var hex)
                ? new Rgb((byte)(hex >> 16), (byte)(hex >> 8), (byte)hex) : Rgb.Grey;
        }
        if (text.EndsWith("nm", StringComparison.Ordinal))
        {
            return Number(text[..^2]) is { } wavelength ? FromWavelength(wavelength) : Rgb.Grey;
        }
        if (Arguments(text) is not [{ } x, { } y, { } z, ..])
        {
            return Rgb.Grey;
        }
        return text.StartsWith("rgb(", StringComparison.Ordinal) ? Rgb.From(x / 255, y / 255, z / 255)
            : text.StartsWith("hsl(", StringComparison.Ordinal) ? FromHsl(x, y / 100, z / 100)
            : Rgb.Grey;
    }

    /// <summary>The line around an LED of the colour: the same, darker.</summary>
    public static Rgb Outline(Rgb colour)
    {
        var lab = ToLab(colour);
        return FromLab(lab with { L = Math.Max(0, lab.L - 20) });
    }

    private static double? Number(string text) =>
        double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var number) ? number : null;

    private static double?[] Arguments(string text)
    {
        var (open, close) = (text.IndexOf('('), text.LastIndexOf(')'));
        return open < 0 || close < open ? []
            : text[(open + 1)..close].Split([',', ' ', '%'], StringSplitOptions.RemoveEmptyEntries).Select(Number).ToArray();
    }

    private static Rgb FromHsl(double h, double s, double l)
    {
        double Channel(double n)
        {
            var k = (n + (h / 30)) % 12;
            return l - (s * Math.Min(l, 1 - l) * Math.Max(-1, Math.Min(Math.Min(k - 3, 9 - k), 1)));
        }
        return Rgb.From(Channel(0), Channel(8), Channel(4));
    }

    private static Rgb FromWavelength(double w)
    {
        var (r, g, b) = w switch
        {
            >= 380 and < 440 => ((440 - w) / 60, 0, 1),
            >= 440 and < 490 => (0, (w - 440) / 50, 1),
            >= 490 and < 510 => (0, 1, (510 - w) / 20),
            >= 510 and < 580 => ((w - 510) / 70, 1, 0),
            >= 580 and < 645 => (1, (645 - w) / 65, 0),
            >= 645 and <= 780 => (1, 0, 0),
            _ => (0.0, 0.0, 0.0),
        };
        return FromLab(ToLab(Rgb.From(r, g, b)) with { L = LightnessAt(w) });
    }

    private static double LightnessAt(double wavelength)
    {
        var next = Array.FindIndex(Lightness, p => wavelength <= p.Wavelength);
        if (next <= 0)
        {
            return next < 0 ? Lightness[^1].L : Lightness[0].L;
        }
        var ((w0, l0), (w1, l1)) = (Lightness[next - 1], Lightness[next]);
        return l0 + ((wavelength - w0) / (w1 - w0) * (l1 - l0));
    }

    // sRGB and CIE LAB at D65, the standard formulae.
    private const double Xn = 0.95047, Zn = 1.08883, Epsilon = 216.0 / 24389, Kappa = 24389.0 / 27;

    private static Lab ToLab(Rgb colour)
    {
        static double Linear(byte value)
        {
            var c = value / 255.0;
            return c <= 0.04045 ? c / 12.92 : Math.Pow((c + 0.055) / 1.055, 2.4);
        }
        static double F(double t) => t > Epsilon ? Math.Cbrt(t) : ((Kappa * t) + 16) / 116;
        var (r, g, b) = (Linear(colour.R), Linear(colour.G), Linear(colour.B));
        var fx = F(((0.4124 * r) + (0.3576 * g) + (0.1805 * b)) / Xn);
        var fy = F((0.2126 * r) + (0.7152 * g) + (0.0722 * b));
        var fz = F(((0.0193 * r) + (0.1192 * g) + (0.9505 * b)) / Zn);
        return new Lab((116 * fy) - 16, 500 * (fx - fy), 200 * (fy - fz));
    }

    private static Rgb FromLab(Lab lab)
    {
        static double Inverse(double f) => f * f * f > Epsilon ? f * f * f : ((116 * f) - 16) / Kappa;
        static double Gamma(double c) => c <= 0.0031308 ? 12.92 * c : (1.055 * Math.Pow(c, 1 / 2.4)) - 0.055;
        var fy = (lab.L + 16) / 116;
        var (x, y, z) = (Xn * Inverse(fy + (lab.A / 500)), Inverse(fy), Zn * Inverse(fy - (lab.B / 200)));
        return Rgb.From(
            Gamma((3.2406 * x) - (1.5372 * y) - (0.4986 * z)),
            Gamma((-0.9689 * x) + (1.8758 * y) + (0.0415 * z)),
            Gamma((0.0557 * x) - (0.2040 * y) + (1.0570 * z)));
    }
}
