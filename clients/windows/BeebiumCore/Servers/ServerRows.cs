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
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace Beebium.Client.Servers;

/// <summary>Reads the JSON the server's commands print. Text that is not theirs is no rows, never an exception.</summary>
internal static class ServerJson
{
    private static readonly JsonSerializerOptions Format = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower };

    public static T? Read<T>(string text) where T : class
    {
        try
        {
            return JsonSerializer.Deserialize<T>(text, Format);
        }
        catch (JsonException)
        {
            return null;
        }
    }

    public static List<T> ReadLines<T>(string text) where T : class =>
        text.Split('\n').Where(line => !string.IsNullOrWhiteSpace(line)).Select(Read<T>).OfType<T>().ToList();
}

/// <summary>A preset in the server's catalogue (client specification 5.1).</summary>
public sealed record PresetListing
{
    [JsonRequired] public string Id { get; init; } = "";
    [JsonRequired] public string Name { get; init; } = "";
    /// <summary>The model's id, which names its executable.</summary>
    [JsonRequired] public string Model { get; init; } = "";
    public string Description { get; init; } = "";
    public string Source { get; init; } = "";
    public string Filepath { get; init; } = "";
    [JsonPropertyName("thumbnail")] public bool HasThumbnail { get; init; }
    /// <summary>Whether it is a base machine: the plainest of its model.</summary>
    [JsonPropertyName("base")] public bool IsBase { get; init; }
    public IReadOnlyList<string> Keywords { get; init; } = [];
    public IReadOnlyDictionary<string, JsonElement> Facets { get; init; } = new Dictionary<string, JsonElement>();

    public bool IsBuiltIn => Source == "system";

    /// <summary>Every value of every facet: one each for some, any number for others.</summary>
    [JsonIgnore]
    public IEnumerable<string> FacetValues => Facets.Values
        .SelectMany(v => v.ValueKind == JsonValueKind.Array ? v.EnumerateArray().ToArray() : [v])
        .Where(v => v.ValueKind == JsonValueKind.String).Select(v => v.GetString()!);

    public static IReadOnlyList<PresetListing> Parse(string jsonLines) => ServerJson.ReadLines<PresetListing>(jsonLines);

    /// <summary>Whether each word of the search is somewhere in what the server says of the preset.</summary>
    public bool Matches(string query)
    {
        string[] fields = [Name, Description, .. FacetValues, .. Keywords];
        return query.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries)
            .All(word => fields.Any(field => field.Contains(word, StringComparison.OrdinalIgnoreCase)));
    }

    /// <summary>The built-in base machines, the other built-ins, then the user's, each by name as a person reads it, so that 64K comes before 128K.</summary>
    public static IReadOnlyList<PresetListing> InCatalogueOrder(IEnumerable<PresetListing> presets) =>
        presets.OrderBy(p => !p.IsBuiltIn).ThenBy(p => p.IsBuiltIn && !p.IsBase)
            .ThenBy(p => p.Name, StringComparer.Create(CultureInfo.InvariantCulture, CompareOptions.IgnoreCase | CompareOptions.NumericOrdering))
            .ThenBy(p => p.Id, StringComparer.Ordinal).ToList();
}

/// <summary>The presets under one heading, in the parts that a separator stands between.</summary>
public sealed record PresetGroup(string Title, IReadOnlyList<IReadOnlyList<PresetListing>> Parts)
{
    /// <param name="presets">In catalogue order. A group or a part with none of them is left out.</param>
    public static IReadOnlyList<PresetGroup> Of(IReadOnlyList<PresetListing> presets)
    {
        IReadOnlyList<PresetListing> Part(Func<PresetListing, bool> isIn) => presets.Where(isIn).ToList();
        return new PresetGroup[]
        {
            new("Built In", [Part(p => p.IsBuiltIn && p.IsBase), Part(p => p.IsBuiltIn && !p.IsBase)]),
            new("Your Presets", [Part(p => !p.IsBuiltIn)]),
        }.Select(g => g with { Parts = g.Parts.Where(p => p.Count > 0).ToList() }).Where(g => g.Parts.Count > 0).ToList();
    }
}

/// <summary>A saved machine, as describe-machine tells of it (client specification 5.3).</summary>
public sealed record SavedMachine
{
    [JsonRequired] public string MachineDirpath { get; init; } = "";
    [JsonRequired] public string Uuid { get; init; } = "";
    [JsonRequired] public string Model { get; init; } = "";
    public string Name { get; init; } = "";
    public string Description { get; init; } = "";
    public string ModelName { get; init; } = "";
    public DateTimeOffset? LastUsed { get; init; }
    public string ThumbnailFilepath { get; init; } = "";
    /// <summary>Whatever else the row holds: the lock's holder is there, and null, when it cannot be named.</summary>
    [JsonExtensionData] public Dictionary<string, JsonElement>? Rest { get; init; }

