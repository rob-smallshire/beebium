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

/// <summary>A file dialog, which remembers its own folder: no two share one.</summary>
/// <param name="Name">What its folder is kept by in the settings.</param>
public readonly record struct FileDialog(string Name, bool IsSave)
{
    public static readonly FileDialog
        InsertDisc = new("InsertDisc", false),
        InsertTape = new("InsertTape", false),
        NewBlankDisc = new("NewBlankDisc", true),
        NewBlankTape = new("NewBlankTape", true),
        SaveDiscCopy = new("SaveDiscCopy", true),
        SaveTapeCopy = new("SaveTapeCopy", true),
        OpenMachine = new("OpenMachine", false),
        SaveMachine = new("SaveMachine", true),
        MoveMachine = new("MoveMachine", true),
        ChooseServers = new("ChooseServers", false),
        ImportPreset = new("ImportPreset", false),
        ExportPreset = new("ExportPreset", true);

    /// <summary>The one that chooses a path of a machine being made.</summary>
    public static FileDialog Configure(string key, bool isSave) => new($"Configure-{key}", isSave);
}

/// <summary>
/// Where each file dialog starts (client specification 3.6): the folder last
/// chosen in it, else Documents, and never among the server's templates or
/// the per-user files, where a blank tape was once recorded over.
/// </summary>
public sealed class DialogLocations(SettingsStore settings, string documentsDirpath, string userRootDirpath)
{
    public string StartDirpath(FileDialog dialog) =>
        settings.Current.DialogDirpaths.TryGetValue(dialog.Name, out var dirpath)
        && Directory.Exists(dirpath) && !IsExcluded(dirpath) && (!dialog.IsSave || IsWritable(dirpath))
            ? dirpath : documentsDirpath;

    public void Remember(FileDialog dialog, string chosenFilepath)
    {
        if (Path.GetDirectoryName(Path.GetFullPath(chosenFilepath)) is { } dirpath && !IsExcluded(dirpath))
        {
            settings.Update(s => s.WithDialogDirpath(dialog.Name, dirpath));
        }
    }

    private bool IsExcluded(string dirpath)
    {
        static string[] Parts(string path) =>
            Path.GetFullPath(path).Split([Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar], StringSplitOptions.RemoveEmptyEntries);
        var (parts, root) = (Parts(dirpath), Parts(userRootDirpath));
        if (parts.Take(root.Length).SequenceEqual(root, StringComparer.OrdinalIgnoreCase))
        {
            return true;
        }
        // The templates, installed ("blank-discs") or in a source tree ("discs/blank").
        return parts.Select((part, i) => (Part: part.ToLowerInvariant(), Parent: i > 0 ? parts[i - 1].ToLowerInvariant() : ""))
            .Any(p => p is { Part: "blank-discs" or "blank-tapes" } or { Part: "blank", Parent: "discs" or "tapes" });
    }

    // Permissions on Windows are told only by trying.
    private static bool IsWritable(string dirpath)
    {
        try
        {
            using var probe = new FileStream(Path.Combine(dirpath, $".beebium-{Guid.NewGuid():N}"), new FileStreamOptions
            {
                Mode = FileMode.CreateNew,
                Access = FileAccess.Write,
                Options = FileOptions.DeleteOnClose,
            });
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
