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
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using Beebium.Client.Servers;

namespace Beebium.Client.Presets;

public sealed record SchemaChoice
{
    public string Value { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
}

/// <summary>One of the parts of a structured list's item.</summary>
public sealed record SchemaField
{
    public string Key { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
    public string Type { get; init; } = "";
    public string Default { get; init; } = "";
    public long? Min { get; init; }
    public long? Max { get; init; }
    public IReadOnlyList<SchemaChoice> Choices { get; init; } = [];
}

/// <summary>A parameter of an extension, as its manifest declares it.</summary>
public sealed record SchemaParameter
{
    public string Key { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
    /// <summary>"string", "integer", "boolean", "filepath" or "dirpath".</summary>
    public string Type { get; init; } = "";
    public bool IsList { get; init; }
    public string EffectiveDefault { get; init; } = "";
    public long? Min { get; init; }
    public long? Max { get; init; }
    public IReadOnlyList<SchemaChoice> Choices { get; init; } = [];
    public string ChoicesFrom { get; init; } = "";
    /// <summary>The parameters it cannot be given beside.</summary>
    public IReadOnlyList<string> Excludes { get; init; } = [];
    /// <summary>The kind of image the server ships that it may name.</summary>
    public string Bundled { get; init; } = "";
    public string Media { get; init; } = "";
    /// <summary>"write" for a file the server makes.</summary>
    public string? Access { get; init; }
    public bool Unique { get; init; }
    public IReadOnlyList<string> UniqueWith { get; init; } = [];
    /// <summary>The point whose provider it names.</summary>
    public string ProviderOf { get; init; } = "";
    public string ItemFormat { get; init; } = "";
    public IReadOnlyList<SchemaField> Fields { get; init; } = [];
}

/// <summary>Parameters of which one at most is given.</summary>
public sealed record SchemaParameterGroup
{
    public string Key { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
    public IReadOnlyList<string> Parameters { get; init; } = [];
    /// <summary>What giving none of them means.</summary>
    public SchemaChoice? None { get; init; }
}

/// <summary>The sideways banks a cartridge brings (client specification 5.9).</summary>
public sealed record SchemaSidewaysProvision
{
    public int Banks { get; init; }
    public IReadOnlyList<string> BankCapabilities { get; init; } = [];
}

public sealed record SchemaExtension
{
    public string Name { get; init; } = "";
    public string DisplayName { get; init; } = "";
    public string Description { get; init; } = "";
    public string Kind { get; init; } = "";
    public IReadOnlyList<string> AttachesTo { get; init; } = [];
    /// <summary>The points of which it attaches to one only: the one its config's "at" names, or the first.</summary>
    public IReadOnlyList<string> AttachesToOneOf { get; init; } = [];
    public IReadOnlyList<string> Provides { get; init; } = [];
    public SchemaSidewaysProvision? ProvidesSideways { get; init; }
    public IReadOnlyList<SchemaParameter> Parameters { get; init; } = [];
    public IReadOnlyList<SchemaParameterGroup> Groups { get; init; } = [];
}

public sealed record SchemaAttachmentPoint
{
    public string Id { get; init; } = "";
    public string DisplayName { get; init; } = "";
    public string Description { get; init; } = "";
    /// <summary>Null for no limit.</summary>
    public int? MaxOccupancy { get; init; }
    /// <summary>The extensions that bring the point; null for one of the machine's own.</summary>
    public IReadOnlyList<string>? ProvidedBy { get; init; }
    public IReadOnlyList<string> Extensions { get; init; } = [];
}

/// <summary>A sideways socket and the slots that answer to it.</summary>
public sealed record SchemaSocket
{
    public string Label { get; init; } = "";
    public IReadOnlyList<int> Slots { get; init; } = [];
    public IReadOnlyList<string> Capabilities { get; init; } = [];
    public string? ProvidedByPoint { get; init; }
}

public sealed record SchemaFdc
{
    public string Id { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
}

public sealed record SchemaDrive
{
    public int Drive { get; init; }
    public string Label { get; init; } = "";
    public IReadOnlyList<string> ImageTypes { get; init; } = [];
}

/// <summary>An image the server ships, for any extension or for one.</summary>
public sealed record SchemaImage
{
    public string Image { get; init; } = "";
    public string DisplayName { get; init; } = "";
    public string? Extension { get; init; }
}

/// <summary>What a preset for one model may hold, as describe-preset-schema says (docs/preset-schema.md).</summary>
public sealed class PresetSchema
{
    private static readonly JsonSerializerOptions Format = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        NumberHandling = JsonNumberHandling.Strict,
    };

    private readonly Dictionary<string, JsonObject> _sections;

    private PresetSchema(JsonObject json)
    {
        ModelId = json["model"]?["id"]?.GetValue<string>() ?? "";
        ModelName = json["model"]?["name"]?.GetValue<string>() ?? "";
        _sections = json["sections"]!.AsArray().OfType<JsonObject>().ToDictionary(s => s["type"]!.GetValue<string>());
        Sockets = Read<List<SchemaSocket>>("sideways_bank", "sockets") ?? [];
        Points = Read<List<SchemaAttachmentPoint>>("extensions", "attachment_points") ?? [];
        Catalogue = Read<List<SchemaExtension>>("extensions", "catalogue") ?? [];
        Drives = Read<List<SchemaDrive>>("storage", "floppy_drives") ?? [];
        DiscControllers = Section("storage")?["fdc_socket"]?["options"].Deserialize<List<SchemaFdc>>(Format) ?? [];
        TapeTypes = Section("storage")?["cassette"]?["image_types"].Deserialize<List<string>>(Format) ?? [];
        Transports = Read<List<string>>("econet", "transports") ?? [];
    }

    public string ModelId { get; }
    public string ModelName { get; }
    public IReadOnlyList<SchemaSocket> Sockets { get; }
    public IReadOnlyList<SchemaAttachmentPoint> Points { get; }
    /// <summary>Every extension and Econet transport the model can have.</summary>
    public IReadOnlyList<SchemaExtension> Catalogue { get; }
    public IReadOnlyList<SchemaDrive> Drives { get; }
    /// <summary>Empty when the controller is part of the machine.</summary>
    public IReadOnlyList<SchemaFdc> DiscControllers { get; }
    /// <summary>Empty for a machine with no cassette interface.</summary>
    public IReadOnlyList<string> TapeTypes { get; }
    public IReadOnlyList<string> Transports { get; }

    /// <summary>Null when the text is not a schema.</summary>
    public static PresetSchema? Parse(string json)
    {
        try
        {
            return ServerJson.Read<JsonObject>(json) is { } schema && schema["sections"] is JsonArray ? new(schema) : null;
        }
        catch (Exception e) when (e is JsonException or InvalidOperationException or NullReferenceException or ArgumentException)
        {
            return null;
        }
    }

    public JsonObject? Section(string type) => _sections.GetValueOrDefault(type);

    public SchemaExtension? Extension(string name) => Catalogue.FirstOrDefault(e => e.Name == name);

    /// <summary>The images of a kind that an extension may name.</summary>
    public IReadOnlyList<SchemaImage> BundledImages(string kind, string extension) =>
        (Section("extensions")?["bundled_images"]?[kind].Deserialize<List<SchemaImage>>(Format) ?? [])
        .Where(i => string.IsNullOrEmpty(i.Extension) || i.Extension == extension).ToList();

    private T? Read<T>(string section, string key) where T : class => Section(section)?[key].Deserialize<T>(Format);
}
