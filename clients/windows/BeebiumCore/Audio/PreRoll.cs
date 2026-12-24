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
/// How much sound is held before any is played (client specification 8.3),
/// the other clients' policy: 120 ms, and 60 ms more after each underrun up
/// to 480 ms, never less again this connection, since going back would only
/// find the same stall. After an underrun it is silent until the ring holds
/// the new target: one gap, then steady sound.
/// </summary>
public sealed class PreRoll(int sampleRate)
{
    public const int CapacityMs = 500;
    private const int InitialMs = 120, StepMs = 60, MaximumMs = 480;

    private volatile int _targetMs = InitialMs;

    public int TargetMs => _targetMs;
    public int TargetFrames => _targetMs * sampleRate / 1000;
    public bool IsPriming { get; private set; } = true;

    /// <summary>Whether to play from a ring that holds this much.</summary>
    public bool MayPlay(int available)
    {
        IsPriming = IsPriming && available < TargetFrames;
        return !IsPriming;
    }

    public void OnUnderrun()
    {
        _targetMs = Math.Min(MaximumMs, _targetMs + StepMs);
        Prime();
    }

    /// <summary>Holds playing back until the target is reached again.</summary>
    public void Prime() => IsPriming = true;
}
