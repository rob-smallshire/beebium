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

namespace Beebium.Client.Machines;

/// <summary>A saved machine's name is its directory's, without the suffix (docs/machine-directory.md).</summary>
public static class MachineNames
{
    public const string Suffix = ".beebium-machine";
    private const string Forbidden = "\\/:*?\"<>|";
    private static readonly HashSet<string> Devices = new(
        ["CON", "PRN", "AUX", "NUL", .. Enumerable.Range(1, 9).SelectMany(n => new[] { $"COM{n}", $"LPT{n}" })], StringComparer.OrdinalIgnoreCase);

    public static string DirpathFor(string folderDirpath, string name) => Path.Combine(folderDirpath, NameOf(name.Trim()) + Suffix);

    public static string NameOf(string machineDirpath)
    {
        var name = Path.GetFileName(Path.TrimEndingDirectorySeparator(machineDirpath));
        return name.EndsWith(Suffix, StringComparison.OrdinalIgnoreCase) ? name[..^Suffix.Length] : name;
    }

    /// <summary>Why Windows could not name a folder so, or null.</summary>
    public static string? Problem(string name)
    {
        var trimmed = name.Trim();
        return trimmed.Trim('.', ' ').Length == 0 ? "A machine needs a name."
            : trimmed.Any(IsForbidden) ? $"A name cannot hold any of {string.Join(' ', Forbidden.AsEnumerable())}"
            : Devices.Contains(trimmed.Split('.')[0]) ? $"Windows keeps the name {trimmed} for itself."
            : null;
    }

    /// <summary>The name, or the nearest to it that Windows could give a folder: a machine not yet saved may be called anything.</summary>
    public static string ForFolder(string name)
    {
        var usable = string.Concat(name.Trim().Select(c => IsForbidden(c) ? '-' : c));
        return Problem(usable) is null ? usable
            : usable.Trim('.', ' ').Length == 0 ? "Machine"
            : $"Machine {usable}";
    }

    private static bool IsForbidden(char c) => Forbidden.Contains(c, StringComparison.Ordinal) || char.IsControl(c);
}
