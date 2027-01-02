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


using System.Text.Json.Nodes;
using Beebium.Client.Presets;

namespace Beebium.Tests.Presets;

/// <summary>The Configuration section: a firmware's non-volatile options, from the schema (client specification 5.11).</summary>
public class NvramTests
{
    private static readonly NvramSection Master = NvramSection.From(Schemas.Master128Nvram)!, IntegraB = NvramSection.From(Schemas.IntegraB)!;

    private static NvramOption Option(NvramSection section, string key) => section.Options.Single(o => o.Key == key);

    private static NvramDraft On(MachineDraft draft, string seed = "{}") => new(draft, JsonNode.Parse(seed)!.AsObject());

    [Fact]
    public void Only_a_machine_with_such_memory_has_the_section()
    {
        Assert.Null(NvramSection.From(Schemas.ModelB));
        Assert.Equal("Configuration", Master.Label);
    }

    [Fact]
    public void The_options_are_the_schemas_in_its_order_but_for_one_another_key_owns()
    {
        Assert.Equal(["file", "lang", "unplug", "mode", "tv_position", "tv_interlace", "fdrive", "caps", "dir", "drive", "delay", "repeat", "ignore", "tube", "baud", "print", "loud", "tube_location", "scroll", "boot", "data", "fs", "ps"],
            Master.Options.Select(o => o.Key));
        Assert.All(Master.Options.Concat(IntegraB.Options), o => Assert.True(o.IsEditable && o.Label.Length > 0 && o.Description.Length > 0, o.Key));
    }

    [Fact]
    public void A_choice_is_shown_by_its_label_or_else_its_value()
    {
        Assert.Equal(["Hard disc", "Floppy disc"], Option(Master, "drive").Choices.Select(c => c.Title));
        Assert.Equal("hard", new NvramChoice { Value = "hard" }.Title);
        Assert.Equal(["alone", "with coprocessor"], Option(IntegraB, "lang").Numbers.Select(n => n.Title));
        Assert.Equal(["Alone", "With coprocessor"], Option(IntegraB, "lang").Numbers.Select(n => n.Caption));
    }

    [Fact]
    public void The_Econet_servers_come_last_each_a_network_and_a_station()
    {
        var servers = Master.Options.TakeLast(2).ToList();
        Assert.Equal(["File server", "Printer server"], servers.Select(o => o.Label));
        Assert.All(servers, o => Assert.Equal(["Network", "Station"], o.Numbers.Select(n => n.Caption)));
        Assert.All(servers, o => Assert.False(o.IsPicked));

        var draft = Schemas.Draft("{}");
        var nvram = On(draft);
        Assert.Equal([0, 254], nvram.Numbers(servers[0]));
        Assert.Equal([0, 235], nvram.Numbers(servers[1]));
        Assert.Null(nvram.Enter(servers[0], 1, "1"));
        Schemas.AssertJson("""{"configure": {"fs": [0, 1]}}""", draft.Get("/nvram"));
        Schemas.AssertJson("[255, 1]", nvram.Enter(servers[0], 0, "255"));
    }

    [Fact]
    public void An_option_of_a_kind_from_a_later_server_is_listed_and_not_edited()
    {
        var schema = PresetSchema.Parse("""
            {"sections": [{"type": "nvram", "label": "Configuration", "options": [
                {"key": "colour", "label": "Colour", "kind": "palette", "choices": {"odd": true}, "default": {"red": 1}},
                {"key": "boot", "label": "Auto-boot", "kind": "flag", "default": false}]}]}
            """)!;
        var options = NvramSection.From(schema)!.Options;
        Assert.Equal([("Colour", false), ("Auto-boot", true)], options.Select(o => (o.Label, o.IsEditable)));
    }

    [Fact]
    public void Only_what_differs_from_the_seed_is_written()
    {
        var draft = Schemas.Draft("""{"model": "master-128"}""");
        var nvram = On(draft, """{"boot": false, "drive": "floppy"}""");
        nvram.Set(Option(Master, "boot"), true);
        nvram.Set(Option(Master, "drive"), "hard");
        Schemas.AssertJson("""{"configure": {"boot": true, "drive": "hard"}}""", draft.Get("/nvram"));
        nvram.Set(Option(Master, "drive"), "floppy");
        Schemas.AssertJson("""{"configure": {"boot": true}}""", draft.Get("/nvram"));
        nvram.Set(Option(Master, "boot"), false);
        Assert.Null(draft.Get("/nvram"));
        Assert.False(draft.IsChanged(""));
    }

