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

namespace Beebium.Client.Presets;

public sealed record KeyboardLink
{
    public int Bit { get; init; }
    public string Link { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
}

/// <summary>What each bit of the startup byte is, as the schema has it.</summary>
public sealed record LinksLayout
{
    private static readonly JsonSerializerOptions Format = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower };

    public int Default { get; init; } = 255;
    public string LinkMadeWhen { get; init; } = "clear";
    /// <summary>Least significant first.</summary>
    public IReadOnlyList<int> ScreenModeBits { get; init; } = [];
    public int AutoBootBit { get; init; }
    public string AutoBootTrueWhen { get; init; } = "clear";
    public IReadOnlyList<KeyboardLink> Bits { get; init; } = [];

    /// <summary>Null for a machine whose keyboard has no links.</summary>
    public static LinksLayout? From(PresetSchema schema) => schema.Section("startup")?["links"].Deserialize<LinksLayout>(Format);
}

/// <summary>The keyboard links a machine starts with: one byte, seen as a screen mode, as auto-boot and as links.</summary>
public sealed record StartupLinks(LinksLayout Layout, int Value)
{
    public int ScreenMode => Layout.ScreenModeBits.Select((bit, i) => IsSet(bit) ? 1 << i : 0).Sum();
    public bool IsAutoBoot => IsSet(Layout.AutoBootBit) == (Layout.AutoBootTrueWhen == "set");

    public static StartupLinks Read(LinksLayout layout, JsonNode? startup)
    {
        if (startup?["links"] is { } links)
        {
            return new(layout, links.GetValue<int>());
        }
        var read = new StartupLinks(layout, layout.Default);
        read = startup?["screen_mode"] is { } mode ? read.WithScreenMode(mode.GetValue<int>()) : read;
        return startup?["auto_boot"] is { } boot ? read.WithAutoBoot(boot.GetValue<bool>()) : read;
    }

    public bool IsLinkMade(int bit) => IsSet(bit) == (Layout.LinkMadeWhen == "set");

    public StartupLinks WithLink(int bit, bool isMade) => With(bit, isMade == (Layout.LinkMadeWhen == "set"));

    public StartupLinks WithAutoBoot(bool isOn) => With(Layout.AutoBootBit, isOn == (Layout.AutoBootTrueWhen == "set"));

    public StartupLinks WithScreenMode(int mode) =>
        Layout.ScreenModeBits.Select((bit, i) => (bit, isSet: (mode >> i & 1) != 0)).Aggregate(this, (links, b) => links.With(b.bit, b.isSet));

    /// <summary>The mode and auto-boot, unless a link that is neither is not at its default: then only the byte says it.</summary>
    public JsonObject ToJson()
    {
        var friendly = Layout.ScreenModeBits.Append(Layout.AutoBootBit).Aggregate(0, (mask, bit) => mask | 1 << bit);
        return (Value & ~friendly) == (Layout.Default & ~friendly)
            ? new() { ["screen_mode"] = ScreenMode, ["auto_boot"] = IsAutoBoot } : new() { ["links"] = Value };
    }

    public static int? ParseHex(string text) =>
        byte.TryParse(text.Trim().TrimStart('&', '$'), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var value) ? value : null;

    public static int? ParseDecimal(string text) => byte.TryParse(text.Trim(), NumberStyles.None, CultureInfo.InvariantCulture, out var value) ? value : null;

    private bool IsSet(int bit) => (Value >> bit & 1) != 0;

    private StartupLinks With(int bit, bool isSet) => this with { Value = isSet ? Value | 1 << bit : Value & ~(1 << bit) };
}
