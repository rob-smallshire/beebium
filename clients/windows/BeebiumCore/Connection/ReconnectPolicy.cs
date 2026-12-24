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

namespace Beebium.Client.Connection;

public enum RecoveryPhase
{
    /// <summary>Nothing to recover.</summary>
    Idle,
    /// <summary>An attempt is scheduled.</summary>
    Waiting,
    /// <summary>A reconnect is in progress.</summary>
    Attempting,
    /// <summary>Attempts are exhausted; Retry starts again.</summary>
    GaveUp,
}

/// <summary>
/// When to reconnect, and for how long to keep trying (client specification
/// 4.4). Pure: the caller owns the timer and the reconnect, and tells the
/// policy what happened. Each step answers how long to wait before the next
/// attempt: zero for now, null for no attempt.
/// </summary>
public sealed class ReconnectPolicy
{
    public const int MaxAttempts = 8;
    private static readonly TimeSpan FirstDelay = TimeSpan.FromSeconds(0.5);
    private static readonly TimeSpan MaxDelay = TimeSpan.FromSeconds(8);

    private bool _isClosed;

    public RecoveryPhase Phase { get; private set; }

    /// <summary>The attempt in progress or next, from 1.</summary>
    public int Attempt { get; private set; }

    /// <summary>The connection died: start recovering.</summary>
    public TimeSpan? OnConnectionLost()
    {
        if (_isClosed || Phase != RecoveryPhase.Idle)
        {
            return null;
        }
        Attempt = 1;
        return Schedule();
    }

    /// <summary>Connected, for the first time or again.</summary>
    public void OnConnected() => Reset();

    /// <summary>An attempt did not connect.</summary>
    public TimeSpan? OnAttemptFailed()
    {
        if (_isClosed || Phase != RecoveryPhase.Attempting)
        {
            return null;
        }
        Attempt++;
        return Schedule();
    }

    /// <summary>The wait is over.</summary>
    public TimeSpan? OnTimer() => _isClosed || Phase != RecoveryPhase.Waiting ? null : AttemptNow();

    /// <summary>The server announced its shutdown: an intentional stop is never fought.</summary>
    public void OnGracefulStop() => Reset();

    /// <summary>The window is closing: recovery ends before the teardown.</summary>
    public void OnWindowClosing()
    {
        _isClosed = true;
        Reset();
    }

    /// <summary>The user asked to try again after recovery gave up.</summary>
    public TimeSpan? OnRetry() => _isClosed || Phase != RecoveryPhase.GaveUp ? null : AttemptAfresh();

    /// <summary>
    /// Woke from full system sleep: the connection is very likely dead
    /// whatever it last looked like, so try now with the backoff reset.
    /// </summary>
    public TimeSpan? OnWake(bool connectionIsLive)
    {
        var nothingToRecover = Phase == RecoveryPhase.Idle && !connectionIsLive;
        return _isClosed || Phase == RecoveryPhase.Attempting || nothingToRecover ? null : AttemptAfresh();
    }

    /// <summary>Going to full system sleep: the pending attempt is dropped, and waking tries at once.</summary>
    public void OnWillSleep()
    {
        if (Phase == RecoveryPhase.Waiting)
        {
            Phase = RecoveryPhase.GaveUp;
        }
    }

    private void Reset()
    {
        Phase = RecoveryPhase.Idle;
        Attempt = 0;
    }

    private TimeSpan AttemptNow()
    {
        Phase = RecoveryPhase.Attempting;
        return TimeSpan.Zero;
    }

    private TimeSpan AttemptAfresh()
    {
        Attempt = 1;
        return AttemptNow();
    }

    private TimeSpan? Schedule()
    {
        if (Attempt > MaxAttempts)
        {
            Phase = RecoveryPhase.GaveUp;
            return null;
        }
        Phase = RecoveryPhase.Waiting;
        var delay = FirstDelay * Math.Pow(2, Attempt - 1);
        return delay < MaxDelay ? delay : MaxDelay;
    }
}
