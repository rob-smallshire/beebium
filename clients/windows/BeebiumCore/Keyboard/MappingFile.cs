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

using System.Text.Json;

namespace Beebium.Client.Keyboard;

/// <summary>
/// One entry of a mapping file that applies on Windows
/// (docs/keyboard-mapping-files.md section 3).
/// </summary>
public sealed record MappingEntry
{
    /// <summary>The key's W3C code, or null for a windows platform entry.</summary>
    public string? Code { get; init; }

    /// <summary>A windows platform entry's scan code, the extended flag in bit 8 (3.4).</summary>
    public uint? ScanCode { get; init; }

    public HostModifiers With { get; init; }

    /// <summary>A catalogue name, or "Break".</summary>
    public required string BbcKey { get; init; }

    public bool BbcShift { get; init; }
    public bool BbcCtrl { get; init; }

    /// <summary>Null: cannot be switched off. Otherwise whether it starts off.</summary>
    public bool? Disabled { get; init; }

    public string? Action { get; init; }
}

public sealed class MappingFileException(string message) : Exception(message);

/// <summary>
/// A keyboard mapping file, version 2 (docs/keyboard-mapping-files.md). Only
/// the entries that apply on Windows with a standard keyboard are kept: this
/// client reads mapping files and does not write them.
/// </summary>
public sealed record MappingFile
{
    private const string Platform = "windows";
    // On Windows a standard keyboard is always taken to be attached (3.5).
    private const string KeyboardClass = "standard";

    public required string Id { get; init; }
    public required string Name { get; init; }
    public bool CharacterMapping { get; init; } = true;
    public bool SynchronizeCapsLock { get; init; } = true;
    public required IReadOnlyList<MappingEntry> Keys { get; init; }

    /// <summary>The BBC keys the user may switch off, and whether each is.</summary>
    public IReadOnlyDictionary<string, bool> Switches => Keys.Where(k => k.Disabled is not null)
        .DistinctBy(k => k.BbcKey).ToDictionary(k => k.BbcKey, k => k.Disabled == true);

    public MappingFile WithKeySwitchedOff(string bbcKey, bool isOff) =>
        this with { Keys = Keys.Select(k => k.Disabled is not null && k.BbcKey == bbcKey ? k with { Disabled = isOff } : k).ToList() };

