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

using System.Reflection;

namespace Beebium.Client.Keyboard;

/// <summary>
/// The mappings every client ships, read-only (docs/keyboard-mapping-files.md
/// section 5): the conformance corpus's own files, embedded by the build.
/// </summary>
public static class BuiltInMappings
{
    public static readonly IReadOnlyList<string> Names =
        ["Logical", "Arcadians", "Boffin", "Planetoid", "Snapper", "Thrust"];

    public static MappingFile Logical => All[0];

    public static IReadOnlyList<MappingFile> All { get; } =
        Names.Select(name => MappingFile.Parse(ReadJson(name))).ToList();

    public static string ReadJson(string name)
    {
        using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream($"keyboard-mappings/{name}.json")
            ?? throw new InvalidOperationException($"The mapping {name} is not in the build.");
        using var reader = new StreamReader(stream);
        return reader.ReadToEnd();
    }
}
