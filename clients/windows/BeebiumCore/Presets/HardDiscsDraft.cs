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

/// <summary>What the schema says a hard disc is: the extension for the disc, the adapter it needs, and how it is addressed.</summary>
/// <param name="Unit">The number that with the ID makes a disc's address, where there is one.</param>
public sealed record HardDiscKind(string Disc, string Adapter, string Point, SchemaParameter Id, SchemaParameter? Unit,
    string ImageKey, string? AdapterKey, int? MostPerAdapter);

/// <param name="Index">Its place in the draft's extensions.</param>
/// <param name="Adapter">The adapter it names; empty for the last there is.</param>
public sealed record HardDisc(int Index, int Id, int Unit, string Image, string Adapter);

/// <summary>
/// The draft's hard discs as one list (client specification 5.2). The adapter
/// comes with the first disc and goes with the last, and the user never
/// deals with it.
/// </summary>
public sealed class HardDiscsDraft
{
    private readonly MachineDraft _draft;
    private readonly ExtensionsDraft _extensions;

    private HardDiscsDraft(MachineDraft draft, PresetSchema schema, HardDiscKind kind) =>
        (_draft, _extensions, Kind) = (draft, new(draft, schema), kind);

    public HardDiscKind Kind { get; }

    public IReadOnlyList<HardDisc> All => (_draft.Get(ExtensionsDraft.Pointer) as JsonArray ?? [])
        .Select((entry, index) => (Entry: entry!, Index: index)).Where(e => ExtensionsDraft.NameOf(e.Entry) == Kind.Disc)
        .Select(e => new HardDisc(e.Index, Number(e.Entry, Kind.Id), Number(e.Entry, Kind.Unit), ExtensionsDraft.Config(e.Entry, Kind.ImageKey),
            Kind.AdapterKey is { } key ? ExtensionsDraft.Config(e.Entry, key) : "")).ToList();

    /// <summary>Whether the adapter a new disc would go on has room.</summary>
    public bool CanAdd => Kind.MostPerAdapter is not { } most || Adapters.Count == 0 || All.Count(d => AdapterOf(d) == Adapters[^1]) < most;

    private List<string> Adapters => _extensions.Instances.Where(i => i.Name == Kind.Adapter).Select(i => i.Id).ToList();

    /// <summary>Null when the model can have no hard disc.</summary>
    public static HardDiscsDraft? For(MachineDraft draft, PresetSchema schema)
    {
        var own = schema.Points.Where(p => p.ProvidedBy is null).Select(p => p.Id).ToHashSet();
        foreach (var point in schema.Points)
        {
            var adapter = point.ProvidedBy?.FirstOrDefault(name => schema.Extension(name)?.AttachesTo.Any(own.Contains) == true);
            if (adapter is null)
            {
                continue;
            }
            foreach (var disc in point.Extensions.Select(schema.Extension).OfType<SchemaExtension>())
            {
                var image = disc.Parameters.FirstOrDefault(p => p.Media == "hard-disc");
                var id = disc.Parameters.FirstOrDefault(p => p is { Unique: true, Type: "integer" });
                if (image is not null && id is not null)
                {
                    return new(draft, schema, new(disc.Name, adapter, point.Id, id,
                        disc.Parameters.FirstOrDefault(p => p.Type == "integer" && id.UniqueWith.Contains(p.Key)), image.Key,
                        disc.Parameters.FirstOrDefault(p => p.ProviderOf == point.Id)?.Key, point.MaxOccupancy));
                }
            }
        }
        return null;
    }

    /// <summary>Whether another disc has its address: shown at once, before the server has said so.</summary>
    public bool IsDuplicate(HardDisc disc) =>
        All.Any(d => d.Index != disc.Index && d.Id == disc.Id && d.Unit == disc.Unit && AdapterOf(d) == AdapterOf(disc));

    /// <summary>Adds a disc at the first free unit of the first ID with one, and its adapter if there is none.</summary>
    public void Add()
    {
        var entries = _draft.ArrayAt(ExtensionsDraft.Pointer);
        var adapters = Adapters;
        var taken = All.Where(d => adapters.Count > 0 && AdapterOf(d) == adapters[^1]).Select(d => (d.Id, d.Unit)).ToHashSet();
        var free = Range(Kind.Id).SelectMany(id => Range(Kind.Unit).Select(unit => (Id: id, Unit: unit))).First(a => !taken.Contains(a));
        if (adapters.Count == 0)
        {
            entries.Add((JsonNode)new JsonObject { ["name"] = Kind.Adapter });
        }
        var config = new JsonObject { [Kind.Id.Key] = free.Id };
        if (Kind.Unit is not null)
        {
            config[Kind.Unit.Key] = free.Unit;
        }
        entries.Add((JsonNode)new JsonObject { ["name"] = Kind.Disc, ["config"] = config });
        _draft.Set(ExtensionsDraft.Pointer, entries);
    }

    public void Remove(HardDisc disc)
    {
        var entries = _draft.ArrayAt(ExtensionsDraft.Pointer);
        var adapters = _extensions.Instances.Where(i => i.Name == Kind.Adapter).ToList();
        var isLast = All.Count == 1 && adapters.Count == 1;
        foreach (var index in new[] { disc.Index, isLast ? adapters[0].Index : -1 }.Where(i => i >= 0).OrderDescending())
        {
            entries.RemoveAt(index);
        }
        _draft.Set(ExtensionsDraft.Pointer, entries);
    }

    public void SetId(HardDisc disc, int id) => SetConfig(disc, Kind.Id.Key, id);

    public void SetUnit(HardDisc disc, int unit) => SetConfig(disc, Kind.Unit!.Key, unit);

    public void SetImage(HardDisc disc, string image) => SetConfig(disc, Kind.ImageKey, image.Length > 0 ? image : null);

    private static IEnumerable<int> Range(SchemaParameter? parameter) =>
        parameter is null ? [0] : Enumerable.Range((int)(parameter.Min ?? 0), (int)((parameter.Max ?? 7) - (parameter.Min ?? 0)) + 1);

    private static int Number(JsonNode entry, SchemaParameter? parameter) => parameter is null ? 0
        : int.TryParse(ExtensionsDraft.Config(entry, parameter.Key), out var number) ? number : (int)(parameter.Min ?? 0);

    private string AdapterOf(HardDisc disc) => disc.Adapter.Length > 0 ? disc.Adapter : Adapters.LastOrDefault() ?? "";

    private void SetConfig(HardDisc disc, string key, JsonNode? value) =>
        _draft.Set($"{ExtensionsDraft.Pointer}/{disc.Index}/config/{MachineDraft.Escape(key)}", value);
}
