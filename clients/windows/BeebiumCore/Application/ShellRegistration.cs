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
using Beebium.Client.Machines;
using Microsoft.Win32;

namespace Beebium.Client.Application;

/// <summary>
/// Tells Windows that this client opens beebium:// links and saved machines'
/// documents, for this user only: an unpackaged application has no manifest
/// that says so.
/// </summary>
[SupportedOSPlatform("windows")]
public static class ShellRegistration
{
    private const string Scheme = "beebium", DocumentType = "Beebium.Machine";

    /// <summary>The user's own classes, which Windows reads before the computer's.</summary>
    public static RegistryKey OpenUserClasses() => Registry.CurrentUser.CreateSubKey(@"Software\Classes");

    /// <summary>Makes the executable the one that opens them.</summary>
    /// <returns>Whether anything had to be written; if so the shell is to be told.</returns>
    public static bool Register(RegistryKey classes, string executableFilepath)
    {
        var isChanged = false;
        foreach (var (path, name, value) in Values(executableFilepath))
        {
            using var key = classes.CreateSubKey(path);
            if (key.GetValue(name) as string != value)
            {
                key.SetValue(name, value);
                isChanged = true;
            }
        }
        return isChanged;
    }

    /// <summary>Removes the registration, whichever copy of the client made it.</summary>
    public static void Unregister(RegistryKey classes)
    {
        foreach (var path in new[] { Scheme, DocumentType, MachineNames.Suffix })
        {
            classes.DeleteSubKeyTree(path, throwOnMissingSubKey: false);
        }
    }

    // A key's own value has the empty name.
    private static (string Path, string Name, string Value)[] Values(string executableFilepath)
    {
        var icon = $"\"{executableFilepath}\",0";
        var command = $"\"{executableFilepath}\" \"%1\"";
        return
        [
            (Scheme, "", "URL:Beebium machine"),
            (Scheme, "URL Protocol", ""),
            ($@"{Scheme}\DefaultIcon", "", icon),
            ($@"{Scheme}\shell\open\command", "", command),
            (DocumentType, "", "Beebium machine"),
            ($@"{DocumentType}\DefaultIcon", "", icon),
            ($@"{DocumentType}\shell\open\command", "", command),
            (MachineNames.Suffix, "", DocumentType),
        ];
    }
}
