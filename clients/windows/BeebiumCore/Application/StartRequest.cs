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

namespace Beebium.Client.Application;

public enum StartAction
{
    Open,
    Register,
    Unregister,
}

/// <summary>What the client was started for, from its command line.</summary>
/// <param name="Request">
/// A link, the full path of a saved machine or a preset's id; null for the home window.
/// </param>
public sealed record StartRequest(StartAction Action, string? Request)
{
    public static StartRequest From(IReadOnlyList<string> arguments, string currentDirpath) => arguments switch
    {
        [] => new(StartAction.Open, null),
        ["--register"] => new(StartAction.Register, null),
        ["--unregister"] => new(StartAction.Unregister, null),
        [var request, ..] => new(StartAction.Open, FullPathOf(request, currentDirpath) ?? request),
    };

    // The client that opens it may be another process, with a current directory of its own.
    private static string? FullPathOf(string request, string currentDirpath)
    {
        var path = Path.Combine(currentDirpath, request);
        return Path.Exists(path) ? Path.GetFullPath(path) : null;
    }
}
