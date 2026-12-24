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

using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace Beebium.Client.Presets;

/// <summary>How a structured list's item is put on one line, from its manifest's template: "{net}.{station}@{host}".</summary>
public static partial class ListItemFormat
{
    public static string Line(string template, IReadOnlyDictionary<string, string> values) =>
        Placeholder().Replace(template, match => values.GetValueOrDefault(match.Groups[1].Value) ?? "");

    /// <summary>The object the fields' texts make. A number that is not one stays text, for the server to say so.</summary>
    public static JsonObject ToObject(IEnumerable<SchemaField> fields, IReadOnlyDictionary<string, string> values)
    {
        var item = new JsonObject();
        foreach (var field in fields)
        {
            if (values.GetValueOrDefault(field.Key) is { Length: > 0 } text)
            {
                item[field.Key] = field.Type switch
                {
                    "integer" when long.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number) => number,
                    "boolean" when text is "true" or "false" => text == "true",
                    _ => text,
                };
            }
        }
        return item;
    }

    public static Dictionary<string, string> ToValues(IEnumerable<SchemaField> fields, JsonObject item) =>
        fields.ToDictionary(f => f.Key, f => MachineDraft.TextOf(item[f.Key]));

    [GeneratedRegex(@"\{([^{}]+)\}")]
    private static partial Regex Placeholder();
}
