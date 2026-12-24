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

namespace Beebium.Client.Audio;

/// <summary>
/// The level of a live input as its meter shows it (client specification
/// 9.0), from the captured samples of the channel the deck takes, the left.
/// Times are in seconds.
/// </summary>
public sealed class LevelMeter
{
    public const double Floor = -60, Target = -12;
    private const double BarFallsPerSecond = 20, PeakIsHeld = 2, PeakFallsPerSecond = 10, ClipIsHeld = 2;
    // Clipping is a run of full-scale samples, not a click at a splice.
    private const int ClipRun = 3;

    private (double Level, double At) _bar = (Floor, 0), _peak = (Floor, 0);
    private double _clippedAt = double.NegativeInfinity;
    private int _run;

    public void Take(ReadOnlySpan<float> frames, int channels, double now)
    {
        var loudest = 0f;
        for (var i = 0; i < frames.Length; i += channels)
        {
            var magnitude = Math.Abs(frames[i]);
            loudest = Math.Max(loudest, magnitude);
            _run = magnitude >= 1 ? _run + 1 : 0;
            if (_run >= ClipRun)
            {
                _clippedAt = now;
            }
        }
        var level = Decibels(loudest);
        if (level >= Bar(now))
        {
            _bar = (level, now);
        }
        if (Bar(now) >= Peak(now))
        {
            _peak = (Bar(now), now);
        }
    }

    /// <summary>Rises at once and falls steadily.</summary>
    public double Bar(double now) => Math.Max(Floor, _bar.Level - BarFallsPerSecond * (now - _bar.At));

    /// <summary>The highest of the last two seconds, then falling.</summary>
    public double Peak(double now) => Math.Max(Floor, _peak.Level - PeakFallsPerSecond * Math.Max(0, now - _peak.At - PeakIsHeld));

    public bool IsClipping(double now) => now - _clippedAt < ClipIsHeld;

    /// <summary>Where a level is along the meter, 0 to 1.</summary>
    public static double Fraction(double decibels) => Math.Clamp(1 - decibels / Floor, 0, 1);

    private static double Decibels(float magnitude) =>
        magnitude <= 0 ? Floor : Math.Clamp(20 * Math.Log10(magnitude), Floor, 0);
}