    [Fact]
    public void Whole_bytes_are_carried_through()
    {
        var draft = Schemas.Draft("""{"nvram": {"configure": {"boot": true}, "bytes": {"46": 255}}}""");
        On(draft).Set(Option(Master, "boot"), false);
        Schemas.AssertJson("""{"bytes": {"46": 255}}""", draft.Get("/nvram"));
    }

    [Fact]
    public void The_seed_of_the_machine_comes_before_the_schemas_default()
    {
        var (draft, tube) = (Schemas.Draft("{}"), Option(IntegraB, "tube"));
        Assert.False(On(draft).IsOn(tube));
        var fitted = On(draft, """{"tube": true}""");
        Assert.True(fitted.IsOn(tube));
        fitted.Set(tube, false);
        Schemas.AssertJson("""{"configure": {"tube": false}}""", draft.Get("/nvram"));
    }

    [Theory]
    [InlineData("3", "3", null)]
    [InlineData(" 128 ", "128", null)]
    [InlineData("", null, null)]
    [InlineData("  ", null, null)]
    [InlineData("9", null, "9")]
    [InlineData("-1", null, "-1")]
    [InlineData("99999999999999999999", null, "\"99999999999999999999\"")]
    [InlineData("x", null, "\"x\"")]
    public void A_typed_number_is_written_or_refused_or_if_blank_ignored(string text, string? written, string? refused)
    {
        var draft = Schemas.Draft("{}");
        var answer = On(draft).Enter(Option(Master, "mode"), 0, text);
        Assert.Equal(written, draft.Get("/nvram/configure/mode")?.ToJsonString());
        Assert.Equal(refused, answer?.ToJsonString());
    }

    [Fact]
    public void One_of_several_numbers_is_typed_and_all_are_written()
    {
        var (draft, lang) = (Schemas.Draft("{}"), Option(IntegraB, "lang"));
        var nvram = On(draft);
        Assert.Null(nvram.Enter(lang, 0, "4"));
        Schemas.AssertJson("""{"configure": {"lang": [4, 3]}}""", draft.Get("/nvram"));
        Schemas.AssertJson("[4, 16]", nvram.Enter(lang, 1, "16"));
        nvram.Enter(lang, 0, "3");
        Assert.Null(draft.Get("/nvram"));

        // One number stands for both.
        Assert.Equal([5, 5], On(Schemas.Draft("""{"nvram": {"configure": {"lang": 5}}}""")).Numbers(lang));
        var single = On(draft, """{"lang": 3}""");
        single.Enter(lang, 1, "4");
        single.Enter(lang, 1, "3");
        Assert.Null(draft.Get("/nvram"));
    }

    [Fact]
    public void A_number_with_named_values_is_picked_by_name_and_written_as_the_number()
    {
        var (draft, baud) = (Schemas.Draft("{}"), Option(Master, "baud"));
        var nvram = On(draft);
        Assert.Equal("1200 baud", Shown(nvram, baud));
        nvram.Pick(baud, 0, nvram.Picks(baud).ToList().FindIndex(p => p.Title == "9600 baud"));
        Schemas.AssertJson("""{"configure": {"baud": 7}}""", draft.Get("/nvram"));
        Assert.Equal("9600 baud", Shown(nvram, baud));
        nvram.Pick(baud, 0, 3);
        Assert.Null(draft.Get("/nvram"));

        Assert.Equal("1 line down", Shown(On(draft, """{"tv_position": -1}"""), Option(Master, "tv_position")));
        Assert.All(new[] { "baud", "print", "data", "tv_position" }, key => Assert.True(Option(Master, key).IsPicked, key));
        Assert.False(Option(Master, "mode").IsPicked);
    }

