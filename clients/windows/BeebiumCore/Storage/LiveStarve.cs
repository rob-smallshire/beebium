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

namespace Beebium.Client.Storage;

public enum LiveStarve
{
    None,
    /// <summary>Samples made up as silence: the machine has run out of them.</summary>
    Underrun,
    /// <summary>Samples dropped: they come faster than the machine takes them.</summary>
    Overrun,
}

/// <summary>
/// Tells once when a live input is failing to keep up (client specification
/// 9.0): fed the server's counts each second, it raises a condition whose
/// count grew in three seconds running, and does not raise it again until
/// the count has been still for as long.
/// </summary>
public sealed class LiveStarveDetector
{
    private const int Seconds = 3;
    private readonly Count _overruns = new(), _underruns = new();

    /// <returns>What this second raises.</returns>
    public LiveStarve Feed(ulong overruns, ulong underruns)
    {
        var isOver = _overruns.Raises(overruns);
        return _underruns.Raises(underruns) ? LiveStarve.Underrun : isOver ? LiveStarve.Overrun : LiveStarve.None;
    }

    public static RowMessage Message(LiveStarve condition, ulong overruns, ulong underruns, int sampleRate) =>
        condition == LiveStarve.Underrun
            ? new("The live input is not keeping up with the Beeb; some of the tape is being made up as silence.",
                string.Create(CultureInfo.CurrentCulture, $"{(double)underruns / sampleRate:N1} s of silence made up since the stream began."))
            : new("The live input is arriving faster than the Beeb can take it; some of the tape is being dropped.",
                string.Create(CultureInfo.CurrentCulture, $"{overruns:N0} {(overruns == 1 ? "sample" : "samples")} dropped since the stream began."));

    private sealed class Count
    {
        // The first count is where it starts from, not a second's growth.
        private ulong? _last;
        private int _growing, _still;
        private bool _isArmed = true;

        public bool Raises(ulong count)
        {
            var grew = count > _last;
            var isFirst = _last is null;
            _last = count;
            if (isFirst)
            {
                return false;
            }
            (_growing, _still) = grew ? (_growing + 1, 0) : (0, _still + 1);
            _isArmed |= _still >= Seconds;
            if (!_isArmed || _growing < Seconds)
            {
                return false;
            }
            _isArmed = false;
            return true;
        }
    }
}
