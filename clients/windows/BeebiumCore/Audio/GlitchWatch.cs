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

/// <summary>The sound's faults since the connection was made.</summary>
/// <param name="Dropped">Samples the server never sent, or the ring had no room for.</param>
public readonly record struct AudioHealth(long Underruns, long Dropped, int LatencyMs)
{
    public string Text => $"{Underruns} {(Underruns == 1 ? "underrun" : "underruns")}, {Dropped} dropped, {LatencyMs} ms buffered";
}

/// <summary>
/// When to show the health line: from a fault until five seconds without
/// another (client specification 8.3), so that a stumble as a machine starts
/// does not mark the whole session.
/// </summary>
public sealed class GlitchWatch
{
    private static readonly TimeSpan Quiet = TimeSpan.FromSeconds(5);
    private (long Underruns, long Dropped) _seen;
    private TimeSpan? _last;

    public bool Observe(AudioHealth health, TimeSpan now)
    {
        if (health.Underruns > _seen.Underruns || health.Dropped > _seen.Dropped)
        {
            _last = now;
        }
        _seen = (health.Underruns, health.Dropped);
        return now - _last < Quiet;
    }
}
