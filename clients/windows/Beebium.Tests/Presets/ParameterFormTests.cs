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

/// <summary>An extension's parameters as a form over the draft: client specification 12.2.</summary>
public class ParameterFormTests
{
    private const string Config = "/extensions/0/config";

    private static (MachineDraft Draft, ParameterForm Form) Make(string name, string config = "{}") =>
        (Schemas.WithExtensions($$"""[{"name": "{{name}}", "config": {{config}}}]"""),
            new ParameterForm(Schemas.ModelB.Extension(name)!, Config, Schemas.ModelB));

    private static Control? Find(View view, string id) => view.Root.Group.Controls.FirstOrDefault(c => c.Id == id);

    private static View Show(ParameterForm form, MachineDraft draft, params PresetDiagnostic[] diagnostics) => form.View(draft, diagnostics);

    private static DispatchRequest Text(string id, string value) => new() { ControlId = id, StringValue = value };

    [Fact]
    public void A_number_is_written_as_one_and_what_is_not_is_left_to_the_server()
    {
        var (draft, form) = Make("scsi-hard-disc", """{"scsi-id": 0}""");
        var id = Find(Show(form, draft), "param:scsi-id")!.TextInput;
        Assert.Equal(("SCSI ID", "0", "0-7"), (id.Label, id.Value, id.Placeholder));
        form.Apply(Text("param:scsi-id", "3"), draft);
        Schemas.AssertJson("3", draft.Get(Config + "/scsi-id"));
        form.Apply(Text("param:scsi-id", "three"), draft);
        Schemas.AssertJson("\"three\"", draft.Get(Config + "/scsi-id"));
        form.Apply(Text("param:scsi-id", ""), draft);
        Assert.Null(draft.Get(Config + "/scsi-id"));
    }

    [Theory]
    [InlineData("scsi-hard-disc", "image", PathChooser.OpenFile)]
    [InlineData("file-printer", "path", PathChooser.SaveFile)]
    [InlineData("job-file-printer", "directory", PathChooser.Folder)]
    public void Browse_chooses_what_the_parameter_is(string extension, string key, PathChooser chooser)
    {
        var (draft, form) = Make(extension);
        Assert.NotNull(Find(Show(form, draft), "browse:" + key));
        var browse = form.Apply(new() { ControlId = "browse:" + key }, draft)!;
        Assert.Equal((key, chooser), (browse.Key, browse.Chooser));
        form.SetPath(draft, key, "chosen");
        Assert.Equal("chosen", draft.Text($"{Config}/{key}"));
    }

    [Fact]
    public void Serial_ports_and_the_servers_images_are_offered_beside_free_text()
    {
        var (draft, form) = Make("host-serial");
        form.SerialPorts = ["COM3", "COM4"];
        Assert.Equal(["COM3", "COM4"], Find(Show(form, draft), "param:path")!.EditableChoice.Options);
        var (copro, rom) = Make("acorn-65c02-coprocessor");
        Assert.Equal(["acorn-tube-6502_1_10.rom"], Find(Show(rom, copro), "param:rom")!.EditableChoice.Options);
    }

    [Fact]
    public void Of_a_group_one_is_chosen_and_the_others_cleared()
    {
        var (draft, form) = Make("acorn-rtc");
        var group = Find(Show(form, draft), "group:start")!.Choice;
        Assert.Equal(("Clock start", 3, "Host time", 2u), (group.Label, group.Options.Count, group.Options[2], group.SelectedIndex));
        Assert.Null(Find(Show(form, draft), "param:offset"));
        form.Apply(new() { ControlId = "group:start", IndexValue = 1 }, draft);
        Assert.NotNull(Find(Show(form, draft), "param:offset"));
        form.Apply(Text("param:offset", "-10y"), draft);
        form.Apply(new() { ControlId = "group:start", IndexValue = 2 }, draft);
        Assert.Equal("", draft.Text(Config + "/offset"));
        Assert.Null(Find(Show(form, draft), "param:offset"));
    }

    [Fact]
    public void A_parameter_excluded_by_another_says_so_and_cannot_be_edited()
    {
        var (draft, form) = Make("tcp-printer", """{"url": "socket://192.0.2.5:9100"}""");
        Assert.Equal("Not used while Printer URL is set", Find(Show(form, draft), "param:host")!.Label.SecondaryText);
        Assert.NotNull(Find(Show(form, draft), "param:url")!.TextInput);
    }

