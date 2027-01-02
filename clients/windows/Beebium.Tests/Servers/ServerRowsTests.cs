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

using Beebium.Client.Servers;

namespace Beebium.Tests.Servers;

/// <summary>The rows the server's commands print, as it prints them.</summary>
public class ServerRowsTests
{
    private const string Presets = """
        {"id":"master-128-65c102-copro","name":"Master 128, internal 65C102 Copro (4 MHz)","source":"system","model":"master-128","description":"Hi-BASIC 4.01","release_date":"1986","filepath":"p","thumbnail":true,"facets":{"model":"Master 128","coprocessor":"65C102","disc_controller":"1770","network":"None","storage":["Floppy","Cassette"],"peripherals":[]},"keywords":["BBC","Micro","6502"]}
        {"id":"model-b-10","name":"Model B 10","source":"user","model":"model-b","facets":{"model":"Model B","peripherals":["Music 5000"]},"thumbnail":false}

        a line that is not JSON
        {"id":"model-b-9","name":"Model B 9","source":"system","model":"model-b","release_date":"1981-12"}
        {"id":"model-b-2","name":"model b 2","source":"system","model":"model-b","release_date":"1981-12"}
        """;

    [Fact]
    public void A_preset_row_is_read_whole()
    {
        var preset = PresetListing.Parse(Presets)[0];
        Assert.Equal(("master-128-65c102-copro", "master-128", "Hi-BASIC 4.01", true, true),
            (preset.Id, preset.Model, preset.Description, preset.HasThumbnail, preset.IsBuiltIn));
        Assert.Equal(["Master 128", "65C102", "1770", "None", "Floppy", "Cassette"], preset.FacetValues);
    }

    private static PresetListing Listing(string name, bool isBase = false, string source = "system", string id = "") =>
        PresetListing.Parse($$"""{"id":"{{(id.Length > 0 ? id : name)}}","name":"{{name}}","source":"{{source}}","model":"model-b"{{(isBase ? ",\"base\":true" : "")}}}""").Single();

    private static readonly PresetListing[] Unsorted =
    [
        Listing("Station 81", source: "user"), Listing("Model B+ 128K", isBase: true), Listing("Model B, Station 81"), Listing("station 9", isBase: true, source: "user"),
        Listing("master 128", isBase: true), Listing("Model B, station 80"), Listing("Station 80", source: "user"), Listing("Model B+ 64K", isBase: true),
        Listing("Acorn User"), Listing("Model B", isBase: true),
    ];

    [Fact]
    public void Base_machines_come_first_then_the_other_built_ins_then_the_users_each_by_name_as_a_person_reads_it() =>
        Assert.Equal(["master 128", "Model B", "Model B+ 64K", "Model B+ 128K", "Acorn User", "Model B, station 80", "Model B, Station 81", "station 9", "Station 80", "Station 81"],
            PresetListing.InCatalogueOrder(Unsorted).Select(p => p.Name));

    [Fact]
    public void Presets_of_one_name_keep_an_order_of_their_own()
    {
        PresetListing[] twins = [Listing("Same", id: "b"), Listing("Same", id: "a")];
        Assert.Equal(["a", "b"], PresetListing.InCatalogueOrder(twins).Select(p => p.Id));
    }

    [Fact]
    public void A_group_is_in_parts_and_has_none_that_are_empty()
    {
        var groups = PresetGroup.Of(PresetListing.InCatalogueOrder(Unsorted));
        Assert.Equal([("Built In", "4 3"), ("Your Presets", "3")], groups.Select(g => (g.Title, string.Join(' ', g.Parts.Select(p => p.Count)))));
        // From a server that marks none, and a search that finds none of some.
        Assert.Equal([1], Assert.Single(PresetGroup.Of([Listing("Model B")])).Parts.Select(p => p.Count));
        Assert.Empty(PresetGroup.Of([]));
    }

    [Theory]
    [InlineData("", 4)]
    [InlineData("  ", 4)]
    [InlineData("master copro", 1)]
    [InlineData("6502 COPRO", 1)]     // a keyword and the name
    [InlineData("floppy 1770", 1)]    // facet values
    [InlineData("music", 1)]
    [InlineData("hi-basic", 1)]       // the description
    [InlineData("master music", 0)]   // every word must match
    public void Every_word_of_a_search_must_match_somewhere(string query, int count) =>
        Assert.Equal(count, PresetListing.Parse(Presets).Count(p => p.Matches(query)));

