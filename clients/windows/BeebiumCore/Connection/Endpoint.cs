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

using System.Globalization;

namespace Beebium.Client.Connection;

/// <summary>Where a server listens (client specification 4.1).</summary>
/// <param name="Host">A name, an IPv4 address or an IPv6 address without brackets.</param>
public sealed record Endpoint(string Host, int Port = Endpoint.DefaultPort)
{
    public const int DefaultPort = 48875;

    /// <summary>"host:port", an IPv6 address bracketed: what the user sees and types.</summary>
    public override string ToString() => string.Create(CultureInfo.InvariantCulture,
        $"{(Host.Contains(':', StringComparison.Ordinal) ? $"[{Host}]" : Host)}:{Port}");

    /// <summary>Whether it is the same place however it was spelt.</summary>
    public bool IsSameAs(Endpoint other) =>
        Port == other.Port && string.Equals(Host, other.Host, StringComparison.OrdinalIgnoreCase);

    /// <summary>
    /// "host:port", a bare host with the default port, or an IPv6 address,
    /// in brackets if it has a port. Null for anything else.
    /// </summary>
    public static Endpoint? Parse(string text)
    {
        text = text.Trim();
        if (text.StartsWith('['))
        {
            var close = text.IndexOf(']', StringComparison.Ordinal);
            if (close < 2)
            {
                return null;
            }
            var (host, rest) = (text[1..close], text[(close + 1)..]);
            if (!IsIPv6(host))
            {
                return null;
            }
            if (rest.Length == 0)
            {
                return new Endpoint(host);
            }
            return rest[0] == ':' && ParsePort(rest[1..]) is { } bracketedPort ? new Endpoint(host, bracketedPort) : null;
        }
        var colon = text.LastIndexOf(':');
        if (colon < 0)
        {
            return IsHost(text) ? new Endpoint(text) : null;
        }
        if (text.IndexOf(':', StringComparison.Ordinal) != colon)
        {
            return IsIPv6(text) ? new Endpoint(text) : null;  // several colons and no brackets
        }
        return IsHost(text[..colon]) && ParsePort(text[(colon + 1)..]) is { } port ? new Endpoint(text[..colon], port) : null;
    }

    private static int? ParsePort(string text) =>
        int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var port) && port is >= 1 and <= 65535
            ? port : null;

    private static bool IsHost(string text) => Uri.CheckHostName(text) is UriHostNameType.Dns or UriHostNameType.IPv4;

    private static bool IsIPv6(string text) => Uri.CheckHostName(text) == UriHostNameType.IPv6;

    /// <summary>The recent connections after one to <paramref name="added"/>: it first, no place twice.</summary>
    public static IReadOnlyList<Endpoint> UpdatedRecents(IEnumerable<Endpoint> recents, Endpoint added, int cap) =>
        recents.Where(r => !r.IsSameAs(added)).Prepend(added).Take(cap).ToList();
}
