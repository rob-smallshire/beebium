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
using Beebium.Client.Servers;

namespace Beebium.Tests.Presets;

public class SectionTests
{
    private static MachineDraft Draft(string json) => new(JsonNode.Parse(json)!.AsObject());

    [Fact]
    public void A_section_is_offered_where_the_model_has_what_it_edits()
    {
        Assert.Equal(["Storage", "Memory", "Peripherals", "Keyboard", "Processor", "Network"], DraftSection.For(Schemas.ModelB).Select(s => s.Title));
        Assert.DoesNotContain("Keyboard", DraftSection.For(Schemas.Master128).Select(s => s.Title));
    }

    [Fact]
    public void Configuration_stands_where_the_keyboard_links_do()
    {
        Assert.Equal(["Storage", "Memory", "Configuration", "Processor", "Network"], DraftSection.For(Schemas.Master128Nvram).Select(s => s.Title).Where(t => t != "Peripherals"));
        Assert.Contains("Configuration", DraftSection.For(Schemas.IntegraB).Select(s => s.Title));
        Assert.DoesNotContain("Keyboard", DraftSection.For(Schemas.IntegraB).Select(s => s.Title));
        var section = DraftSection.For(Schemas.Master128Nvram).Single(s => s.Kind == SectionKind.Configuration);
        var draft = Draft("""{"model": "master-128"}""");
        Assert.True(section.Holds(new PresetDiagnostic { Severity = "warning", Path = "/nvram/bytes/10" }, draft));
        draft.Set("/nvram/configure/boot", true);
        Assert.True(section.IsChanged(draft));
    }

    [Theory]
    [InlineData("/storage/fdc_socket", "Storage")]
    [InlineData("/mos_image_uri", "Memory")]
    [InlineData("/sideways_bank/slots/2", "Memory")]
    [InlineData("/startup/links", "Keyboard")]
    [InlineData("/speed", "Processor")]
    [InlineData("/econet/station", "Network")]
    [InlineData("/extensions/0/config/id", "Processor")]
    [InlineData("/extensions/1", "Storage")]
    [InlineData("/extensions/2/config/x", "Peripherals")]
    [InlineData("/name", null)]
    public void What_is_wrong_is_shown_in_the_section_it_is_edited_in(string path, string? title)
    {
        var draft = Draft("""{"extensions": [{"name": "acorn-65c02-coprocessor"}, {"name": "scsi-hard-disc"}, {"name": "rtc"}]}""");
        var sections = DraftSection.For(Schemas.ModelB);
        Assert.Equal(title, sections.FirstOrDefault(s => s.Holds(new PresetDiagnostic { Severity = "error", Path = path }, draft))?.Title);
    }

    [Fact]
    public void An_extension_changed_marks_the_section_it_is_in_alone()
    {
        var draft = Draft("""{"speed": 1.0, "extensions": []}""");
        draft.Set("/extensions", JsonNode.Parse("""[{"name": "acorn-65c02-coprocessor"}]"""));
        Assert.Equal(["Processor"], DraftSection.For(Schemas.ModelB).Where(s => s.IsChanged(draft)).Select(s => s.Title));
        draft.Revert("/extensions");
        draft.Set("/speed", 2.0);
        Assert.Equal(["Processor"], DraftSection.For(Schemas.ModelB).Where(s => s.IsChanged(draft)).Select(s => s.Title));
    }

    [Theory]
    [InlineData("file:///home/me/my%20discs/a.ssd", "/home/me/my discs/a.ssd")]
    [InlineData("elite.ssd", "elite.ssd")]
    [InlineData("", "")]
    public void An_image_is_shown_as_a_path_or_a_name(string uri, string path) => Assert.Equal(path, ImageUri.ToPath(uri));

    [Fact]
    public void A_path_is_written_as_a_URI_and_a_name_as_it_is()
    {
        var filepath = Path.Combine(Path.GetTempPath(), "my discs #1", "a.ssd");
        Assert.StartsWith("file:///", ImageUri.From(filepath));
        Assert.Equal(filepath, ImageUri.ToPath(ImageUri.From(filepath)!));
        Assert.Equal("elite", ImageUri.From(" elite "));
        Assert.Null(ImageUri.From("  "));
    }
}
