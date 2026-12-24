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

using Beebium.Client.Storage;

namespace Beebium.Client.Memory;

/// <summary>A sideways socket, or the OS ROM, as its row shows it (client specification 11).</summary>
public sealed record SocketRow
{
    /// <summary>The highest slot the socket answers, which is tried first; null for the OS ROM.</summary>
    public uint? Priority { get; private init; }
    public string Name { get; private init; } = "";
    public SidewaysSlotType Type { get; private init; }
    /// <summary>The image's path on the server, or empty.</summary>
    public string ImageFilepath { get; private init; } = "";
    /// <summary>What the row says when pointed at, the image's path apart.</summary>
    public string Details { get; private init; } = "";
    /// <summary>The switch that write-protects the socket, perhaps with others.</summary>
    public SidewaysProtectionGroup? WriteProtect { get; private init; }
    public SidewaysProtectionGroup? Hide { get; private init; }

    public string Status => Type switch { SidewaysSlotType.Rom => "ROM", SidewaysSlotType.Ram => "RAM", _ => "-" };

    /// <summary>Only RAM that a switch protects has a padlock.</summary>
    public bool HasPadlock => Type == SidewaysSlotType.Ram && WriteProtect is not null;
    public bool HasActions => WriteProtect is not null || Hide is not null || ImageFilepath.Length > 0;

    public static SocketRow For(SocketStatus socket, IReadOnlyCollection<SidewaysProtectionGroup> groups)
    {
        var slots = socket.AliasedSlots.Count > 0 ? socket.AliasedSlots.Order().ToList() : [socket.SocketIndex];
        var covering = groups.Where(g => g.Slots.Any(slots.Contains)).ToList();
        var header = socket.RomHeader is { Recognised: true } recognised ? recognised : null;
        var lines = new[]
        {
            socket.SocketLabel,
            $"{(slots.Count == 1 ? "Slot" : "Slots")} {string.Join(", ", slots)} (priority {slots[^1]})",
            string.Join(" / ", header?.Kinds.Select(KindName) ?? []),
        };
        return new()
        {
            Priority = slots[^1],
            Name = header is not null ? $"{header.Title} {header.Version}".Trim() : socket.Populated ? ServerPath.FilenameOf(socket.ImageName) : "",
            Type = socket.Type,
            ImageFilepath = socket.ImageName,
            Details = string.Join('\n', lines.Where(l => l.Length > 0)),
            WriteProtect = covering.FirstOrDefault(g => g.SupportsWriteProtect),
            Hide = covering.FirstOrDefault(g => g.SupportsHide),
        };
    }

    public static SocketRow For(GetOsRomResponse rom) => new() { Name = rom.Title, Type = SidewaysSlotType.Rom, ImageFilepath = rom.ImageUri };

    private static string KindName(string kind) => kind == "romfs" ? "ROMFS" : kind.Length > 0 ? char.ToUpperInvariant(kind[0]) + kind[1..] : "";
}
