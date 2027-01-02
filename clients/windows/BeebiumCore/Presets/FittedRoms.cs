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
using System.Text.RegularExpressions;
using Beebium.Client.Servers;

namespace Beebium.Client.Presets;

/// <summary>
/// The library's ROMs in the draft's sockets (client specification 5.10). A
/// set fills several, each part named by its own file, and goes as one.
/// </summary>
public sealed partial class FittedRoms(SidewaysDraft sideways, IReadOnlyList<LibraryRom> library)
{
    /// <summary>Which part of which set the socket holds, or null.</summary>
    public (LibraryRom Set, int Number)? PartAt(DraftSocket socket)
    {
        var content = sideways.Content(socket);
        if (content.Type != "rom" || PartFilename().Match(content.Image) is not { Success: true } match)
        {
            return null;
        }
        var number = int.Parse(match.Groups[2].Value, CultureInfo.InvariantCulture);
        return library.FirstOrDefault(r => r.Id == match.Groups[1].Value) is { } set && set.PartCount > 1 && number <= set.PartCount ? (set, number) : null;
    }

    /// <summary>The library's title for what the socket holds; empty when it is not the library's.</summary>
    public string TitleAt(DraftSocket socket)
    {
        if (PartAt(socket) is { } part)
        {
            return part.Number == 1 ? part.Set.Title : $"{part.Set.Title} part {part.Number}";
        }
        var content = sideways.Content(socket);
        return content.Image.Length > 0 ? library.FirstOrDefault(r => r.Id == content.Image)?.Title ?? "" : "";
    }

    /// <summary>What is in a slot, in a word or two (client specification 5.11).</summary>
    /// <param name="titleOf">The title of an image that is not the library's.</param>
    public string NameOf(int slot, Func<string, string> titleOf)
    {
        if (sideways.Sockets.FirstOrDefault(s => s.Slots.Contains(slot)) is not { } socket)
        {
            return "Empty";
        }
        return sideways.Content(socket) switch
        {
            { Image.Length: > 0 } loaded => TitleAt(socket) is { Length: > 0 } title ? title : titleOf(loaded.Image),
            { Type: "rom" } => "ROM (no image)",
            { Type: "ram" } => "Sideways RAM",
            _ => socket.PointId.Length > 0 ? "Cartridge" : "Empty",
        };
    }

    public void Fit(DraftSocket socket, LibraryRom rom)
    {
        Clear(socket);
        if (rom.PartCount == 1)
        {
            sideways.Set(socket, new("rom", rom.Id));
            return;
        }
        SocketContent Part(int number) => new("rom", $"{rom.Id}.{number}.rom");
        sideways.Set(socket, Part(1));
        for (var number = 2; number <= rom.PartCount && NearestFree(socket) is { } next; number++)
        {
            sideways.Set(next, Part(number));
        }
    }

    public void Clear(DraftSocket socket) => Set(socket, SocketContent.Empty);

    /// <summary>Puts something else in the socket. The rest of a set it was part of goes.</summary>
    public void Set(DraftSocket socket, SocketContent content)
    {
        if (PartAt(socket) is { } part)
        {
            foreach (var other in sideways.Sockets.Where(s => s != socket && PartAt(s)?.Set == part.Set).ToList())
            {
                sideways.Set(other, SocketContent.Empty);
            }
        }
        sideways.Set(socket, content);
    }

    // Below for preference, as the server places a set it is given whole.
    private DraftSocket? NearestFree(DraftSocket socket)
    {
        var slot = sideways.SlotOf(socket);
        var free = sideways.Sockets.Where(s => s != socket && !s.IsUnfitted && s.Can("rom") && sideways.Content(s).Type == "empty")
            .OrderBy(s => Math.Abs(sideways.SlotOf(s) - slot)).ToList();
        return free.Find(s => sideways.SlotOf(s) < slot) ?? free.FirstOrDefault();
    }

    [GeneratedRegex(@"^(.+)\.([1-9]\d*)\.rom$")]
    private static partial Regex PartFilename();
}
