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
/// Holds the ring at its target against ordinary drift between the server's
/// clock and the sound card's, by playing very slightly fast or slow. The
/// limit is far below what can be heard, and is not meant to chase a device
/// whose clock is wrong.
/// </summary>
public sealed class RateSteering
{
    /// <summary>The switch: false plays at the nominal rate always.</summary>
    public const bool IsEnabled = true;
    public const double Limit = 0.0005;

    // Full adjustment at this far from the target, as a fraction of it.
    private const double FullAt = 0.33;
    // Chunks make the fill saw-toothed: about a second's average at a 10 ms period.
    private const double Smoothing = 0.01;
    private double? _average;

    /// <summary>The rate to play at, as a multiple of the nominal.</summary>
    public double Next(double? fillError)
    {
        if (fillError is not { } error)
        {
            _average = null;
            return 1;
        }
        _average = _average is { } average ? average + ((error - average) * Smoothing) : error;
        return 1 + (Limit * Math.Clamp(_average.Value / FullAt, -1, 1));
    }
}
