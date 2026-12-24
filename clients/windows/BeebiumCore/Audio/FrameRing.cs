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
/// A lock-free ring of audio frames, each of some 32-bit fields: one writer
/// thread, one reader. All fields of a frame are written and read together,
/// so they cannot come apart. A write that does not fit is cut short, never
/// waited for.
/// </summary>
public sealed class FrameRing(int capacity, int fields)
{
    private readonly uint[] _words = new uint[capacity * fields];
    // Counts of frames, for ever upwards.
    private long _written, _read;

    public int Fields => fields;
    public int Available => (int)(Volatile.Read(ref _written) - Volatile.Read(ref _read));

    /// <returns>How many of the frames went in.</returns>
    public int Write(ReadOnlySpan<uint> frames)
    {
        var count = Math.Min(frames.Length / fields, capacity - Available);
        var at = (int)(_written % capacity);
        var first = Math.Min(count, capacity - at);
        frames[..(first * fields)].CopyTo(_words.AsSpan(at * fields));
        frames[(first * fields)..(count * fields)].CopyTo(_words);
        Volatile.Write(ref _written, _written + count);
        return count;
    }

    /// <summary>Lets everything held go unread; the reader's to call.</summary>
    public void Clear() => Volatile.Write(ref _read, Volatile.Read(ref _written));

    /// <returns>How many frames came out.</returns>
    public int Read(Span<uint> frames)
    {
        var count = Math.Min(frames.Length / fields, Available);
        var at = (int)(_read % capacity);
        var first = Math.Min(count, capacity - at);
        _words.AsSpan(at * fields, first * fields).CopyTo(frames);
        _words.AsSpan(0, (count - first) * fields).CopyTo(frames[(first * fields)..]);
        Volatile.Write(ref _read, _read + count);
        return count;
    }
}
