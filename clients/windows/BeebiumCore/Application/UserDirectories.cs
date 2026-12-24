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

/// <summary>
/// Where the client keeps its files (client specification 3.5): a tree of
/// its own, clients\gui, under the suite's per-user root. The server's files
/// are at the root and the client never writes among them.
/// </summary>
/// <param name="variable">Reads an environment variable.</param>
/// <param name="roaming">%APPDATA%, for settings and mappings.</param>
/// <param name="local">%LOCALAPPDATA%, for logs.</param>
public sealed class UserDirectories(Func<string, string?> variable, string roaming, string local)
{
    private const string Suite = "Beebium";
    private static readonly string Client = Path.Combine("clients", "gui");

    public static UserDirectories ForThisUser { get; } = new(
        Environment.GetEnvironmentVariable,
        Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    // BEEBIUM_USER_DIRPATH replaces the root, for client and server alike.
    private string? Override => variable("BEEBIUM_USER_DIRPATH") is { Length: > 0 } dirpath ? dirpath : null;

    /// <summary>The suite's per-user root: the server's files and every client's.</summary>
    public string RootDirpath => Override ?? Path.Combine(roaming, Suite);
    public string ConfigDirpath => Path.Combine(RootDirpath, Client);
    public string KeyboardMappingsDirpath => Path.Combine(ConfigDirpath, "keyboard-mappings");
    public string SettingsFilepath => Path.Combine(ConfigDirpath, "settings.json");
    public string ThumbnailsDirpath => Path.Combine(Override ?? Path.Combine(local, Suite), Client, "thumbnails");
    public string DraftsDirpath => Path.Combine(Override ?? Path.Combine(local, Suite), Client, "drafts");
    public string LogsDirpath => Path.Combine(Override ?? Path.Combine(local, Suite), Client, "logs");
}
