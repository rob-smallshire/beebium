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

using System.Diagnostics;
using Beebium.Client.Application;
using Microsoft.UI.Xaml;
using Microsoft.Windows.Storage.Pickers;

namespace Beebium;

/// <summary>The open and save dialogs, each started in its own folder and remembering it (client specification 3.6).</summary>
internal static class FileDialogs
{
    /// <returns>The path chosen, or null.</returns>
    public static async Task<string?> Open(XamlRoot owner, FileDialog dialog, string title, string kind, IReadOnlyList<string> extensions)
    {
        var picker = new FileOpenPicker(owner.ContentIslandEnvironment.AppWindowId)
        {
            Title = title,
            SuggestedFolder = App.Current.Dialogs.StartDirpath(dialog),
        };
        if (extensions.Count > 0)
        {
            picker.FileTypeChoices.Add(kind, [.. extensions]);
        }
        // Never only the kinds known here: what a file is, the server says.
        picker.FileTypeChoices.Add("All files", ["*"]);
        return Remember(dialog, (await picker.PickSingleFileAsync())?.Path);
    }

    public static async Task<string?> Save(XamlRoot owner, FileDialog dialog, string title, string filename, string kind)
    {
        var extension = Path.GetExtension(filename);
        var picker = new FileSavePicker(owner.ContentIslandEnvironment.AppWindowId)
        {
            Title = title,
            SuggestedFolder = App.Current.Dialogs.StartDirpath(dialog),
            SuggestedFileName = Path.GetFileNameWithoutExtension(filename),
        };
        if (extension.Length > 0)
        {
            picker.DefaultFileExtension = extension;
            picker.FileTypeChoices.Add(kind.Length > 0 ? kind : $"{extension} files", [extension]);
        }
        return Remember(dialog, (await picker.PickSaveFileAsync())?.Path);
    }

    public static async Task<string?> Folder(XamlRoot owner, FileDialog dialog)
    {
        var picker = new FolderPicker(owner.ContentIslandEnvironment.AppWindowId) { SuggestedFolder = App.Current.Dialogs.StartDirpath(dialog) };
        var dirpath = (await picker.PickSingleFolderAsync())?.Path;
        if (dirpath is not null)
        {
            // Remembered as the folder of something in it: it is the folder itself that was chosen.
            App.Current.Dialogs.Remember(dialog, Path.Combine(dirpath, "chosen"));
        }
        return dirpath;
    }

    /// <summary>Shows a file selected in its folder, in Explorer.</summary>
    public static void Reveal(string filepath) => Explore($"/select,\"{filepath}\"");

    public static void OpenFolder(string dirpath) => Explore($"\"{dirpath}\"");

    private static void Explore(string arguments)
    {
        try
        {
            using var explorer = Process.Start("explorer.exe", arguments);
        }
        catch (System.ComponentModel.Win32Exception e)
        {
            App.Current.Log($"Explorer did not start: {e.Message}");
        }
    }

    private static string? Remember(FileDialog dialog, string? filepath)
    {
        if (filepath is { Length: > 0 })
        {
            App.Current.Dialogs.Remember(dialog, filepath);
            return filepath;
        }
        return null;
    }
}
