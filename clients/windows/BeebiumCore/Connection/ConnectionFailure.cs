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

using Grpc.Core;

namespace Beebium.Client.Connection;

public enum FailureKind
{
    /// <summary>Nothing answered at the address in time.</summary>
    Unreachable,
    /// <summary>The server speaks another protocol, or is too old to say (client specification 4.2).</summary>
    Incompatible,
    /// <summary>The server answered with an error.</summary>
    Refused,
}

/// <summary>Why a connection attempt failed: a sentence of ours, and the detail in full (client specification 3.4).</summary>
public sealed record ConnectionFailure(FailureKind Kind, string Sentence, string Detail)
{
    public static ConnectionFailure From(RpcException error, Endpoint endpoint) =>
        error.StatusCode is StatusCode.Unavailable or StatusCode.DeadlineExceeded
            ? new(FailureKind.Unreachable, $"No machine answered at {endpoint}.", Cause(error))
            : new(FailureKind.Refused, $"The machine at {endpoint} refused the connection.", Cause(error));

    // What the system said, where there is that: gRPC wraps it in words of its own.
    private static string Cause(RpcException error) =>
        error.Status.DebugException?.GetBaseException().Message ?? error.Status.Detail;

    /// <summary>The refusal of a server whose protocol is not this client's, or null if it is.</summary>
    public static ConnectionFailure? FromProtocol(SystemInfo info, string clientFingerprint)
    {
        if (info.ProtocolFingerprint == clientFingerprint)
        {
            return null;
        }
        static string OrNone(string text, string none) => text.Length > 0 ? text : none;
        return new(FailureKind.Incompatible,
            info.ProtocolFingerprint.Length == 0
                ? "The server does not report its protocol, so it is older than this client and cannot be used with it."
                : "The server speaks a different protocol from this client. Use a server and a client from the same release.",
            $"Server: {OrNone(info.ExecutablePath, "(path not reported)")}\n"
            + $"Server protocol: {OrNone(info.ProtocolFingerprint, "(none)")}\n"
            + $"Client protocol: {clientFingerprint}");
    }
}
