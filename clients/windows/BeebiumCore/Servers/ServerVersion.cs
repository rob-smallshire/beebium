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

namespace Beebium.Client.Servers;

/// <summary>
/// Whether a server is the version this app is (client specification 4.2a).
/// One that is not still works if the protocol is the same, so the user is
/// told and nothing is refused.
/// </summary>
public static class ServerVersion
{
    /// <summary>What to say of a server, which is nothing when it is the app's own version.</summary>
    /// <param name="server">Empty from a server too old to tell.</param>
    public static string Notice(string server, string app) => server == app ? ""
        : $"This server is {(server.Length > 0 ? $"Beebium {server}" : "an older version of Beebium")}; this app is {app}.";

    /// <summary>The version of the servers installed there: empty when they are too old to tell, null when they cannot be run.</summary>
    public static async Task<string?> Of(ServerLocation servers, RunCommand run)
    {
        var result = await run(servers.ServerFilepath, ["--version"]).ConfigureAwait(false);
        // "beebium-server 0.29.0 (d0f1d9bf, 2026-12-05)", the build in brackets being newer than the option.
        return result.IsOk ? result.Output.Trim().Split(' ').ElementAtOrDefault(1) ?? "" : result.ExitCode is null ? null : "";
    }
}
