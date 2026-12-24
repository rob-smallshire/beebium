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

/// <summary>One row of the server's character-to-key catalogue.</summary>
/// <param name="Character">What the key types; empty for a key known only by name.</param>
public sealed record BbcKeyEntry(string Character, uint IkNumber, bool NeedsShift, string Name);

/// <summary>
/// The server's catalogue (KeyboardService.GetAllKeyMappings), indexed. The
/// server owns it (client specification 7.4): it is fetched once a
/// connection and the client keeps none of its own.
/// </summary>
public sealed class BbcKeyTable
{
    /// <summary>BBC SHIFT and CTRL are ordinary matrix keys (frontend-modifier-keys.md 3).</summary>
    public const uint ShiftIk = 0x00;
    public const uint CtrlIk = 0x01;
    public const uint CapsLockIk = 0x40;

    public static readonly BbcKeyTable Empty = new([]);

    private readonly Dictionary<string, BbcKeyEntry> _byCharacter = new(StringComparer.Ordinal);
    private readonly Dictionary<string, uint> _byName = new(StringComparer.OrdinalIgnoreCase);

    public BbcKeyTable(IEnumerable<BbcKeyEntry> entries)
    {
        foreach (var entry in entries)
        {
            if (entry.Character.Length > 0)
            {
                _byCharacter.TryAdd(entry.Character, entry);
            }
            if (entry.Name.Length > 0)
            {
                // The letters' two cases are two rows that name one key.
                _byName.TryAdd(entry.Name, entry.IkNumber);
            }
        }
    }

    public static BbcKeyTable FromProto(AllKeyMappingsResponse response) =>
        new(response.Mappings.Select(m => new BbcKeyEntry(m.Character, m.IkNumber, m.NeedsShift, m.Name)));

    public bool IsEmpty => _byCharacter.Count == 0 && _byName.Count == 0;

    public BbcKeyEntry? ByCharacter(string character) => _byCharacter.GetValueOrDefault(character);

    public uint? IkByName(string name) => _byName.TryGetValue(name, out var ik) ? ik : null;
}