    [Fact]
    public void A_number_that_has_no_name_is_shown_as_the_number()
    {
        var (draft, baud) = (Schemas.Draft("""{"nvram": {"configure": {"baud": 12}}}"""), Option(Master, "baud"));
        var nvram = On(draft);
        Assert.Equal("12", Shown(nvram, baud));
        nvram.Pick(baud, 0, 0);
        Assert.Equal("75 baud", Shown(nvram, baud));
        Assert.Equal(baud.Values, nvram.Picks(baud));
    }

    private static string Shown(NvramDraft nvram, NvramOption option, int part = 0) => nvram.Picks(option, part)[nvram.PickIndex(option, part)].Title;

    private static readonly string[] Slots = [.. Enumerable.Range(0, 16).Select(n => n switch { 3 => "BBC BASIC 2", 4 => "Sideways RAM", 15 => "IBOS 1.26", _ => "Empty" })];

    [Fact]
    public void An_option_that_names_a_slot_is_picked_by_what_is_in_it_and_written_as_the_number()
    {
        var draft = Schemas.Draft("{}");
        var file = Option(Master, "file");
        var nvram = new NvramDraft(draft, [], Slots);
        Assert.Equal(16, nvram.Picks(file).Count);
        Assert.Equal("13: Empty", Shown(nvram, file));
        nvram.Pick(file, 0, 3);
        Schemas.AssertJson("""{"configure": {"file": 3}}""", draft.Get("/nvram"));
        Assert.Equal("3: BBC BASIC 2", Shown(nvram, file));
        Assert.All(new[] { Option(Master, "lang"), Option(IntegraB, "file") }, o => Assert.True(o.IsOfSlots, o.Key));
    }

    [Fact]
    public void Each_of_two_numbers_that_name_slots_is_picked()
    {
        var draft = Schemas.Draft("{}");
        var lang = Option(IntegraB, "lang");
        var nvram = new NvramDraft(draft, [], Slots);
        Assert.True(lang.IsPicked);
        nvram.Pick(lang, 1, 15);
        Schemas.AssertJson("""{"configure": {"lang": [3, 15]}}""", draft.Get("/nvram"));
        Assert.Equal(("3: BBC BASIC 2", "15: IBOS 1.26"), (Shown(nvram, lang), Shown(nvram, lang, 1)));
        nvram.Pick(lang, 1, 3);
        Assert.Null(draft.Get("/nvram"));
    }

    [Fact]
    public void A_slot_is_labelled_by_its_number_and_by_what_is_in_it_when_that_is_known()
    {
        Assert.Equal("4: Sideways RAM", new NvramDraft(Schemas.Draft("{}"), [], Slots).SlotLabel(4));
        Assert.Equal("4", On(Schemas.Draft("{}")).SlotLabel(4));
    }

    [Fact]
    public void A_bank_is_unplugged_and_put_back()
    {
        var (draft, unplug) = (Schemas.Draft("{}"), Option(Master, "unplug"));
        var nvram = On(draft);
        Assert.Equal(Enumerable.Range(0, 16), unplug.Banks);
        nvram.SetBank(unplug, 9, isListed: true);
        nvram.SetBank(unplug, 4, isListed: true);
        Schemas.AssertJson("""{"configure": {"unplug": [4, 9]}}""", draft.Get("/nvram"));
        Assert.Equal([4, 9], nvram.ListedBanks(unplug));
        nvram.SetBank(unplug, 9, isListed: false);
        nvram.SetBank(unplug, 4, isListed: false);
        Assert.Null(draft.Get("/nvram"));
    }

    [Fact]
    public void A_number_can_be_none_and_be_a_number_again()
    {
        var (draft, ignore) = (Schemas.Draft("{}"), Option(Master, "ignore"));
        var nvram = On(draft, """{"ignore": "none"}""");
        Assert.True(nvram.IsNone(ignore));
        nvram.SetNone(ignore, false);
        Schemas.AssertJson("""{"configure": {"ignore": 10}}""", draft.Get("/nvram"));
        Assert.Equal([10], nvram.Numbers(ignore));
        nvram.SetNone(ignore, true);
        Assert.Null(draft.Get("/nvram"));
    }
}
