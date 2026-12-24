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

namespace Beebium.Client.Keyboard;

/// <summary>
/// The host modifiers a mapping entry may require
/// (docs/keyboard-mapping-files.md 3.2). Left and right are one.
/// </summary>
[Flags]
public enum HostModifiers
{
    None = 0,
    Shift = 1,
    Control = 2,
    Alt = 4,
    Meta = 8,
}

public static class HostModifierCodes
{
    /// <summary>The modifier a W3C code names ("ShiftLeft" is Shift), or None.</summary>
    public static HostModifiers ModifierFor(string? code) => code switch
    {
        "ShiftLeft" or "ShiftRight" => HostModifiers.Shift,
        "ControlLeft" or "ControlRight" => HostModifiers.Control,
        "AltLeft" or "AltRight" => HostModifiers.Alt,
        "MetaLeft" or "MetaRight" => HostModifiers.Meta,
        _ => HostModifiers.None,
    };
}
