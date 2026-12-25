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
/// The command that goes between Logical and the mapping used before it. It
/// remembers that one while the client runs.
/// </summary>
/// <param name="currentId">The mapping in use as the client starts.</param>
public sealed class MappingSwitch(string currentId)
{
    private string _currentId = currentId, _previousId = "";

    public void Use(string id)
    {
        if (id != _currentId)
        {
            (_previousId, _currentId) = (_currentId, id);
        }
    }

    /// <summary>The mapping the command goes to; null when there is none.</summary>
    public MappingFile? Target(IReadOnlyList<MappingFile> mappings)
    {
        var id = _currentId == BuiltInMappings.Logical.Id ? _previousId : BuiltInMappings.Logical.Id;
        return mappings.FirstOrDefault(m => m.Id == id);
    }
}
