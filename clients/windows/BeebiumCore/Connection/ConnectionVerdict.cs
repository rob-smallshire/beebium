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

/// <summary>
/// What a machine window shows about its connection: one verdict from
/// liveness and recovery, so every part of the window agrees (client
/// specification 4.3, 4.4).
/// </summary>
public enum ConnectionVerdict
{
    Live,
    Unreachable,
    Reconnecting,
    CouldNotReconnect,
    Stopped,
    Died,
}

/// <summary>The overlay over the frozen picture. No title: no overlay.</summary>
public sealed record OverlayContent(string Title, string Detail, bool HasSpinner = false, bool CanRetry = false)
{
    /// <summary>What to show for a verdict, or null when the connection is live.</summary>
    public static OverlayContent? For(ConnectionVerdict verdict, string machine, int attempt) => verdict switch
    {
        ConnectionVerdict.Live => null,
        ConnectionVerdict.Unreachable => new($"Connection to {machine} lost", "Trying to reconnect...", HasSpinner: true),
        ConnectionVerdict.Reconnecting => new($"Reconnecting to {machine}", $"Attempt {attempt} of {ReconnectPolicy.MaxAttempts}.", HasSpinner: true),
        ConnectionVerdict.CouldNotReconnect => new($"Could not reconnect to {machine}", "The machine did not answer.", CanRetry: true),
        ConnectionVerdict.Stopped => new($"{machine} stopped", "The emulator was shut down."),
        ConnectionVerdict.Died => new($"{machine} stopped unexpectedly", "The emulator ended without shutting down."),
        _ => throw new ArgumentOutOfRangeException(nameof(verdict)),
    };

    /// <summary>A recovery outranks the raw liveness: a stream that died reads as reconnecting.</summary>
    public static ConnectionVerdict Verdict(Liveness liveness, RecoveryPhase phase) => (phase, liveness) switch
    {
        (RecoveryPhase.Waiting or RecoveryPhase.Attempting, _) => ConnectionVerdict.Reconnecting,
        (RecoveryPhase.GaveUp, _) => ConnectionVerdict.CouldNotReconnect,
        (_, Liveness.Active) => ConnectionVerdict.Live,
        (_, Liveness.Unreachable) => ConnectionVerdict.Unreachable,
        (_, Liveness.Stopped) => ConnectionVerdict.Stopped,
        _ => ConnectionVerdict.Died,
    };
}
