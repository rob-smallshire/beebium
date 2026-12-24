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

namespace Beebium.Client.Storage;

/// <summary>
/// Which row a file dropped on the window, not on a row, is for. Its name
/// chooses the place and nothing more: whether the file is any good is for
/// the server to say.
/// </summary>
public static class WindowDrop
{
    private static readonly string[] TapeExtensions = [".uef", ".csw", ".wav"];

    /// <returns>The deck for a tape, else the first empty drive, else the first drive; null with nowhere to put it.</returns>
    public static MediaRow? Target(string filepath, DeckRow deck, IReadOnlyList<DriveRow> drives) =>
        deck.Exists && TapeExtensions.Contains(Path.GetExtension(filepath), StringComparer.OrdinalIgnoreCase)
            ? deck : drives.FirstOrDefault(d => d.IsEmpty) ?? drives.FirstOrDefault();
}
