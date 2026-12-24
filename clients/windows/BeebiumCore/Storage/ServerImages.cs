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

using Beebium.Client.Connection;

namespace Beebium.Client.Storage;

/// <summary>A blank disc or tape the server has a template for.</summary>
public sealed record BlankImage(string Label, string Filename)
{
    /// <summary>".ssd": how the server knows the format, so a new image keeps it.</summary>
    public string Extension => Path.GetExtension(Filename).ToLowerInvariant();
}

/// <summary>The server's library of shipped images (client specification 9.8).</summary>
public static class Library
{
    /// <summary>
    /// The items a menu offers: those this machine can use, the preset's own
    /// first, each group by title. Unusable ones are hidden.
    /// </summary>
    public static IReadOnlyList<LibraryItem> Offered(IEnumerable<LibraryItem> items) =>
        items.Where(i => i.Usable)
            .OrderByDescending(IsFromPreset)
            .ThenBy(i => i.Title, StringComparer.CurrentCultureIgnoreCase)
            .ThenBy(i => i.Id, StringComparer.Ordinal).ToList();

    public static bool IsFromPreset(LibraryItem item) => item.Origin == LibraryItemOrigin.Preset;

    internal static async Task<IReadOnlyList<LibraryItem>> List(SessionLink link, LibraryItemKind kind, Action<string> log)
    {
        var service = new LibraryService.LibraryServiceClient(link.Channel);
        return (await link.Ask(o => service.ListLibraryAsync(new ListLibraryRequest { Kind = kind }, o), log)).Value?.Items ?? [];
    }
}
