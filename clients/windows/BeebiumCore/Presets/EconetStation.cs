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
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace Beebium.Client.Presets;

/// <summary>The station numbers a machine can have.</summary>
public sealed record StationLimits(int Min, int Max, bool CanBeAutomatic, int AutoLow, int AutoHigh)
{
    public static StationLimits From(PresetSchema schema)
    {
        var station = schema.Section("econet")?["station"];
        return new(station?["min"]?.GetValue<int>() ?? 1, station?["max"]?.GetValue<int>() ?? 254, station?["auto"]?.GetValue<bool>() ?? false,
            station?["auto_default_range"]?[0]?.GetValue<int>() ?? 1, station?["auto_default_range"]?[1]?.GetValue<int>() ?? 253);
    }

    /// <summary>A typed number brought into range, or what it was when it is not one.</summary>
    public int Read(string text, int was) =>
        int.TryParse(text.Trim(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number) ? Math.Clamp(number, Min, Max) : was;
}

public enum StationMode { Number, Automatic, Range }

/// <summary>A machine's Econet station: a number, or a free one found at launch, perhaps within a range.</summary>
public sealed partial record EconetStation(StationMode Mode, int Number, int Low, int High)
{
    public static EconetStation Read(JsonNode? value, StationLimits limits)
    {
        var (text, station) = (MachineDraft.TextOf(value), new EconetStation(StationMode.Number, limits.Min, limits.AutoLow, limits.AutoHigh));
        if (AutoRange().Match(text) is { Success: true } range)
        {
            return station with { Mode = StationMode.Range, Low = int.Parse(range.Groups[1].Value, CultureInfo.InvariantCulture), High = int.Parse(range.Groups[2].Value, CultureInfo.InvariantCulture) };
        }
        return text == "auto" ? station with { Mode = StationMode.Automatic }
            : int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var number) ? station with { Number = number } : station;
    }

    public JsonNode ToJson() => Mode switch
    {
        StationMode.Automatic => "auto",
        StationMode.Range => $"auto:{Low}-{High}",
        _ => Number,
    };

    [GeneratedRegex(@"^auto:(\d{1,3})-(\d{1,3})$")]
    private static partial Regex AutoRange();
}
