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

/// <summary>Whether the server is there (client specification 4.3).</summary>
public enum Liveness
{
    /// <summary>Events, heartbeats included, are arriving.</summary>
    Active,
    /// <summary>Heartbeats stopped with the stream still open; recoverable.</summary>
    Unreachable,
    /// <summary>The stream ended after the server announced its shutdown; terminal.</summary>
    Stopped,
    /// <summary>The stream ended with no announcement; terminal.</summary>
    Died,
}

/// <summary>
/// The liveness state machine, fed by SystemService.WatchServerStatus alone
/// (lifecycle-management.md section 1). The caller supplies the time.
/// </summary>
public sealed class LivenessTracker
{
    /// <summary>Two seconds over the server's half-second heartbeat.</summary>
    public static readonly TimeSpan Watchdog = TimeSpan.FromSeconds(2);

    private bool _shutdownWasAnnounced;
    private TimeSpan? _lastEvent;

    public Liveness State { get; private set; } = Liveness.Active;

    private bool IsTerminal => State is Liveness.Stopped or Liveness.Died;

    /// <summary>A status event of any kind arrived.</summary>
    public void OnEvent(TimeSpan now, bool announcesShutdown)
    {
        if (IsTerminal)
        {
            return;
        }
        _lastEvent = now;
        _shutdownWasAnnounced |= announcesShutdown;
        State = Liveness.Active;
    }

    /// <summary>Time passes. The watchdog is not armed until the first event.</summary>
    public void OnTick(TimeSpan now)
    {
        if (State == Liveness.Active && now - _lastEvent > Watchdog)
        {
            State = Liveness.Unreachable;
        }
    }

    /// <summary>The status stream ended, and not because this client cancelled it.</summary>
    public void OnStreamEnd()
    {
        if (!IsTerminal)
        {
            State = _shutdownWasAnnounced ? Liveness.Stopped : Liveness.Died;
        }
    }
}
