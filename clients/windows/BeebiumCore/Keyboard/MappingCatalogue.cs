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

/// <summary>The mappings on offer: the built-ins, then the user's own files by name.</summary>
public static class MappingCatalogue
{
    /// <summary>
    /// Every mapping that reads. A file that does not, or that takes the id
    /// of one already listed, is left out and the reason told, in a sentence.
    /// </summary>
    public static IReadOnlyList<MappingFile> Load(string userDirpath, Action<string> log)
    {
        var users = new List<MappingFile>();
        if (Directory.Exists(userDirpath))
        {
            foreach (var filepath in Directory.GetFiles(userDirpath, "*.json").Order(StringComparer.OrdinalIgnoreCase))
            {
                try
                {
                    var mapping = MappingFile.Parse(File.ReadAllText(filepath));
                    if (BuiltInMappings.All.Concat(users).Any(m => m.Id == mapping.Id))
                    {
                        log(NotUsed(filepath, $"another mapping has the id {mapping.Id}"));
                        continue;
                    }
                    users.Add(mapping);
                }
                catch (Exception e) when (e is MappingFileException or IOException or UnauthorizedAccessException)
                {
                    log(NotUsed(filepath, e.Message.TrimEnd('.')));
                }
            }
        }
        return [.. BuiltInMappings.All, .. users.OrderBy(m => m.Name, StringComparer.CurrentCultureIgnoreCase)];
    }

    private static string NotUsed(string filepath, string reason) =>
        $"The keyboard mapping in {Path.GetFileName(filepath)} is not used: {reason}.";
}