    public bool IsRunning => Rest?.ContainsKey("locked_by_pid") == true;

    public static SavedMachine? Parse(string json) => ServerJson.ReadLines<SavedMachine>(json).FirstOrDefault();
}

/// <summary>A ROM of the library, with the server's verdict on it for the machine being made (client specification 5.10).</summary>
public sealed record LibraryRom
{
    [JsonRequired] public string Id { get; init; } = "";
    [JsonRequired] public string Kind { get; init; } = "";
    public string Title { get; init; } = "";
    public string Description { get; init; } = "";
    public string Socket { get; init; } = "";
    public int Parts { get; init; }
    public bool Usable { get; init; }
    public string Reason { get; init; } = "";
    /// <summary>Unusable only for want of hardware the machine could still be given.</summary>
    public bool CouldFit { get; init; }
    public string Origin { get; init; } = "";

    /// <summary>The sockets it fills. The server counts the parts of a set only.</summary>
    public int PartCount => Math.Max(1, Parts);
    public bool IsFromPreset => Origin == "preset";

    public static IReadOnlyList<LibraryRom> Parse(string jsonLines) =>
        ServerJson.ReadLines<LibraryRom>(jsonLines).Where(r => r.Kind == "rom").ToList();

    /// <summary>Those to offer for a kind of socket: the preset's own first, each group by title.</summary>
    public static IReadOnlyList<LibraryRom> Offered(IEnumerable<LibraryRom> roms, string socket) =>
        roms.Where(r => r.Socket == socket && r.Usable).OrderBy(r => !r.IsFromPreset).ThenBy(r => r.Title, StringComparer.OrdinalIgnoreCase).ToList();

    public static IReadOnlyList<LibraryRom> Withheld(IEnumerable<LibraryRom> roms, string socket) =>
        roms.Where(r => r.Socket == socket && !r.Usable && r.CouldFit).OrderBy(r => r.Title, StringComparer.OrdinalIgnoreCase).ToList();

    public static string WithheldLine(int count) => $"{count} more {(count == 1 ? "needs" : "need")} hardware not yet fitted...";
}

public sealed record BlankHardDisc
{
    [JsonRequired] public string Label { get; init; } = "";

    public static IReadOnlyList<BlankHardDisc> Parse(string jsonLines) => ServerJson.ReadLines<BlankHardDisc>(jsonLines);
}

/// <summary>A serial port of this computer.</summary>
public sealed record SerialPort
{
    [JsonRequired] public string Path { get; init; } = "";

    public static IReadOnlyList<string> Parse(string jsonLines) => ServerJson.ReadLines<SerialPort>(jsonLines).Select(p => p.Path).ToList();
}

/// <summary>What the server makes of a ROM image.</summary>
public sealed record RomDescription
{
    [JsonRequired] public bool Recognised { get; init; }
    public string Title { get; init; } = "";
    public string Version { get; init; } = "";

    /// <summary>Empty when the server does not know the ROM: its file name then stands alone.</summary>
    public string DisplayTitle => Recognised ? $"{Title} {Version}".Trim() : "";

    public static RomDescription? Parse(string json) => ServerJson.Read<RomDescription>(json);
}

/// <summary>A problem the server finds in a preset.</summary>
public sealed record PresetDiagnostic
{
    [JsonRequired] public string Severity { get; init; } = "";
    /// <summary>A JSON pointer to the key at fault; empty for the whole preset.</summary>
    public string Path { get; init; } = "";
    /// <summary>Where that is, in the server's words for it.</summary>
    public string Location { get; init; } = "";
    public string Message { get; init; } = "";

    public bool IsError => Severity == "error";

    /// <summary>Whether it is about what the pointer names, or something within it.</summary>
    public bool IsAt(string pointer) => Path == pointer || Path.StartsWith(pointer + "/", StringComparison.Ordinal);
}

/// <summary>A preset as resolve-preset completes it, and what is wrong with it (client specification 5.2).</summary>
public sealed record PresetResolution
{
    /// <summary>Null when the preset could not be read at all.</summary>
    [JsonRequired] public JsonObject? Preset { get; init; }
    public IReadOnlyList<PresetDiagnostic> Diagnostics { get; init; } = [];

    /// <summary>Whether a machine cannot be made from it.</summary>
    public bool IsBlocked => Preset is null || Diagnostics.Any(d => d.IsError);

    public static PresetResolution? Parse(string json) => ServerJson.Read<PresetResolution>(json);
}
