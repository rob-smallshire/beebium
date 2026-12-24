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
using Beebium.Client.Servers;

namespace Beebium.Client.Presets;

public enum PathChooser { OpenFile, SaveFile, Folder }

/// <summary>A path the user is to choose.</summary>
/// <param name="Key">What it is for, which is also what the file dialog remembers its folder by.</param>
public sealed record PathRequest(string Key, string Label, string Current, PathChooser Chooser);

/// <summary>
/// An extension's parameters as a form over the draft (client specification
/// 12.2). The form is the view a running extension sends for its own, and is
/// drawn and answered in the same way, but the draft holds its values.
/// </summary>
/// <param name="pointer">Where in the draft the parameters are.</param>
public sealed class ParameterForm(SchemaExtension extension, string pointer, PresetSchema schema)
{
    private const string Param = "param:", Browse = "browse:", Group = "group:", Diagnostic = "diagnostic:";
    // The member chosen of each group while it has no value yet.
    private readonly Dictionary<string, string> _chosen = [];

    /// <summary>This computer's, offered where a parameter names one.</summary>
    public IReadOnlyList<string> SerialPorts { get; set; } = [];

    public View View(MachineDraft draft, IReadOnlyList<PresetDiagnostic> diagnostics)
    {
        var root = new Group();
        var shown = new HashSet<string>();
        foreach (var parameter in extension.Parameters)
        {
            if (extension.Groups.FirstOrDefault(g => g.Parameters.Contains(parameter.Key)) is not { } group)
            {
                Add(root, parameter, draft, diagnostics);
            }
            else if (shown.Add(group.Key))
            {
                AddGroup(root, group, draft, diagnostics);
            }
        }
        return new() { ExtensionId = extension.Name, Root = new() { Id = "parameters", Group = root } };
    }

    /// <summary>Puts what the user did into the draft, or answers with the path to ask for.</summary>
    public PathRequest? Apply(DispatchRequest request, MachineDraft draft)
    {
        var (kind, key) = Split(request.ControlId);
        if (kind == Group && extension.Groups.FirstOrDefault(g => g.Key == key) is { } group)
        {
            Choose(group, (int)request.IndexValue, draft);
            return null;
        }
        if (extension.Parameters.FirstOrDefault(p => p.Key == key) is not { } parameter)
        {
            return null;
        }
        if (kind == Browse)
        {
            return new(key, parameter.Label, draft.Text(At(key)), parameter.Type == "dirpath" ? PathChooser.Folder
                : parameter.Access == "write" ? PathChooser.SaveFile : PathChooser.OpenFile);
        }
        switch (request.PayloadCase)
        {
            case DispatchRequest.PayloadOneofCase.BoolValue:
                draft.Set(At(key), request.BoolValue);
                break;
            case DispatchRequest.PayloadOneofCase.IndexValue when request.IndexValue < parameter.Choices.Count:
                draft.Set(At(key), parameter.Choices[(int)request.IndexValue].Value);
                break;
            case DispatchRequest.PayloadOneofCase.StringValue:
                draft.Set(At(key), Typed(parameter, request.StringValue));
                break;
            case DispatchRequest.PayloadOneofCase.EditableListEvent:
                EditList(parameter, request.EditableListEvent, draft);
                break;
        }
        return null;
    }

    public void SetPath(MachineDraft draft, string key, string path) => draft.Set(At(key), path);

    private static (string Kind, string Key) Split(string id) => id.IndexOf(':', StringComparison.Ordinal) is >= 0 and var colon
        ? (id[..(colon + 1)], id[(colon + 1)..]) : ("", id);