    [Fact]
    public void A_machine_is_running_when_its_lock_is_held_even_by_a_process_with_no_name()
    {
        const string Row = """{"machine_dirpath":"d","name":"T","uuid":"u","model":"model-b","model_name":"BBC Model B","created":"2026-12-24T13:44:10Z"LOCK}""";
        var idle = SavedMachine.Parse(Row.Replace("LOCK", "", StringComparison.Ordinal))!;
        Assert.Equal(("d", "T", "BBC Model B", false), (idle.MachineDirpath, idle.Name, idle.ModelName, idle.IsRunning));
        Assert.True(SavedMachine.Parse(Row.Replace("LOCK", ",\"locked_by_pid\":12", StringComparison.Ordinal))!.IsRunning);
        Assert.True(SavedMachine.Parse(Row.Replace("LOCK", ",\"locked_by_pid\":null", StringComparison.Ordinal))!.IsRunning);
        Assert.Null(SavedMachine.Parse("Error: no machine.json"));
    }

    [Fact]
    public void Library_ROMs_divide_into_the_offered_and_those_that_could_fit()
    {
        var roms = LibraryRom.Parse("""
            {"id":"a","title":"View","kind":"rom","usable":true,"could_fit":false,"socket":"sideways","parts":0,"origin":"builtin"}
            {"id":"b","title":"AMX Design","kind":"rom","usable":false,"reason":"Needs the AMX Mouse fitted.","could_fit":true,"socket":"sideways","parts":0,"origin":"builtin"}
            {"id":"c","title":"Another model's","kind":"rom","usable":false,"could_fit":false,"socket":"sideways","parts":0,"origin":"builtin"}
            {"id":"d","title":"Logo","kind":"rom","usable":true,"socket":"sideways","parts":2,"origin":"builtin"}
            {"id":"e","title":"Preset's own","kind":"rom","usable":true,"socket":"sideways","parts":0,"origin":"preset"}
            {"id":"m","title":"MOS","kind":"rom","usable":true,"socket":"mos","parts":0,"origin":"builtin"}
            """);
        Assert.Equal(["e", "d", "a"], LibraryRom.Offered(roms, "sideways").Select(r => r.Id));
        Assert.Equal(["b"], LibraryRom.Withheld(roms, "sideways").Select(r => r.Id));
        Assert.Equal((2, 1), (roms.Single(r => r.Id == "d").PartCount, roms.Single(r => r.Id == "a").PartCount));
        Assert.Equal("1 more needs hardware not yet fitted...", LibraryRom.WithheldLine(1));
        Assert.Equal("3 more need hardware not yet fitted...", LibraryRom.WithheldLine(3));
    }

    [Fact]
    public void A_resolution_is_blocked_by_errors_and_not_by_warnings()
    {
        const string Diagnostic = """{"preset":{"model":"model-b"},"diagnostics":[{"severity":"SEVERITY","path":"/speed","location":"Speed","message":"No."}]}""";
        var warned = PresetResolution.Parse(Diagnostic.Replace("SEVERITY", "warning", StringComparison.Ordinal))!;
        Assert.False(warned.IsBlocked);
        Assert.Equal(("/speed", "Speed", "No."), (warned.Diagnostics[0].Path, warned.Diagnostics[0].Location, warned.Diagnostics[0].Message));
        Assert.True(PresetResolution.Parse(Diagnostic.Replace("SEVERITY", "error", StringComparison.Ordinal))!.IsBlocked);
        Assert.True(PresetResolution.Parse("""{"preset":null,"diagnostics":[]}""")!.IsBlocked);
        Assert.Null(PresetResolution.Parse("Error: no such file"));
    }

    [Fact]
    public void A_ROM_unknown_to_the_server_has_no_title()
    {
        Assert.Equal("Acorn MOS 1.20", RomDescription.Parse("""{"recognised":true,"title":"Acorn MOS 1.20","version":"","kinds":["os"]}""")!.DisplayTitle);
        Assert.Equal("BASIC 2", RomDescription.Parse("""{"recognised":true,"title":"BASIC","version":"2"}""")!.DisplayTitle);
        Assert.Equal("", RomDescription.Parse("""{"recognised":false,"title":"x"}""")!.DisplayTitle);
    }
}
