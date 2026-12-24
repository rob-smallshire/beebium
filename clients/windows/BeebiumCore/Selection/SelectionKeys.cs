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

using Beebium.Client.Keyboard;

namespace Beebium.Client.Selection;

/// <summary>The modifiers that say a drag selects, and how (client specification 6.5). Windows has the Win key for itself.</summary>
public static class SelectionKeys
{
    /// <summary>Whether a drag with these held selects.</summary>
    /// <param name="isTextMode">Whether Select Screen Text is on, when a plain drag does.</param>
    public static bool Starts(HostModifiers held, bool isTextMode) => isTextMode || held.HasFlag(HostModifiers.Alt);

    /// <summary>How a selection reads with these held.</summary>
    public static Interpretation For(HostModifiers held, bool isTextMode) =>
        held.HasFlag(HostModifiers.Shift) ? Interpretation.Anywhere
            : held.HasFlag(isTextMode ? HostModifiers.Alt : HostModifiers.Control) ? Interpretation.Columns
            : Interpretation.Rows;
}
