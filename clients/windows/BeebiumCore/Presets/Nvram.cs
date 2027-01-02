// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

public sealed record NvramRange
{
    public long Min { get; init; }
    public long Max { get; init; }
}

/// <summary>One of the numbers of an option that has several.</summary>
public sealed record NvramNumber
{
    public string Name { get; init; } = "";
    public IReadOnlyList<NvramRange> Ranges { get; init; } = [];
    public string Title => Name.Replace('_', ' ');
    /// <summary>The title as it stands above a field, with a capital.</summary>
    public string Caption => Title.Length > 0 ? char.ToUpperInvariant(Title[0]) + Title[1..] : "";
}

public sealed record NvramChoice
{
    public JsonNode? Value { get; init; }
    public string Label { get; init; } = "";
    public string Title => Label.Length > 0 ? Label : MachineDraft.TextOf(Value);
}

/// <summary>A start-up option that a firmware keeps in battery-backed memory.</summary>
public sealed record NvramOption
{
    private static readonly JsonSerializerOptions Format = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower };

    public string Key { get; init; } = "";
    public string Label { get; init; } = "";
    public string Description { get; init; } = "";
    /// <summary>"flag", "choice", "number", "numbers" or "banks", or one that this client does not know.</summary>
    public string Kind { get; init; } = "";
    /// <summary>The model's. That of the machine being made comes first (<see cref="NvramDraft"/>).</summary>
    public JsonNode? Default { get; init; }
    public IReadOnlyList<NvramRange> Ranges { get; init; } = [];
    public IReadOnlyList<NvramNumber> Numbers { get; init; } = [];
    public IReadOnlyList<NvramChoice> Choices { get; init; } = [];
    /// <summary>The names of a number's values, when each has one.</summary>
    public IReadOnlyList<NvramChoice> Values { get; init; } = [];
    /// <summary>What a number can be in place of one.</summary>
    public NvramChoice? None { get; init; }
    /// <summary>What its numbers name: "sideways_slot", or nothing.</summary>
    public string RefersTo { get; init; } = "";
    /// <summary>The key of the preset that owns the option instead.</summary>
    public string? PresetKey { get; init; }

    public bool IsOfSlots => RefersTo == "sideways_slot" && Kind is "number" or "numbers";

    /// <summary>Whether it is picked from lists, not typed: a choice, a number whose values have names, or numbers of slots.</summary>
    public bool IsPicked => Kind == "choice" || (Kind == "number" && Values.Count > 0) || IsOfSlots;

    public bool IsEditable => Kind is "flag" or "choice" or "number" or "numbers" or "banks";

    /// <summary>The banks that can be listed.</summary>
    public IEnumerable<int> Banks => NumbersOf(Ranges);

    /// <summary>What one of its numbers can be: the only one, or one of its parts.</summary>
    public IReadOnlyList<NvramRange> RangesOf(int part) => Kind == "numbers" ? Numbers[part].Ranges : Ranges;

    public static IEnumerable<int> NumbersOf(IEnumerable<NvramRange> ranges) => ranges.SelectMany(r => Enumerable.Range((int)r.Min, (int)(r.Max - r.Min + 1)));

    public static NvramOption Parse(JsonObject option)
    {
        string? Text(string key) => option[key]?.GetValue<string>();
        var named = new NvramOption { Key = Text("key") ?? "", Label = Text("label") ?? "", Description = Text("description") ?? "", Kind = Text("kind") ?? "", PresetKey = Text("preset_key") };
        // The rest of a kind that is not known may be of any shape.
        return named.IsEditable ? option.Deserialize<NvramOption>(Format)! : named;
    }
}

/// <summary>The start-up options of a machine that has them in battery-backed memory, not in keyboard links, as the schema has them.</summary>
public sealed record NvramSection(string Label, IReadOnlyList<NvramOption> Options)
{
    /// <summary>Null for a machine with no such memory. An option that another key of the preset owns is left to it.</summary>
    public static NvramSection? From(PresetSchema schema) => schema.Section("nvram") is not { } section ? null
        : new(MachineDraft.TextOf(section["label"]), (section["options"] as JsonArray ?? []).OfType<JsonObject>().Select(NvramOption.Parse).Where(o => o.PresetKey is null).ToList());
}

/// <summary>
/// The non-volatile options of a draft (client specification 5.11). One is
/// written only while it differs from the seed, what the memory of the machine
/// being made holds when new: the seed can follow what is fitted, and an
/// option left alone goes on following it.
/// </summary>
public sealed class NvramDraft(MachineDraft draft, JsonObject seed, IReadOnlyList<string>? slotNames = null)
{
    public const string Pointer = "/nvram";

    public static string PointerTo(string key) => $"{Pointer}/configure/{MachineDraft.Escape(key)}";

    /// <summary>A resolved preset's nvram, which has every option, without those that only repeat the seed. Null when that is all it says.</summary>
    public static JsonObject? Reduce(JsonObject? nvram, JsonObject seed)
    {
        var reduced = nvram?.DeepClone().AsObject() ?? [];
        if (reduced["configure"] is JsonObject configure)
        {
            foreach (var key in configure.Where(o => JsonNode.DeepEquals(o.Value, seed[o.Key])).Select(o => o.Key).ToList())
            {
                configure.Remove(key);
            }
        }
        return Tidy(reduced);
    }

    public JsonNode? Value(NvramOption option) => draft.Get(PointerTo(option.Key)) ?? Seed(option);

