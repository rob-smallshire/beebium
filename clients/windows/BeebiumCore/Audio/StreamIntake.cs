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
/// What of the server's stream goes into the ring. Counts what the server
/// dropped, exactly, from the chunks' sequence numbers, and lets the stale
/// burst go by: a server that nobody was listening to hands its next
/// subscriber up to a second of old sound at once.
/// </summary>
public sealed class StreamIntake(int sampleRate)
{
    // The burst comes as fast as the network takes it, and is over by this.
    private static readonly TimeSpan BurstLasts = TimeSpan.FromMilliseconds(300);
    private ulong? _first;
    private ulong _expected;
    private TimeSpan _firstAt;

    public long Dropped { get; private set; }

    /// <summary>Takes a chunk's numbers; true if its sound is to be played.</summary>
    public bool Accept(ulong sequence, uint sampleCount, TimeSpan now)
    {
        if (_first is null)
        {
            (_first, _firstAt) = (sequence, now);
        }
        else if (sequence > _expected)
        {
            Dropped += (long)(sequence - _expected);
        }
        _expected = sequence + sampleCount;
        // In its first second a server has only its start to tell: the beep.
        return _first <= (ulong)sampleRate || now - _firstAt >= BurstLasts;
    }
}
