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

using Beebium.Client.Display;

namespace Beebium.Client.Pointing;

/// <summary>When the host's cursor shows over a machine that has a pointing device (client specification 15).</summary>
public enum HostPointerState
{
    Hidden,
    /// <summary>Hidden while the machine's own pointer is where the host's is.</summary>
    ShownWhenApart,
    Shown,
}

/// <summary>The mouse's buttons down at once. A device's first, second and third are these, in this order.</summary>
[Flags]
public enum HostButtons
{
    None = 0,
    Left = 1,
    Middle = 2,
    Right = 4,
}

/// <summary>What is said of a pointing device, and of the cursor over it.</summary>
public static class HostPointer
{
    // A device's buttons past the third have none.
    private static readonly string[] Gestures = ["click", "middle button", "right-click"];

    /// <summary>A device's buttons by its own names for them, and what reaches them here.</summary>
    public static string Legend(PointerDescription device) =>
        string.Join(". ", device.Buttons.Zip(Gestures, (button, gesture) => $"{button.DisplayName}: {gesture}"));

    /// <summary>Whether the cursor is hidden, over the picture, given what the server says of the machine's pointer.</summary>
    public static bool IsHidden(HostPointerState state, PointerStatus status) => state switch
    {
        HostPointerState.Hidden => true,
        HostPointerState.Shown => false,
        _ => status is { Observer: not PointerObserver.None, Converged: true, Constrained: false },
    };
}
