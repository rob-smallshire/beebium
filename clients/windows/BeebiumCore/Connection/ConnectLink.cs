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

/// <summary>The deep link beebium://connect?host=H&amp;port=P (client specification 4.1).</summary>
public static class ConnectLink
{
    /// <summary>Where the link points, or null if it is not such a link.</summary>
    public static Endpoint? Parse(string text)
    {
        if (!Uri.TryCreate(text, UriKind.Absolute, out var link)
            || !link.Scheme.Equals("beebium", StringComparison.OrdinalIgnoreCase)
            || !link.Host.Equals("connect", StringComparison.OrdinalIgnoreCase))
        {
            return null;
        }
        var items = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var item in link.Query.TrimStart('?').Split('&', StringSplitOptions.RemoveEmptyEntries))
        {
            var parts = item.Split('=', 2);
            items.TryAdd(parts[0], parts.Length == 2 ? Uri.UnescapeDataString(parts[1]) : "");
        }
        if (!items.TryGetValue("host", out var host) || host.Length == 0)
        {
            return null;
        }
        var address = host.Contains(':', StringComparison.Ordinal) ? $"[{host}]" : host;
        return Endpoint.Parse(items.TryGetValue("port", out var port) ? $"{address}:{port}" : address);
    }
}