    private static JsonNode? Typed(SchemaParameter parameter, string text) => parameter.Type != "integer" ? text
        // Emptied, the server's default holds. Not a number, the server says so.
        : text.Length == 0 ? null
        : long.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number) ? number : text;

    private string At(string key) => $"{pointer}/{MachineDraft.Escape(key)}";

    private bool IsGiven(MachineDraft draft, string key) => draft.Get(At(key)) switch
    {
        JsonArray array => array.Count > 0,
        var value => MachineDraft.TextOf(value).Length > 0,
    };

    private string LabelOf(string key) => extension.Parameters.FirstOrDefault(p => p.Key == key) is { Label.Length: > 0 } p ? p.Label : key;

    private void Choose(SchemaParameterGroup group, int index, MachineDraft draft)
    {
        _chosen.Remove(group.Key);
        if (index < group.Parameters.Count)
        {
            _chosen[group.Key] = group.Parameters[index];
        }
        foreach (var other in group.Parameters.Where((key, i) => i != index && IsGiven(draft, key)))
        {
            draft.Set(At(other), "");
        }
    }

    private void AddGroup(Group root, SchemaParameterGroup group, MachineDraft draft, IReadOnlyList<PresetDiagnostic> diagnostics)
    {
        var chosen = group.Parameters.FirstOrDefault(key => IsGiven(draft, key)) ?? _chosen.GetValueOrDefault(group.Key);
        var index = chosen is null ? group.Parameters.Count : group.Parameters.ToList().IndexOf(chosen);
        var choice = new Choice { Label = group.Label, SelectedIndex = (uint)index };
        choice.Options.AddRange(group.Parameters.Select(LabelOf));
        choice.Options.Add(group.None is { Label.Length: > 0 } none ? none.Label : "None");
        root.Controls.Add(new Control { Id = Group + group.Key, Tooltip = group.Description, Choice = choice });
        if (extension.Parameters.FirstOrDefault(p => p.Key == chosen) is { } parameter)
        {
            Add(root, parameter, draft, diagnostics);
        }
    }

    private void Add(Group root, SchemaParameter parameter, MachineDraft draft, IReadOnlyList<PresetDiagnostic> diagnostics)
    {
        var control = new Control { Id = Param + parameter.Key, Tooltip = parameter.Description };
        root.Controls.Add(control);
        if (parameter.Excludes.FirstOrDefault(key => IsGiven(draft, key)) is { } other)
        {
            control.Label = new() { Text = parameter.Label, SecondaryText = $"Not used while {LabelOf(other)} is set" };
            return;
        }
        var value = draft.Get(At(parameter.Key));
        var text = MachineDraft.TextOf(value);
        if (parameter.IsList)
        {
            control.EditableList = List(parameter, value as JsonArray, diagnostics);
        }
        else if (parameter.Choices.Count > 0)
        {
            var now = text.Length > 0 ? text : parameter.EffectiveDefault;
            control.Choice = new() { Label = parameter.Label, SelectedIndex = (uint)Math.Max(0, parameter.Choices.ToList().FindIndex(c => c.Value == now)) };
            control.Choice.Options.AddRange(parameter.Choices.Select(c => c.Label.Length > 0 ? c.Label : c.Value));
        }
        else if (parameter.Type == "boolean")
        {
            control.Toggle = new() { Label = parameter.Label, Value = (text.Length > 0 ? text : parameter.EffectiveDefault) == "true" };
        }
        else if (parameter.ChoicesFrom == "serial-ports" || parameter.Bundled.Length > 0)
        {
            control.EditableChoice = new() { Label = parameter.Label, Value = text, Placeholder = parameter.EffectiveDefault };
            control.EditableChoice.Options.AddRange(parameter.Bundled.Length > 0
                ? schema.BundledImages(parameter.Bundled, extension.Name).Select(i => i.Image) : SerialPorts);
        }
        else
        {
            control.TextInput = new()
            {
                Label = parameter.Label, Value = text, Help = parameter.Description,
                Placeholder = Range(parameter.Min, parameter.Max) ?? parameter.EffectiveDefault,
            };
        }
        if (parameter.Type is "filepath" or "dirpath")
        {
            root.Controls.Add(new Control { Id = Browse + parameter.Key, Button = new() { Label = "Browse...", Enabled = true } });
        }
        foreach (var diagnostic in diagnostics.Where(d => parameter.IsList ? d.Path == At(parameter.Key) : d.IsAt(At(parameter.Key))))
        {
            root.Controls.Add(new Control { Id = Diagnostic + parameter.Key, Indicator = new() { State = StateOf(diagnostic), Text = diagnostic.Message } });
        }
    }

    private static string? Range(long? min, long? max) => min is null || max is null ? null : $"{min}-{max}";

    private static Indicator.Types.State StateOf(PresetDiagnostic diagnostic) =>
        diagnostic.IsError ? Indicator.Types.State.Error : Indicator.Types.State.Warn;

    private EditableList List(SchemaParameter parameter, JsonArray? items, IReadOnlyList<PresetDiagnostic> diagnostics)
    {
        var list = new EditableList { Title = parameter.Label, Help = parameter.Description, CanAdd = true, AddEditor = Editor(parameter, []), EmptyText = "None" };
        for (var i = 0; i < (items?.Count ?? 0); i++)
        {
            var values = items![i] is JsonObject item && parameter.Fields.Count > 0 ? ListItemFormat.ToValues(parameter.Fields, item)
                : new() { ["value"] = MachineDraft.TextOf(items[i]) };
            var row = new EditableListItem
            {
                Id = i.ToString(CultureInfo.InvariantCulture), Editable = true, Removable = true, Editor = Editor(parameter, values),
                Primary = values.TryGetValue("value", out var text) ? text : ListItemFormat.Line(parameter.ItemFormat, values),
            };
            if (diagnostics.FirstOrDefault(d => d.IsAt($"{At(parameter.Key)}/{row.Id}")) is { } diagnostic)
            {
                (row.Note, row.State) = (diagnostic.Message, StateOf(diagnostic));
            }
            list.Items.Add(row);
        }
        return list;
    }

    private static Control Editor(SchemaParameter parameter, Dictionary<string, string> values)
    {
        var fields = new Group();
        fields.Controls.AddRange(parameter.Fields.Count == 0
            ? [new Control { Id = "value", TextInput = new() { Label = parameter.Label, Value = values.GetValueOrDefault("value") ?? "" } }]
            : parameter.Fields.Select(f => new Control
            {
                Id = f.Key,
                TextInput = new() { Label = f.Label, Help = f.Description, Value = values.GetValueOrDefault(f.Key) ?? "", Placeholder = Range(f.Min, f.Max) ?? f.Default },
            }));
        return new() { Id = $"{Param}{parameter.Key}:editor", Group = fields };
    }

    private void EditList(SchemaParameter parameter, EditableListEvent change, MachineDraft draft)
    {
        var list = draft.ArrayAt(At(parameter.Key));
        var values = change.Commit?.Fields.ToDictionary(f => f.FieldId, f => f.StringValue) ?? [];
        JsonNode Item() => parameter.Fields.Count > 0 ? ListItemFormat.ToObject(parameter.Fields, values) : values.GetValueOrDefault("value") ?? "";
        var hasItem = int.TryParse(change.ItemId, NumberStyles.None, CultureInfo.InvariantCulture, out var index) && index < list.Count;
        switch (change.Kind)
        {
            case EditableListEvent.Types.Kind.Add:
                list.Add(Item());
                break;
            case EditableListEvent.Types.Kind.Edit when hasItem:
                list[index] = Item();
                break;
            case EditableListEvent.Types.Kind.Remove when hasItem:
                list.RemoveAt(index);
                break;
            default:
                return;
        }
        draft.Set(At(parameter.Key), list);
    }
}
