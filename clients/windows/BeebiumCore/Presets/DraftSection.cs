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
using Beebium.Client.Servers;

namespace Beebium.Client.Presets;

public enum SectionKind { Storage, Memory, Peripherals, Keyboard, Configuration, Processor, Network }

/// <summary>
/// A part of the configurator, and what of the draft is edited there. In the
/// order of the machine window's sidebar, so that the two agree (client
/// specification 13.1).
/// </summary>
public sealed class DraftSection
{
    /// <summary>The points of the processor's own section, in the order shown.</summary>
    public static readonly IReadOnlyList<string> ProcessorPoints = ["tube", "internal-tube"];

    private readonly IReadOnlyList<string> _pointers;
    private readonly HashSet<string> _processors, _hardDiscs;

    private DraftSection(SectionKind kind, PresetSchema schema, HardDiscKind? hardDisc)
    {
        Kind = kind;
        Title = kind == SectionKind.Configuration && NvramSection.From(schema) is { Label.Length: > 0 } nvram ? nvram.Label : kind.ToString();
        _pointers = kind switch
        {
            SectionKind.Storage => ["/storage"],
            SectionKind.Memory => ["/sideways_bank", "/mos_image_uri"],
            SectionKind.Keyboard => ["/startup"],
            SectionKind.Configuration => [NvramDraft.Pointer],
            SectionKind.Processor => ["/speed"],
            SectionKind.Network => ["/econet"],
            _ => [],
        };
        _processors = schema.Points.Where(p => ProcessorPoints.Contains(p.Id)).SelectMany(p => p.Extensions).ToHashSet();
        _hardDiscs = hardDisc is null ? [] : [hardDisc.Disc];
    }

    public SectionKind Kind { get; }
    public string Title { get; }

    public static IReadOnlyList<DraftSection> For(PresetSchema schema)
    {
        var hardDisc = HardDiscsDraft.For(new MachineDraft([]), schema)?.Kind;
        return Enum.GetValues<SectionKind>().Where(kind => kind switch
        {
            SectionKind.Storage => schema.Section("storage") is not null,
            SectionKind.Memory => schema.Section("sideways_bank") is not null,
            SectionKind.Peripherals => schema.Points.Any(p => p.ProvidedBy is null && !ProcessorPoints.Contains(p.Id)),
            SectionKind.Keyboard => LinksLayout.From(schema) is not null,
            SectionKind.Configuration => NvramSection.From(schema) is not null,
            SectionKind.Network => schema.Section("econet") is not null,
            _ => true,
        }).Select(kind => new DraftSection(kind, schema, hardDisc)).ToList();
    }

    public bool IsChanged(MachineDraft draft) =>
        _pointers.Any(draft.IsChanged) || (HasExtensions && draft.IsChangedWhere(ExtensionsDraft.Pointer, IsOurs));

    public bool Holds(PresetDiagnostic diagnostic, MachineDraft draft)
    {
        if (_pointers.Any(diagnostic.IsAt))
        {
            return true;
        }
        if (!HasExtensions || !diagnostic.IsAt(ExtensionsDraft.Pointer))
        {
            return false;
        }
        var index = diagnostic.Path[ExtensionsDraft.Pointer.Length..].TrimStart('/').Split('/')[0];
        return draft.Get($"{ExtensionsDraft.Pointer}/{index}") is JsonObject entry && index.Length > 0 ? IsOurs(entry) : Kind == SectionKind.Peripherals;
    }

    private bool HasExtensions => Kind is SectionKind.Storage or SectionKind.Processor or SectionKind.Peripherals;

    // A hard disc is shown among the peripherals too, but belongs where it is edited first.
    private bool IsOurs(JsonNode entry)
    {
        var name = ExtensionsDraft.NameOf(entry);
        return Kind switch
        {
            SectionKind.Processor => _processors.Contains(name),
            SectionKind.Storage => _hardDiscs.Contains(name),
            _ => !_processors.Contains(name) && !_hardDiscs.Contains(name),
        };
    }
}
