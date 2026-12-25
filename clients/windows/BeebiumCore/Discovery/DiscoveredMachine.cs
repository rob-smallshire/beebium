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

using Beebium.Client.Application;
using Beebium.Client.Connection;
using Beebium.Client.Servers;

namespace Beebium.Client.Discovery;

/// <summary>A server advertised on the network, resolved.</summary>
/// <param name="Key">The full service name, which identifies it while it is advertised.</param>
/// <param name="Name">The instance name: what the machine is called.</param>
/// <param name="IsOnThisHost">Whether its address is one of this host's.</param>
public sealed record DiscoveredMachine(
    string Key, string Name, Endpoint Endpoint, bool IsOnThisHost, IReadOnlyDictionary<string, string> Txt)
{
    /// <summary>The machine's model as its advertisement names it; empty from a server that does not say.</summary>
    public string ModelName => Txt.GetValueOrDefault("model_name") ?? Txt.GetValueOrDefault("model") ?? "";

    /// <summary>What to say of its version (client specification 4.2a): nothing of one that does not advertise it.</summary>
    public string VersionNotice => Txt.TryGetValue("version", out var version) ? ServerVersion.Notice(version, AppVersion.Number) : "";

    public string Uuid => Txt.GetValueOrDefault("uuid") ?? "";

    /// <summary>Whether another announcement says the same; they are repeated.</summary>
    public bool IsSameAs(DiscoveredMachine other) => this with { Txt = other.Txt } == other
        && Txt.Count == other.Txt.Count && Txt.All(pair => other.Txt.GetValueOrDefault(pair.Key) == pair.Value);

    /// <summary>This host's first, then by name (client specification 4.1).</summary>
    public static int Compare(DiscoveredMachine a, DiscoveredMachine b)
    {
        var byPlace = b.IsOnThisHost.CompareTo(a.IsOnThisHost);
        var byName = byPlace != 0 ? byPlace : StringComparer.CurrentCultureIgnoreCase.Compare(a.Name, b.Name);
        return byName != 0 ? byName : StringComparer.Ordinal.Compare(a.Key, b.Key);
    }

    /// <summary>Whether it is the machine a session is connected to: by its uuid, else by its address.</summary>
    public bool IsMachineOf(MachineSession session) => session.Endpoint is { } endpoint
        && ((Uuid.Length > 0 && Uuid == session.Identity.Uuid) || Endpoint.IsSameAs(endpoint));
}
