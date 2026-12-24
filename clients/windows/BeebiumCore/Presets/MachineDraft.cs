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
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Beebium.Client.Presets;

/// <summary>
/// A machine before it is launched (client specification 5.2): the preset as
/// the server resolved it, edited in place by JSON pointer and launched or
/// saved whole, so that it means what the user saw. Keys the client does not
/// know are kept. A null means the same as an absent key.
/// </summary>
public sealed class MachineDraft
{
    private static readonly JsonSerializerOptions Format = new() { WriteIndented = true, NewLine = "\n", Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping };
    private readonly JsonObject _resolved;
    private JsonObject _document;

    public MachineDraft(JsonObject resolved)
    {
        _resolved = resolved.DeepClone().AsObject();
        _document = resolved.DeepClone().AsObject();
    }

    /// <summary>The draft was changed.</summary>
    public event Action? Edited;

    /// <summary>The draft as it is now, to try something on.</summary>
    public MachineDraft Copy() => new(_document);

    /// <summary>What is at the pointer now. Not to be changed: <see cref="Set"/> does that.</summary>
    public JsonNode? Get(string pointer) => At(_document, pointer);

    /// <summary>What the preset resolved to there.</summary>
    public JsonNode? Resolved(string pointer) => At(_resolved, pointer);

    public string Text(string pointer) => TextOf(Get(pointer));

    /// <summary>A copy to edit and set, empty when there is no array there.</summary>
    public JsonArray ArrayAt(string pointer) => Get(pointer) is JsonArray array ? array.DeepClone().AsArray() : [];

    /// <summary>Sets a value, making the objects on the way to it. Null takes it out.</summary>
    public void Set(string pointer, JsonNode? value)
    {
        Write(pointer, value);
        Edited?.Invoke();
    }

    /// <summary>Whether what is at the pointer (the whole draft, for "") is other than it was resolved.</summary>
    public bool IsChanged(string pointer) => !AreEquivalent(Get(pointer), Resolved(pointer));

    /// <summary>The same of an array's items that are kept, and their order.</summary>
    public bool IsChangedWhere(string pointer, Func<JsonNode, bool> keep)
    {
        List<JsonNode> Kept(JsonNode? array) => (array as JsonArray)?.OfType<JsonNode>().Where(keep).ToList() ?? [];
        var (now, then) = (Kept(Get(pointer)), Kept(Resolved(pointer)));
        return now.Count != then.Count || now.Zip(then).Any(pair => !AreEquivalent(pair.First, pair.Second));
    }

    public void Revert(string pointer)
    {
        if (pointer.Length == 0)
        {
            _document = _resolved.DeepClone().AsObject();
        }
        else
        {
            Write(pointer, Resolved(pointer));
        }
        Edited?.Invoke();
    }

    /// <summary>The whole document, as a preset file.</summary>
    public string Serialise() => _document.ToJsonString(Format) + "\n";

    /// <summary>A value as a field shows it: a string as it is, anything else as JSON.</summary>
    public static string TextOf(JsonNode? value) =>
        value is null ? "" : value.GetValueKind() == JsonValueKind.String ? value.GetValue<string>() : value.ToJsonString();

    public static string Escape(string key) => key.Replace("~", "~0", StringComparison.Ordinal).Replace("/", "~1", StringComparison.Ordinal);

    private static string[] Keys(string pointer) => pointer.Length == 0 ? []
        : pointer[1..].Split('/').Select(k => k.Replace("~1", "/", StringComparison.Ordinal).Replace("~0", "~", StringComparison.Ordinal)).ToArray();

    private static JsonNode? At(JsonNode? node, string pointer)
    {
        foreach (var key in Keys(pointer))
        {
            node = node switch
            {
                JsonObject o => o[key],
                JsonArray a when Index(key) is { } i && i < a.Count => a[i],
                _ => null,
            };
        }
        return node;
    }

    private static int? Index(string key) => int.TryParse(key, NumberStyles.None, CultureInfo.InvariantCulture, out var index) ? index : null;

    private void Write(string pointer, JsonNode? value)
    {
        var keys = Keys(pointer);
        JsonNode parent = _document;
        var path = "";
        foreach (var key in keys[..^1])
        {
            path += "/" + Escape(key);
            if (At(_document, path) is not { } next)
            {
                if (value is null)
                {
                    return;
                }
                next = new JsonObject();
                Put(parent, key, next);
            }
            parent = next;
        }
        Put(parent, keys[^1], value?.DeepClone());
    }

    private static void Put(JsonNode parent, string key, JsonNode? value)
    {
        if (parent is JsonArray array)
        {
            array[Index(key)!.Value] = value;
        }
        else if (value is null)
        {
            parent.AsObject().Remove(key);
        }
        else
        {
            parent.AsObject()[key] = value;
        }
    }

    private static bool AreEquivalent(JsonNode? a, JsonNode? b)
    {
        if (a is JsonArray x && b is JsonArray y)
        {
            return x.Count == y.Count && x.Zip(y).All(pair => AreEquivalent(pair.First, pair.Second));
        }
        // An object of nothing but nulls says nothing.
        if (a is null or JsonObject && b is null or JsonObject)
        {
            var (first, second) = (a as JsonObject, b as JsonObject);
            IEnumerable<string> KeysOf(JsonObject? o) => o?.Select(p => p.Key) ?? [];
            return KeysOf(first).Union(KeysOf(second)).All(key => AreEquivalent(first?[key], second?[key]));
        }
        return JsonNode.DeepEquals(a, b);
    }
}