    /// <exception cref="MappingFileException">Not a version 2 mapping file, with the reason.</exception>
    public static MappingFile Parse(string json)
    {
        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(json);
        }
        catch (JsonException e)
        {
            throw new MappingFileException($"not JSON, at line {e.LineNumber + 1}");
        }
        using (document)
        {
            return Parse(document.RootElement);
        }
    }

    public static MappingFile Parse(JsonElement root)
    {
        if (root.ValueKind != JsonValueKind.Object)
        {
            throw new MappingFileException("not a JSON object");
        }
        if (!root.TryGetProperty("version", out var version) || version.ValueKind != JsonValueKind.Number
            || !version.TryGetInt32(out var number))
        {
            throw new MappingFileException("no version");
        }
        if (number != 2)
        {
            throw new MappingFileException(number < 2
                ? $"version {number}: convert it to version 2 first"
                : $"version {number} is newer than this client reads");
        }
        if (!root.TryGetProperty("keys", out var keys) || keys.ValueKind != JsonValueKind.Array)
        {
            throw new MappingFileException("no keys");
        }
        return new MappingFile
        {
            Id = RequiredString(root, "id", "no id"),
            Name = RequiredString(root, "name", "no name"),
            CharacterMapping = OptionalBool(root, "characterMapping") ?? true,
            SynchronizeCapsLock = OptionalBool(root, "synchronizeCapsLock") ?? true,
            Keys = keys.EnumerateArray().Select(ParseEntry).OfType<MappingEntry>().ToList(),
        };
    }

    /// <summary>The entry, or null for one that is another platform's.</summary>
    private static MappingEntry? ParseEntry(JsonElement source)
    {
        if (source.ValueKind != JsonValueKind.Object)
        {
            throw new MappingFileException("an entry is not an object");
        }
        if (source.TryGetProperty("when", out var when) && !Holds(when))
        {
            return null;
        }
        var hasCode = source.TryGetProperty("code", out _);
        if (hasCode == source.TryGetProperty("platform", out _))
        {
            throw new MappingFileException("an entry needs exactly one of code and platform");
        }
        string? code = null;
        uint? scanCode = null;
        if (hasCode)
        {
            code = RequiredString(source, "code", "an entry's code is not a string");
        }
        else
        {
            if (RequiredString(source, "platform", "an entry's platform is not a string") != Platform)
            {
                return null;
            }
            if (!source.TryGetProperty("scanCode", out var native) || native.ValueKind != JsonValueKind.Number
                || !native.TryGetUInt32(out var value))
            {
                throw new MappingFileException("a windows platform entry needs a scanCode");
            }
            if (ScanCodes.All.TryGetValue(value, out var named))
            {
                throw new MappingFileException($"a windows platform entry names scanCode {value}, which has the code {named}");
            }
            scanCode = value;
        }
        if (!source.TryGetProperty("bbc", out var bbc) || bbc.ValueKind != JsonValueKind.Object)
        {
            throw new MappingFileException("an entry needs a bbc object with a key");
        }
        return new MappingEntry
        {
            Code = code,
            ScanCode = scanCode,
            With = source.TryGetProperty("with", out var with) ? ParseModifiers(with) : HostModifiers.None,
            BbcKey = RequiredString(bbc, "key", "an entry needs a bbc object with a key"),
            BbcShift = OptionalBool(bbc, "shift") ?? false,
            BbcCtrl = OptionalBool(bbc, "ctrl") ?? false,
            Disabled = OptionalBool(bbc, "disabled"),
            Action = bbc.TryGetProperty("action", out var action) && action.ValueKind == JsonValueKind.String
                ? action.GetString() : null,
        };
    }

    private static HostModifiers ParseModifiers(JsonElement with)
    {
        if (with.ValueKind != JsonValueKind.Array)
        {
            throw new MappingFileException("an entry's with is not an array");
        }
        var modifiers = HostModifiers.None;
        foreach (var name in with.EnumerateArray())
        {
            modifiers |= (name.ValueKind == JsonValueKind.String ? name.GetString() : null) switch
            {
                "Shift" => HostModifiers.Shift,
                "Control" => HostModifiers.Control,
                "Alt" => HostModifiers.Alt,
                "Meta" => HostModifiers.Meta,
                _ => throw new MappingFileException($"unknown host modifier {name.GetRawText()}"),
            };
        }
        return modifiers;
    }

    /// <summary>
    /// Whether every predicate holds here (3.5). One this client does not
    /// know, or whose value has another shape, does not.
    /// </summary>
    private static bool Holds(JsonElement when) =>
        when.ValueKind == JsonValueKind.Object && when.EnumerateObject().All(predicate => predicate.Name switch
        {
            "platform" => Names(predicate.Value, Platform),
            "keyboard" => Names(predicate.Value, KeyboardClass),
            _ => false,
        });

    private static bool Names(JsonElement value, string wanted) => value.ValueKind switch
    {
        JsonValueKind.String => value.GetString() == wanted,
        JsonValueKind.Array => value.EnumerateArray().All(v => v.ValueKind == JsonValueKind.String)
            && value.EnumerateArray().Any(v => v.GetString() == wanted),
        _ => false,
    };

    private static string RequiredString(JsonElement source, string name, string error) =>
        source.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String
            ? value.GetString()! : throw new MappingFileException(error);

    private static bool? OptionalBool(JsonElement source, string name)
    {
        if (!source.TryGetProperty(name, out var value))
        {
            return null;
        }
        return value.ValueKind switch
        {
            JsonValueKind.True => true,
            JsonValueKind.False => false,
            _ => throw new MappingFileException($"{name} is not true or false"),
        };
    }
}
