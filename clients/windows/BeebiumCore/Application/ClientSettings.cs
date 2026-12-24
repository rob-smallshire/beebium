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
using Beebium.Client.Connection;
using Beebium.Client.Keyboard;

namespace Beebium.Client.Application;

/// <summary>What the client remembers between launches, in settings.json.</summary>
public sealed record ClientSettings
{
    private const int RecentsCap = 8;
    private static readonly JsonSerializerOptions Format = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
    };

    /// <summary>The places connected to, the latest first, as they are typed.</summary>
    public IReadOnlyList<string> RecentConnections { get; init; } = [];

    /// <summary>The keyboard mapping in use, by its id.</summary>
    public string KeyboardMappingId { get; init; } = BuiltInMappings.Logical.Id;

    [JsonIgnore]
    public IReadOnlyList<Endpoint> Recents => RecentConnections.Select(Endpoint.Parse).OfType<Endpoint>().ToList();

    public ClientSettings WithRecent(Endpoint endpoint) => this with
    {
        RecentConnections = Endpoint.UpdatedRecents(Recents, endpoint, RecentsCap).Select(r => r.ToString()).ToList(),
    };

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
