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

using System.Runtime.Versioning;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Win32;

namespace Beebium.Client.Connection;

/// <summary>
/// This host's fingerprint, by the recipe the server uses (host_identity's
/// HostFingerprint.hpp): what tells a client that it and a server are on one
/// host (client specification 3.2).
/// </summary>
public static class HostIdentity
{
    // Part of the protocol: both ends hash this exact prefix.
    private const string Domain = "beebium-host-v1:";

    public static string FingerprintOf(string identifier) =>
        Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(Domain + identifier)));

    /// <summary>This host's fingerprint, or an empty string if it will not identify itself.</summary>
    [SupportedOSPlatform("windows")]
    public static string Fingerprint()
    {
        using var machine = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry64);
        using var key = machine.OpenSubKey(@"SOFTWARE\Microsoft\Cryptography");
        return key?.GetValue("MachineGuid") is string { Length: > 0 } identifier ? FingerprintOf(identifier) : "";
    }

    /// <summary>
    /// Whether the two are one host. Fails closed: an unknown fingerprint on
    /// either side is not a match, nor are two of them.
    /// </summary>
    public static bool IsSameHost(string server, string client) =>
        server.Length > 0 && client.Length > 0 && server == client;
}