    [Fact]
    public void A_structured_list_is_edited_item_by_item_and_written_as_objects()
    {
        const string Parameters = "/econet/transport/parameters";
        var draft = Schemas.Draft("""{"econet": {"station": 254, "transport": {"name": "aun", "parameters": {}}}}""");
        var form = new ParameterForm(Schemas.ModelB.Extension("aun")!, Parameters, Schemas.ModelB);
        static DispatchRequest Event(EditableListEvent.Types.Kind kind, string item, params (string Key, string Value)[] fields)
        {
            var commit = new EditorCommit();
            commit.Fields.AddRange(fields.Select(f => new EditorFieldValue { FieldId = f.Key, StringValue = f.Value }));
            return new() { ControlId = "param:map", EditableListEvent = new() { Kind = kind, ItemId = item, Commit = commit } };
        }

        form.Apply(Event(EditableListEvent.Types.Kind.Add, "", ("net", "0"), ("station", "254"), ("host", "192.0.2.7"), ("port", "32768")), draft);
        form.Apply(Event(EditableListEvent.Types.Kind.Add, "", ("station", "many"), ("host", "h")), draft);
        Schemas.AssertJson("""[{"net": 0, "station": 254, "host": "192.0.2.7", "port": 32768}, {"station": "many", "host": "h"}]""",
            draft.Get(Parameters + "/map"));
        var list = Find(Show(form, draft, new PresetDiagnostic { Severity = "error", Path = Parameters + "/map/1/station", Message = "Not a station" }), "param:map")!.EditableList;
        Assert.Equal(("Peers", true, "0.254@192.0.2.7@32768"), (list.Title, list.CanAdd, list.Items[0].Primary));
        Assert.Equal(("", "Not a station", Indicator.Types.State.Error), (list.Items[0].Note, list.Items[1].Note, list.Items[1].State));
        Assert.Equal("192.0.2.7", list.Items[0].Editor.Group.Controls.Single(c => c.Id == "host").TextInput.Value);
        form.Apply(Event(EditableListEvent.Types.Kind.Edit, "0", ("station", "1"), ("host", "h")), draft);
        form.Apply(Event(EditableListEvent.Types.Kind.Remove, "1"), draft);
        Schemas.AssertJson("""[{"station": 1, "host": "h"}]""", draft.Get(Parameters + "/map"));
    }

    [Fact]
    public void The_servers_word_on_a_parameter_is_beneath_it()
    {
        var (draft, form) = Make("scsi-hard-disc");
        var view = Show(form, draft, new() { Severity = "error", Path = Config + "/scsi-id", Message = "Out of range" },
            new() { Severity = "error", Path = "/extensions/1/config/image", Message = "Another's" });
        Assert.Equal(("Out of range", Indicator.Types.State.Error),
            (Find(view, "diagnostic:scsi-id")!.Indicator.Text, Find(view, "diagnostic:scsi-id")!.Indicator.State));
        Assert.Null(Find(view, "diagnostic:image"));
    }

    [Fact]
    public void Choices_and_booleans_show_the_default_and_are_written_as_values()
    {
        var made = new SchemaExtension
        {
            Name = "made-up",
            Parameters =
            [
                new() { Key = "on", Label = "On", Type = "boolean", EffectiveDefault = "true" },
                new() { Key = "mode", Label = "Mode", Type = "string", EffectiveDefault = "slow", Choices = [new() { Value = "fast", Label = "Fast" }, new() { Value = "slow" }] },
            ],
        };
        var draft = Schemas.WithExtensions("""[{"name": "made-up"}]""");
        var form = new ParameterForm(made, Config, Schemas.ModelB);
        Assert.True(Find(Show(form, draft), "param:on")!.Toggle.Value);
        Assert.Equal(1u, Find(Show(form, draft), "param:mode")!.Choice.SelectedIndex);
        form.Apply(new() { ControlId = "param:on", BoolValue = false }, draft);
        form.Apply(new() { ControlId = "param:mode", IndexValue = 0 }, draft);
        Schemas.AssertJson("""{"on": false, "mode": "fast"}""", draft.Get(Config));
    }
}
