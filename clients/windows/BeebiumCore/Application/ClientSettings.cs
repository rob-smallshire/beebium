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

using System.Text.Json;
using System.Text.Json.Serialization;
using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Beebium.Client.Display;
using Beebium.Client.Keyboard;

namespace Beebium.Client.Application;

/// <summary>What the client remembers between launches, in settings.json.</summary>
public sealed record ClientSettings
{
    private const int RecentsCap = 8, RecentFilesCap = 10;
    private static readonly JsonSerializerOptions Format = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Converters = { new JsonStringEnumConverter(JsonNamingPolicy.CamelCase) },
    };

    /// <summary>The places connected to, the latest first, as they are typed.</summary>
    public IReadOnlyList<string> RecentConnections { get; init; } = [];

    /// <summary>The keyboard mapping in use, by its id.</summary>
    public string KeyboardMappingId { get; init; } = BuiltInMappings.Logical.Id;

    /// <summary>The volumes and mutes, by <see cref="Audio.Mixer"/>'s names.</summary>
    public IReadOnlyDictionary<string, MixerSetting> Mixer { get; init; } = new Dictionary<string, MixerSetting>();

    /// <summary>The disc images inserted, the latest first; the user's own files only.</summary>
    public IReadOnlyList<string> RecentDiscs { get; init; } = [];
    public IReadOnlyList<string> RecentTapes { get; init; } = [];

    /// <summary>The directories of the saved machines opened or saved, the latest first.</summary>
    public IReadOnlyList<string> RecentMachines { get; init; } = [];

    /// <summary>The preset a new machine was last configured from, by its id.</summary>
    public string LastPresetId { get; init; } = "";

    /// <summary>The folder of the servers to use; empty for those on the path.</summary>
    public string ServersDirpath { get; init; } = "";

    /// <summary>Where each file dialog was last used, by <see cref="DialogLocations"/>'s keys.</summary>
    public IReadOnlyDictionary<string, string> DialogDirpaths { get; init; } = new Dictionary<string, string>();

    public bool IsSidebarShown { get; init; } = true;
    public SidebarMode SidebarMode { get; init; }
    public bool IsStatusBarShown { get; init; } = true;

    /// <summary>Whether a Mode 7 copy has the characters displayed rather than those of the codes.</summary>
    public bool CopiesMode7AsDisplayed { get; init; }

    /// <summary>When the cursor shows over a machine that has a pointing device.</summary>
    public Pointing.HostPointerState HostPointer { get; init; } = Pointing.HostPointerState.ShownWhenApart;

    /// <summary>How the picture is shown in a new window.</summary>
    public VideoSettings Video { get; init; } = new();

    [JsonIgnore]
    public IReadOnlyList<Endpoint> Recents => RecentConnections.Select(Endpoint.Parse).OfType<Endpoint>().ToList();

    public ClientSettings WithRecent(Endpoint endpoint) => this with
    {
        RecentConnections = Endpoint.UpdatedRecents(Recents, endpoint, RecentsCap).Select(r => r.ToString()).ToList(),
    };

    public ClientSettings WithMachine(string machineDirpath) => this with { RecentMachines = UpdatedRecents(RecentMachines, machineDirpath) };
    public ClientSettings WithMixer(string control, MixerSetting setting) => this with { Mixer = With(Mixer, control, setting) };
    public ClientSettings WithDialogDirpath(string dialog, string dirpath) => this with { DialogDirpaths = With(DialogDirpaths, dialog, dirpath) };

    /// <summary>A list of recent files with this one at its head, once.</summary>
    public static IReadOnlyList<string> UpdatedRecents(IReadOnlyList<string> recents, string filepath) =>
        recents.Where(r => !r.Equals(filepath, StringComparison.OrdinalIgnoreCase)).Prepend(filepath).Take(RecentFilesCap).ToList();

    private static Dictionary<string, T> With<T>(IReadOnlyDictionary<string, T> all, string key, T value) => new(all) { [key] = value };

    /// <summary>The settings in the file; the defaults, with the reason logged, when there are none to read.</summary>
    public static ClientSettings Load(string filepath, Action<string> log)
    {
        try
        {
            return File.Exists(filepath)
                ? JsonSerializer.Deserialize<ClientSettings>(File.ReadAllText(filepath), Format) ?? new ClientSettings()
                : new ClientSettings();
        }
        catch (Exception e) when (e is JsonException or IOException or UnauthorizedAccessException)
        {
            log($"settings not read from {filepath}: {e.Message}");
            return new ClientSettings();
        }
    }

    /// <summary>Written beside the file and moved over it, so a crash leaves the old one whole.</summary>
    public void Save(string filepath)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(filepath)!);
        var newFilepath = filepath + ".new";
        File.WriteAllText(newFilepath, JsonSerializer.Serialize(this, Format));
        File.Move(newFilepath, filepath, overwrite: true);
    }
}
