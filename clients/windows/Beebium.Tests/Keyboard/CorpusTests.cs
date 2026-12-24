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
using Beebium.Client.Keyboard;

namespace Beebium.Tests.Keyboard;

/// <summary>The shared conformance corpus (tests/assets/keyboard-mappings), run as this client.</summary>
public sealed class CorpusTests
{
    private static readonly string Dirpath = Path.Combine(AppContext.BaseDirectory, "keyboard-mappings");
    private static readonly JsonElement Rules = JsonDocument.Parse(File.ReadAllText(Path.Combine(Dirpath, "rules.json"))).RootElement;

    /// <summary>The cases that are any client's or this one's.</summary>
    public static TheoryData<string> CaseIds()
    {
        var ids = new TheoryData<string>();
        foreach (var test in Rules.GetProperty("cases").EnumerateArray())
        {
            if (!test.GetProperty("event").TryGetProperty("platform", out var platform) || platform.GetString() == "windows")
            {
                ids.Add(test.GetProperty("id").GetString()!);
            }
        }
        return ids;
    }

    [Theory]
    [MemberData(nameof(CaseIds))]
    public void Resolves_as_every_client_must(string id)
    {
        var test = Rules.GetProperty("cases").EnumerateArray().Single(c => c.GetProperty("id").GetString() == id);
        var input = test.GetProperty("event");
        var modifiers = HostModifiers.None;
        if (input.TryGetProperty("modifiers", out var names))
        {
            modifiers = names.EnumerateArray().Aggregate(modifiers, (all, name) => all | Enum.Parse<HostModifiers>(name.GetString()!));
        }
        var native = input.TryGetProperty("native", out var nativeCode) ? nativeCode.GetProperty("scanCode").GetUInt32() : 0;
        var key = new HostKey(Text(input, "code"), native, modifiers, Text(input, "text") ?? "");

        var resolved = KeyResolver.Resolve(MappingFor(test.GetProperty("mapping").GetString()!), CatalogueFor(Text(test, "catalogue")), key);

        var expected = test.GetProperty("expect");
        if (expected.TryGetProperty("ignored", out _))
        {
            Assert.True(resolved is null or { Role: KeyRole.SwitchedOff }, $"{id}: {resolved}");
        }
        else if (expected.TryGetProperty("break", out _))
        {
            Assert.Equal(KeyRole.Break, resolved?.Role);
        }
        else
        {
            Assert.NotNull(resolved);
            Assert.Equal(expected.GetProperty("ik").GetUInt32(), resolved.Value.IkNumber);
            Assert.Equal(expected.GetProperty("shift").GetBoolean(), resolved.Value.NeedsShift);
            Assert.Equal(expected.GetProperty("ctrl").GetBoolean(), resolved.Value.NeedsCtrl);
        }
    }

    [Fact]
    public void The_six_built_ins_are_the_corpus_files()
    {
        Assert.Equal(6, BuiltInMappings.All.Count);
        for (var i = 0; i < BuiltInMappings.Names.Count; i++)
        {
            var name = BuiltInMappings.Names[i];
            Assert.Equal(File.ReadAllText(Path.Combine(Dirpath, $"{name}.json")), BuiltInMappings.ReadJson(name));
            Assert.Equal(name, BuiltInMappings.All[i].Name);
        }
        Assert.Equal("00000000-0000-0000-0000-000000000001", BuiltInMappings.Logical.Id);
    }

    private static string? Text(JsonElement source, string name) =>
        source.TryGetProperty(name, out var value) ? value.GetString() : null;

    private static MappingFile MappingFor(string name) => name.EndsWith(".json", StringComparison.Ordinal)
        ? MappingFile.Parse(File.ReadAllText(Path.Combine(Dirpath, name)))
        : MappingFile.Parse(Rules.GetProperty("mappings").GetProperty(name));

    private static BbcKeyTable CatalogueFor(string? name)
    {
        var rows = Rules.GetProperty("catalogue").GetProperty("entries").EnumerateArray();
        var all = name is null ? rows.ToList()
            : rows.Concat(Rules.GetProperty("catalogues").GetProperty(name).GetProperty("adds").EnumerateArray()).ToList();
        return new BbcKeyTable(all.Select(r => new BbcKeyEntry(r.GetProperty("character").GetString()!,
            r.GetProperty("ik").GetUInt32(), r.GetProperty("needsShift").GetBoolean(), r.GetProperty("name").GetString()!)));
    }
}
