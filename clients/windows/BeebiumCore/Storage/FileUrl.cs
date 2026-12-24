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

namespace Beebium.Client.Storage;

/// <summary>A path as the server takes and gives it: a percent-encoded file URL.</summary>
public static class FileUrl
{
    public static string FromPath(string filepath) =>
        // The builder encodes what a path may hold and a URL may not: "%", "#" and "?" among them.
        new UriBuilder(Uri.UriSchemeFile, "") { Path = string.Join('/', Path.GetFullPath(filepath).Replace('\\', '/').Split('/').Select(EscapePart)) }
            .Uri.AbsoluteUri;

    /// <summary>The path a URL names; anything else, a preset's bare path say, as it is.</summary>
    public static string ToPath(string url) =>
        url.StartsWith("file:", StringComparison.OrdinalIgnoreCase) && Uri.TryCreate(url, UriKind.Absolute, out var uri) ? uri.LocalPath : url;

    // A drive's colon stays as it is.
    private static string EscapePart(string part) => Uri.EscapeDataString(part).Replace("%3A", ":", StringComparison.Ordinal);
}
