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

namespace Beebium.Client.Presets;

/// <summary>A disc or tape image in a preset: a file's URI, or a bare name for the server to find in its library.</summary>
public static class ImageUri
{
    public static string ToPath(string uri) =>
        Uri.TryCreate(uri, UriKind.Absolute, out var parsed) && parsed.IsFile && uri.StartsWith("file:", StringComparison.OrdinalIgnoreCase) ? parsed.LocalPath : uri;

    /// <summary>Null for nothing, which is how a preset has an empty drive.</summary>
    public static string? From(string text)
    {
        var path = text.Trim();
        return path.Length == 0 ? null : !Path.IsPathFullyQualified(path) ? path
            // Its characters are escaped one part at a time: "#" would end the URI's path.
            : "file:///" + string.Join('/', path.Replace('\\', '/').TrimStart('/').Split('/').Select(Escape));
    }

    // The drive's colon stays, as in every such URI.
    private static string Escape(string part) => part.Length == 2 && part[1] == ':' ? part : Uri.EscapeDataString(part);
}
