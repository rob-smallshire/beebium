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

/// <summary>One host key press, as resolution needs it.</summary>
/// <param name="Code">The key's W3C code, or null if it has none.</param>
/// <param name="NativeCode">The scan code with the extended flag in bit 8.</param>
/// <param name="Modifiers">The modifiers held besides this key, from the client's own tracking.</param>
/// <param name="Text">The character the host layout gives with them, ignoring Ctrl
/// (frontend-modifier-keys.md R9); empty for none.</param>
public readonly record struct HostKey(string? Code, uint NativeCode, HostModifiers Modifiers, string Text);

public enum KeyRole
{
    /// <summary>An ordinary key at a matrix position.</summary>
    Matrix,
    /// <summary>The BBC SHIFT key itself, which feeds the derived SHIFT.</summary>
    Shift,
    /// <summary>The BBC CTRL key itself, likewise.</summary>
    Ctrl,
    /// <summary>The reset line, not a matrix position.</summary>
    Break,
    /// <summary>A key the mapping has switched off: it does nothing.</summary>
    SwitchedOff,
}

/// <param name="NeedsShift">The entry holds SHIFT, or the character's face needs it.</param>
/// <param name="NeedsCtrl">The entry holds CTRL; a character never needs it.</param>
public readonly record struct ResolvedKey(
    KeyRole Role, uint IkNumber = 0, bool FromCharacter = false, bool NeedsShift = false, bool NeedsCtrl = false);

public static class KeyResolver
{
    private const string BreakName = "Break";

    /// <summary>
    /// Resolves a key as docs/keyboard-mapping-files.md section 4 orders it:
    /// the physical entries for it, then its character, then nothing.
    /// </summary>
    public static ResolvedKey? Resolve(MappingFile mapping, BbcKeyTable table, HostKey key)
    {
        MappingEntry? exact = null, subset = null, unqualified = null;
        foreach (var entry in mapping.Keys)
        {
            if (!IsFor(entry, key) || !MachineHasKey(table, entry) || (entry.With & ~key.Modifiers) != 0)
            {
                continue;
            }
            if (entry.With == key.Modifiers)
            {
                exact ??= entry;
            }
            else if (entry.With != HostModifiers.None)
            {
                subset ??= entry;
            }
            else
            {
                unqualified ??= entry;
            }
        }
        if ((exact ?? subset ?? unqualified) is { } found)
        {
            // Switched off, it still wins its key and silences it.
            return found.Disabled == true ? new ResolvedKey(KeyRole.SwitchedOff)
                : ForBbcKey(table, found.BbcKey, found.BbcShift, found.BbcCtrl);
        }
        return mapping.CharacterMapping && key.Text.Length > 0 && table.ByCharacter(key.Text) is { } character
            ? new ResolvedKey(KeyRole.Matrix, character.IkNumber, FromCharacter: true, character.NeedsShift)
            : null;
    }

    /// <summary>
    /// Whether the connected machine has the BBC key an entry names (3.6).
    /// Break is every machine's and in no catalogue; with no machine
    /// connected nothing is judged against one.
    /// </summary>
    public static bool MachineHasKey(BbcKeyTable table, MappingEntry entry) =>
        table.IsEmpty || entry.BbcKey == BreakName || table.IkByName(entry.BbcKey) is not null;

    private static bool IsFor(MappingEntry entry, HostKey key) =>
        entry.Code is not null ? entry.Code == key.Code : entry.ScanCode == key.NativeCode;

    /// <summary>A BBC key by its name; null when the machine has none so called.</summary>
    public static ResolvedKey? ForBbcKey(BbcKeyTable table, string bbcKey, bool withShift = false, bool withCtrl = false)
    {
        if (bbcKey == BreakName)
        {
            return new ResolvedKey(KeyRole.Break, 0, false, withShift, withCtrl);
        }
        if (table.IkByName(bbcKey) is not { } ik)
        {
            return null;
        }
        var role = ik switch
        {
            BbcKeyTable.ShiftIk => KeyRole.Shift,
            BbcKeyTable.CtrlIk => KeyRole.Ctrl,
            _ => KeyRole.Matrix,
        };
        return new ResolvedKey(role, ik, false, withShift, withCtrl);
    }
}