    public void Set(NvramOption option, JsonNode? value)
    {
        var nvram = (draft.Get(Pointer) as JsonObject)?.DeepClone().AsObject() ?? [];
        if (nvram["configure"] is not JsonObject configure)
        {
            nvram["configure"] = configure = [];
        }
        configure.Remove(option.Key);
        if (!AreSame(option, value, Seed(option)))
        {
            configure[option.Key] = value?.DeepClone();
        }
        draft.Set(Pointer, Tidy(nvram));
    }

    public bool IsOn(NvramOption option) => Value(option) is JsonValue value && value.TryGetValue<bool>(out var isOn) && isOn;

    /// <summary>A slot's number and what is in it.</summary>
    public string SlotLabel(int slot) => slotNames is not null && slot < slotNames.Count ? $"{slot}: {slotNames[slot]}" : $"{slot}";

    /// <summary>The list that an option, or one of its numbers, is picked from. A number that has no name is in it while it is the value.</summary>
    public IReadOnlyList<NvramChoice> Picks(NvramOption option, int part = 0)
    {
        if (option.Kind == "choice")
        {
            return option.Choices;
        }
        IReadOnlyList<NvramChoice> named = option.IsOfSlots ? NvramOption.NumbersOf(option.RangesOf(part)).Select(n => new NvramChoice { Value = n, Label = SlotLabel(n) }).ToList() : option.Values;
        named = option.None is { } none ? [.. named, none] : named;
        return IndexIn(named, option, part) >= 0 ? named : [.. named, new() { Value = PartValue(option, part)?.DeepClone() }];
    }

    public int PickIndex(NvramOption option, int part = 0) => IndexIn(Picks(option, part), option, part);

    public void Pick(NvramOption option, int part, int index) => Set(option, With(option, part, Picks(option, part)[index].Value));

    public bool IsNone(NvramOption option) => option.None is { } none && JsonNode.DeepEquals(Value(option), none.Value);

    public void SetNone(NvramOption option, bool isNone) => Set(option, isNone ? option.None!.Value : Number(Seed(option)) ?? Number(option.Default) ?? option.Ranges[0].Min);

    /// <summary>An option's numbers, in the order of its fields: one of them, or as many as it has parts. One number stands for all.</summary>
    public IReadOnlyList<long> Numbers(NvramOption option) => NumbersIn(option, Value(option));

    /// <summary>Takes what was typed in one of an option's fields. Blank, it is as if nothing was.</summary>
    /// <returns>The value that the option would have had, when it is not one it takes.</returns>
    public JsonNode? Enter(NvramOption option, int part, string text)
    {
        text = text.Trim();
        if (text.Length == 0)
        {
            return null;
        }
        var isNumber = long.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number);
        var value = With(option, part, isNumber ? number : text);
        if (!isNumber || !option.RangesOf(part).Any(r => r.Min <= number && number <= r.Max))
        {
            return value;
        }
        Set(option, value);
        return null;
    }

    public IReadOnlyList<int> ListedBanks(NvramOption option) => (Value(option) as JsonArray ?? []).Select(b => Number(b)).OfType<long>().Select(b => (int)b).ToList();

    public void SetBank(NvramOption option, int bank, bool isListed)
    {
        var others = ListedBanks(option).Where(b => b != bank);
        Set(option, new JsonArray([.. (isListed ? others.Append(bank) : others).Order().Select(b => (JsonNode)b)]));
    }

    private JsonNode? PartValue(NvramOption option, int part) => option.Kind == "numbers" ? Numbers(option)[part] : Value(option);

    /// <summary>The option's value with one of its numbers another.</summary>
    private JsonNode? With(NvramOption option, int part, JsonNode? value)
    {
        if (option.Kind != "numbers")
        {
            return value;
        }
        var all = new JsonArray([.. Numbers(option).Select(n => (JsonNode)n)]);
        all[part] = value?.DeepClone();
        return all;
    }

    private int IndexIn(IEnumerable<NvramChoice> picks, NvramOption option, int part)
    {
        var value = PartValue(option, part);
        return picks.ToList().FindIndex(p => JsonNode.DeepEquals(p.Value, value));
    }

    private static JsonObject? Tidy(JsonObject nvram)
    {
        foreach (var key in new[] { "configure", "bytes" }.Where(k => nvram[k] is JsonObject { Count: 0 }))
        {
            nvram.Remove(key);
        }
        return nvram.Count > 0 ? nvram : null;
    }

    private static long? Number(JsonNode? node) => node is JsonValue value && value.GetValueKind() == JsonValueKind.Number && long.TryParse(value.ToJsonString(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number) ? number : null;

    private static List<long> NumbersIn(NvramOption option, JsonNode? value)
    {
        var given = (value is JsonArray array ? array.ToList() : [value]).Select(n => Number(n) ?? 0).ToList();
        var count = option.Kind == "numbers" ? option.Numbers.Count : 1;
        return given.Count == count ? given : Enumerable.Repeat(given.FirstOrDefault(), count).ToList();
    }

    private static bool AreSame(NvramOption option, JsonNode? a, JsonNode? b) =>
        option.Kind == "numbers" ? NumbersIn(option, a).SequenceEqual(NumbersIn(option, b)) : JsonNode.DeepEquals(a, b);

    private JsonNode? Seed(NvramOption option) => seed[option.Key] ?? option.Default;
}
