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

using System.Text.Json.Nodes;
using Beebium.Client.Presets;

namespace Beebium.Tests.Presets;

/// <summary>The machine draft: client specification 5.2.</summary>
public class MachineDraftTests
{
    private const string Resolved = """
        {"name": "Model B", "model": "model-b", "description": null, "speed": 1.0,
         "storage": {"floppy_drives": [{"drive": 0, "image_uri": null}, {"drive": 1, "image_uri": null}]},
         "econet": null, "extensions": [{"name": "acorn-65c02-coprocessor"}, {"name": "acorn-rtc"}],
         "future_key": {"kept": true}}
        """;

    private readonly MachineDraft _draft = Schemas.Draft(Resolved);

    [Fact]
    public void An_untouched_draft_is_unchanged_and_written_whole_with_its_nulls_and_unknown_keys()
    {
        Assert.False(_draft.IsChanged(""));
        Schemas.AssertJson(Resolved, JsonNode.Parse(_draft.Serialise()));
        Assert.EndsWith("}\n", _draft.Serialise(), StringComparison.Ordinal);
    }

    [Fact]
    public void An_edit_changes_its_own_section_only_and_can_be_put_back()
    {
        var edits = 0;
        _draft.Edited += () => edits++;
        _draft.Set("/storage/floppy_drives/1/image_uri", "elite.ssd");
        Assert.True(_draft.IsChanged("/storage"));
        Assert.False(_draft.IsChanged("/extensions"));
        Assert.Equal("elite.ssd", _draft.Text("/storage/floppy_drives/1/image_uri"));
        _draft.Set("/storage/floppy_drives/1/image_uri", null);
        Assert.False(_draft.IsChanged("/storage"));

        _draft.Set("/speed", 4.0);
        Assert.True(_draft.IsChanged("/speed"));
        _draft.Revert("/speed");
        Assert.False(_draft.IsChanged(""));
        Assert.Equal(4, edits);
    }

    [Fact]
    public void A_value_equal_to_the_default_is_written_explicitly()
    {
        _draft.Set("/econet/station", 254);
        _draft.Set("/econet/transport", "aun");
        Schemas.AssertJson("""{"station": 254, "transport": "aun"}""", _draft.Get("/econet"));
        _draft.Set("/speed", 1);
        Assert.False(_draft.IsChanged("/speed"));
        Assert.Equal("1", _draft.Get("/speed")!.ToJsonString());
    }

    [Fact]
    public void Null_and_absent_are_the_same()
    {
        _draft.Set("/econet/station", null);
        Assert.False(_draft.IsChanged("/econet"));
        _draft.Set("/storage/floppy_drives/0/tracks", null);
        Assert.False(_draft.IsChanged(""));
        Assert.Null(_draft.Get("/no/such/path"));
    }

    [Fact]
    public void Some_of_an_array_can_be_judged_alone()
    {
        static bool IsCoprocessor(JsonNode item) => item["name"]!.GetValue<string>().EndsWith("coprocessor", StringComparison.Ordinal);
        _draft.Set("/extensions", JsonNode.Parse("""[{"name": "acorn-rtc"}, {"name": "acorn-65c102-coprocessor"}]"""));
        Assert.True(_draft.IsChangedWhere("/extensions", IsCoprocessor));
        Assert.False(_draft.IsChangedWhere("/extensions", item => !IsCoprocessor(item)));
    }
}
