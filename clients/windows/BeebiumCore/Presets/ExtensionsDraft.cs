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

using System.Text.Json.Nodes;

namespace Beebium.Client.Presets;

/// <summary>An extension in a draft.</summary>
/// <param name="Index">Its place in the draft's list.</param>
/// <param name="Id">The id it was given, or the one the server will give it.</param>
public sealed record ExtensionInstance(int Index, string Name, string Id);

/// <summary>
/// The draft's extensions by the points they attach to: the machine's own
/// connectors, and those that some extensions provide.
/// </summary>
public sealed class ExtensionsDraft(MachineDraft draft, PresetSchema schema)
{
    public const string Pointer = "/extensions";

    public IReadOnlyList<ExtensionInstance> Instances
    {
        get
        {
            var entries = Entries;
            // The ids given come first: none that is assigned may take one.
            var taken = entries.Select(GivenId).Where(id => id.Length > 0).ToHashSet();
            return entries.Select((entry, index) =>
            {
                var (name, id) = (NameOf(entry), GivenId(entry));
                if (id.Length == 0)
                {
                    id = taken.Contains(name) ? Numbered(name, taken) : name;
                    taken.Add(id);
                }
                return new ExtensionInstance(index, name, id);
            }).ToList();
        }
    }

    /// <summary>The machine's own points that take extensions.</summary>
    public IReadOnlyList<SchemaAttachmentPoint> ModelPoints =>
        schema.Points.Where(p => p.ProvidedBy is null && p.Extensions.Count > 0).ToList();

    /// <summary>Those with nowhere to attach: unknown to the server, or their provider is missing.</summary>
    public IReadOnlyList<ExtensionInstance> Unattached
    {
        get
        {
            var placed = new HashSet<int>();
            void Place(IEnumerable<ExtensionInstance> instances)
            {
                foreach (var instance in instances.Where(i => placed.Add(i.Index)))
                {
                    foreach (var point in ProvidedPoints(instance))
                    {
                        Place(Attached(point, instance));
                    }
                }
            }
            foreach (var point in ModelPoints)
            {
                Place(Attached(point));
            }
            return Instances.Where(i => !placed.Contains(i.Index)).ToList();
        }
    }

    private List<JsonNode> Entries => (draft.Get(Pointer) as JsonArray)?.OfType<JsonNode>().ToList() ?? [];

    public string DisplayName(string name) => schema.Extension(name) is { DisplayName.Length: > 0 } known ? known.DisplayName : name;

    public IReadOnlyList<SchemaAttachmentPoint> ProvidedPoints(ExtensionInstance provider) =>
        schema.Extension(provider.Name) is { } extension ? schema.Points.Where(p => extension.Provides.Contains(p.Id)).ToList() : [];

    /// <summary>What is attached to a point: the machine's own, or the one a provider brings.</summary>
    public IReadOnlyList<ExtensionInstance> Attached(SchemaAttachmentPoint point, ExtensionInstance? provider = null)
    {
        var entries = Entries;
        var last = ProvidersOf(point).LastOrDefault();
        return Instances.Where(instance =>
        {
            if (schema.Extension(instance.Name) is not { } extension || !AttachesAt(extension, At(entries[instance.Index]), point.Id))
            {
                return false;
            }
            if (provider is null)
            {
                return true;
            }
            // Its provider by id, or the last there is, as the server attaches it.
            var named = ProviderKey(extension, point) is { } key ? Config(entries[instance.Index], key) : "";
            return (named.Length > 0 ? named : last?.Id) == provider.Id;
        }).ToList();
    }

    /// <summary>What a point has room for, by name.</summary>
    public IReadOnlyList<SchemaExtension> Addable(SchemaAttachmentPoint point, ExtensionInstance? provider = null) =>
        point.MaxOccupancy is { } most && Attached(point, provider).Count >= most ? [] : Offered(point);

    /// <summary>What could be at the point instead of what is.</summary>
    public IReadOnlyList<SchemaExtension> Alternatives(SchemaAttachmentPoint point, ExtensionInstance instance) =>
        Offered(point).Where(e => e.Name != instance.Name).ToList();

    public void Add(string name, SchemaAttachmentPoint point, ExtensionInstance? provider = null)
    {
        var config = new JsonObject();
        var instances = Instances;
        if (instances.Any(i => i.Name == name))
        {
            config["id"] = Numbered(name, instances.Select(i => i.Id).ToHashSet());
        }
        var extension = schema.Extension(name);
        if (extension is not null && extension.AttachesToOneOf.Contains(point.Id) && extension.AttachesToOneOf[0] != point.Id)
        {
            config["at"] = point.Id;
        }
        if (provider is not null && extension is not null && ProvidersOf(point).Count > 1 && ProviderKey(extension, point) is { } key)
        {
            config[key] = provider.Id;
        }
        Append(draft.ArrayAt(Pointer), name, config);
    }

    public void Remove(ExtensionInstance instance)
    {
        var entries = draft.ArrayAt(Pointer);
        entries.RemoveAt(instance.Index);
        draft.Set(Pointer, entries);
    }

    /// <summary>Puts another in its place at the same point, with nothing configured.</summary>
    public void Change(ExtensionInstance instance, string name)
    {
        var entries = draft.ArrayAt(Pointer);
        var at = At(entries[instance.Index]!);
        entries.RemoveAt(instance.Index);
        Append(entries, name, at.Length > 0 && schema.Extension(name)?.AttachesToOneOf.Contains(at) == true ? new() { ["at"] = at } : []);
    }

    internal static string NameOf(JsonNode entry) => MachineDraft.TextOf((entry as JsonObject)?["name"]);

    internal static string Config(JsonNode? entry, string key) => MachineDraft.TextOf(((entry as JsonObject)?["config"] as JsonObject)?[key]);

    private static string GivenId(JsonNode entry) => Config(entry, "id");

    private static string At(JsonNode entry) => Config(entry, "at");

    private static string Numbered(string name, HashSet<string> taken) =>
        Enumerable.Range(1, taken.Count + 1).Select(n => $"{name}-{n}").First(id => !taken.Contains(id));

    private static bool AttachesAt(SchemaExtension extension, string at, string point) => extension.AttachesToOneOf.Contains(point)
        ? point == (at.Length > 0 ? at : extension.AttachesToOneOf[0])
        : extension.AttachesTo.Contains(point);

    private static string? ProviderKey(SchemaExtension extension, SchemaAttachmentPoint point) =>
        extension.Parameters.FirstOrDefault(p => p.ProviderOf == point.Id)?.Key;

    private List<SchemaExtension> Offered(SchemaAttachmentPoint point) =>
        point.Extensions.Select(schema.Extension).OfType<SchemaExtension>().OrderBy(e => e.DisplayName, StringComparer.OrdinalIgnoreCase).ToList();

    private List<ExtensionInstance> ProvidersOf(SchemaAttachmentPoint point) =>
        Instances.Where(i => schema.Extension(i.Name)?.Provides.Contains(point.Id) == true).ToList();

    private void Append(JsonArray entries, string name, JsonObject config)
    {
        var entry = new JsonObject { ["name"] = name };
        if (config.Count > 0)
        {
            entry["config"] = config;
        }
        entries.Add((JsonNode)entry);
        draft.Set(Pointer, entries);
    }
}
