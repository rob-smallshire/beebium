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

namespace Beebium.Client.Peripherals;

/// <summary>An extension, with those attached to what it provides.</summary>
/// <param name="AlsoAt">The other places it is attached to, by name.</param>
public sealed record PeripheralNode(string Id, string Name, string Description, bool HasPanel, IReadOnlyList<string> AlsoAt, IReadOnlyList<PeripheralNode> Children);

/// <summary>One of the machine's connectors and what is attached to it; no point for what is attached to nothing known.</summary>
public sealed record PeripheralGroup(string? Point, string Name, IReadOnlyList<PeripheralNode> Nodes);

/// <summary>The machine's peripherals as the server attached them (client specification 12.3).</summary>
public static class PeripheralTree
{
    public static IReadOnlyList<PeripheralGroup> From(ListExtensionsResponse listing)
    {
        var names = listing.AttachmentPoints.ToDictionary(p => p.Id, p => p.DisplayName.Length > 0 ? p.DisplayName : p.Id);
        var ids = listing.Extensions.Select(e => e.Id).ToHashSet();
        var placed = new HashSet<string>();

        string NameOf(string point) => names.GetValueOrDefault(point, point);
        PeripheralNode Node(ExtensionInfo info)
        {
            placed.Add(info.Id);
            return new(info.Id, info.Label.Length > 0 ? info.Label : info.DisplayName.Length > 0 ? info.DisplayName : info.Id, info.Description, info.HasUi,
                info.Attachments.Skip(1).Select(a => NameOf(a.Point)).ToList(),
                listing.Extensions.Where(e => e.Attachments is [{ } first, ..] && first.ProviderId == info.Id && info.Id.Length > 0 && !placed.Contains(e.Id)).ToList()
                    .Select(Node).ToList());
        }

        var onMachine = listing.Extensions.Where(e => e.Attachments is [{ ProviderId.Length: 0 }, ..]).ToLookup(e => e.Attachments[0].Point);
        // The server's order; then any point it did not describe.
        var points = listing.AttachmentPoints.Select(p => p.Id).Concat(onMachine.Select(g => g.Key)).Distinct();
        var groups = points.Where(onMachine.Contains).Select(p => new PeripheralGroup(p, NameOf(p), onMachine[p].Select(Node).ToList())).ToList();
        // Every one listed is shown: first those whose provider is not there, then any left, attached to one another in a ring.
        var loose = listing.Extensions.Where(e => e.Attachments is not [{ } first, ..] || (first.ProviderId.Length > 0 && !ids.Contains(first.ProviderId))).Select(Node).ToList();
        foreach (var info in listing.Extensions)
        {
            if (!placed.Contains(info.Id))
            {
                loose.Add(Node(info));
            }
        }
        if (loose.Count > 0)
        {
            groups.Add(new(null, "Unattached", loose));
        }
        return groups;
    }
}
