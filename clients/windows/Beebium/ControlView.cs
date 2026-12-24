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

using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>
/// Draws a view made of the extension protocol's controls (client
/// specification 12.2) and tells of what the user does to it: the parameters
/// of an extension in a machine being made, or the panel of one that runs.
/// A new view changes the controls there are, so that an edit under way and
/// the focus outlast it. A control shows its owner's value, not the click.
/// </summary>
internal sealed partial class ControlView : StackPanel
{
    private readonly Dictionary<(string Id, Control.ControlOneofCase Type), Node> _nodes = [];
    private readonly HashSet<Node> _shown = [];
    private View _view = new();

    /// <summary>What the user did, addressed to the view last shown.</summary>
    public event Action<DispatchRequest>? Acted;

    /// <summary>Whether the paths in the view are this computer's, to be shown in Explorer.</summary>
    public bool ArePathsLocal { get; set; } = true;

    public void Show(View view)
    {
        _view = view;
        _shown.Clear();
        SetChildren(this, view.Root is null ? new List<Node>() : new List<Node> { NodeFor(view.Root) });
        foreach (var gone in _nodes.Where(n => !_shown.Contains(n.Value)).Select(n => n.Key).ToList())
        {
            _nodes.Remove(gone);
        }
    }

    private void Act(string id, Action<DispatchRequest> fill)
    {
        // The text typed is committed before what is done with it.
        CommitBox.CommitFocused(XamlRoot);
        var request = new DispatchRequest { ExtensionId = _view.ExtensionId, ControlId = id, ViewRevision = _view.ViewRevision };
        fill(request);
        Acted?.Invoke(request);
    }

    private Node NodeFor(Control control)
    {
        var key = (control.Id, control.ControlCase);
        if (!_nodes.TryGetValue(key, out var node))
        {
            node = _nodes[key] = control.ControlCase switch
            {
                Control.ControlOneofCase.Label => new LabelNode(),
                Control.ControlOneofCase.Indicator => new IndicatorNode(),
                Control.ControlOneofCase.Toggle => new ToggleNode(),
                Control.ControlOneofCase.Button => new ButtonNode(),
                Control.ControlOneofCase.Choice => new ChoiceNode(),
                Control.ControlOneofCase.TextInput => new TextNode(),
                Control.ControlOneofCase.EditableChoice => new EditableChoiceNode(),
                Control.ControlOneofCase.Group => new GroupNode(),
                Control.ControlOneofCase.ModalEditor => new ModalEditorNode(),
                Control.ControlOneofCase.EditableList => new EditableListNode(),
                Control.ControlOneofCase.FileReference => new FileReferenceNode(),
                // One from a later server: nothing to draw, and nothing lost.
                _ => new EmptyNode(),
            };
            (node.Owner, node.Id) = (this, control.Id);
        }
        _shown.Add(node);
        node.Update(control);
        ToolTipService.SetToolTip(node, control.Tooltip.Length > 0 ? control.Tooltip : null);
        return node;
    }

    // Leaves those in place that stay: one taken out and put back loses the focus.
    private static void SetChildren(StackPanel panel, List<Node> nodes, int from = 0)
    {
        foreach (var gone in panel.Children.Skip(from).Where(c => !nodes.Contains(c)).ToList())
        {
            panel.Children.Remove(gone);
        }
        for (var i = 0; i < nodes.Count; i++)
        {
            var at = from + i;
            if (at < panel.Children.Count && panel.Children[at] == nodes[i])
            {
                continue;
            }
            panel.Children.Remove(nodes[i]);
            panel.Children.Insert(at, nodes[i]);
        }
    }

    private static UIElement? Help(string text)
    {
        if (text.Length == 0)
        {
            return null;
        }
        var icon = Controls.Icon("\uE946");
        (icon.FontSize, icon.Foreground) = (12, Controls.ThemeBrush("TextFillColorSecondaryBrush"));
        ToolTipService.SetToolTip(icon, text);
        return icon;
    }

    /// <summary>A label over a field, with its help beside it.</summary>
    private static StackPanel Titled(string label, string help)
    {
        var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
        if (label.Length > 0)
        {
            row.Children.Add(new TextBlock { Text = label });
        }
        if (Help(help) is { } mark)
        {
            row.Children.Add(mark);
        }
        row.ShowIf(row.Children.Count > 0);
        return row;
    }

    private abstract partial class Node : StackPanel
    {
        protected Node() => Spacing = 4;

        public ControlView Owner { get; set; } = null!;
        public string Id { get; set; } = "";

        public abstract void Update(Control control);

        protected void Act(Action<DispatchRequest> fill) => Owner.Act(Id, fill);
    }

    private sealed partial class EmptyNode : Node
    {
        public override void Update(Control control)
        {
        }
    }

    private sealed partial class LabelNode : Node
    {
        private readonly TextBlock _text = new() { TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true };
        private readonly TextBlock _secondary = Controls.Note();

        public LabelNode()
        {
            Spacing = 0;
            Children.Add(_text);
            Children.Add(_secondary);
        }

        public override void Update(Control control)
        {
            _text.Text = control.Label.Text;
            _secondary.Say(control.Label.SecondaryText);
        }
    }

    private sealed partial class IndicatorNode : Node
    {
        public override void Update(Control control)
        {
            Children.Clear();
            Children.Add(Controls.Columns(6, (Controls.StateIcon(control.Indicator.State), false), (Controls.Note(control.Indicator.Text), true)));
        }
    }

    private sealed partial class ToggleNode : Node
    {
        private readonly CheckBox _box = new();
        private bool _value;

        public ToggleNode()
        {
            Children.Add(_box);
            _box.Click += (_, _) =>
            {
                var asked = _box.IsChecked == true;
                _box.IsChecked = _value;
                Act(r => r.BoolValue = asked);
            };
        }

        public override void Update(Control control)
        {
            _value = control.Toggle.Value;
            (_box.Content, _box.IsChecked) = (control.Toggle.Label, _value);
        }
    }

    private sealed partial class ButtonNode : Node
    {
        private readonly UiButton _button = new();

        public ButtonNode()
        {
            Children.Add(_button);
            _button.Click += (_, _) => Act(_ => { });
        }

        public override void Update(Control control) =>
            (_button.Content, _button.IsEnabled) = (control.Button.Label, control.Button.Enabled);
    }

    private sealed partial class ChoiceNode : Node
    {
        private readonly PickList _list = new();

        public ChoiceNode()
        {
            Children.Add(_list);
            _list.Picked += index => Act(r => r.IndexValue = (uint)index);
        }

        public override void Update(Control control)
        {
            _list.Header = control.Choice.Label.Length > 0 ? control.Choice.Label : null;
            _list.Show(control.Choice.Options, (int)control.Choice.SelectedIndex);
        }
    }

    private sealed partial class TextNode : Node
    {
        private readonly CommitBox _box = new();
        private readonly TextBlock _note = Controls.Note();

        public TextNode()
        {
            Children.Add(_box);
            Children.Add(_note);
            _box.Committed += text => Act(r => r.StringValue = text);
        }

        public override void Update(Control control)
        {
            var input = control.TextInput;
            _box.Header = Titled(input.Label, input.Help);
            AutomationProperties.SetName(_box, input.Label);
            _box.PlaceholderText = input.Placeholder;
            _box.Show(input.Value);
            _note.Say(input.Note);
        }
    }

    private sealed partial class EditableChoiceNode : Node
    {
        private readonly CommitBox _box = new();
        private readonly DropDownButton _options = new() { VerticalAlignment = VerticalAlignment.Bottom };
        private readonly MenuFlyout _menu = new();

        public EditableChoiceNode()
        {
            _options.Flyout = _menu;
            Children.Add(Controls.Columns(4, (_box, true), (_options, false)));
            _box.Committed += text => Act(r => r.StringValue = text);
        }

        public override void Update(Control control)
        {
            var choice = control.EditableChoice;
            _box.Header = choice.Label.Length > 0 ? choice.Label : null;
            _box.PlaceholderText = choice.Placeholder;
            _box.Show(choice.Value);
            AutomationProperties.SetName(_options, $"Choices for {choice.Label}");
            _menu.Items.Clear();
            foreach (var option in choice.Options)
            {
                _menu.Items.Add(CommandMenus.Item(option, () => Act(r => r.StringValue = option)));
            }
            _options.IsEnabled = choice.Options.Count > 0;
        }
    }

    private sealed partial class GroupNode : Node
    {
        private readonly TextBlock _heading = Controls.Heading("");

        public GroupNode()
        {
            Spacing = 8;
            Children.Add(_heading);
        }

        public override void Update(Control control)
        {
            _heading.Text = control.Group.HasLabel ? control.Group.Label : "";
            _heading.ShowIf(_heading.Text.Length > 0);
            SetChildren(this, control.Group.Controls.Select(Owner.NodeFor).ToList(), from: 1);
        }
    }

    private sealed partial class ModalEditorNode : Node
    {
        private readonly StackPanel _anchor = new();
        private readonly UiButton _edit = Controls.IconButton("\uE70F", "Edit");
        private ModalEditor _editor = new();

        public ModalEditorNode()
        {
            Children.Add(Controls.Columns(8, (_anchor, true), (_edit, false)));
            _edit.Click += async (_, _) =>
            {
                var isNew = _editor.CommitRole == ModalEditor.Types.CommitRole.Add;
                if (await EditorDialog.Show(XamlRoot, isNew ? "Add" : "Edit", isNew ? "Add" : "Save", _editor.Editor) is { } commit)
                {
                    Act(r => r.EditorCommit = commit);
                }
            };
        }

        public override void Update(Control control)
        {
            _editor = control.ModalEditor;
            SetChildren(_anchor, _editor.Anchor is null ? new List<Node>() : new List<Node> { Owner.NodeFor(_editor.Anchor) });
            _edit.ShowIf(_editor.Editable);
        }
    }

    private sealed partial class EditableListNode : Node
    {
        private readonly StackPanel _title = new(), _rows = new() { Spacing = 4 };
        private readonly TextBlock _empty = Controls.Caption();
        private readonly UiButton _add = new() { Content = "Add..." };
        private EditableList _list = new();

        public EditableListNode()
        {
            foreach (var part in new UIElement[] { _title, _rows, _empty, _add })
            {
                Children.Add(part);
            }
            _add.Click += async (_, _) =>
            {
                if (await EditorDialog.Show(XamlRoot, $"Add to {_list.Title}", "Add", _list.AddEditor) is { } commit)
                {
                    Tell(new() { Kind = EditableListEvent.Types.Kind.Add, Commit = commit });
                }
            };
        }

        public override void Update(Control control)
        {
            if (control.EditableList.Equals(_list))
            {
                return;
            }
            _list = control.EditableList;
            _title.Children.Clear();
            _title.Children.Add(Titled(_list.Title, _list.Help));
            AutomationProperties.SetName(_add, $"Add to {_list.Title}");
            _rows.Children.Clear();
            foreach (var item in _list.Items)
            {
                _rows.Children.Add(Row(item));
            }
            _empty.Text = _list.EmptyText;
            _empty.ShowIf(_list.Items.Count == 0 && _list.EmptyText.Length > 0);
            _add.ShowIf(_list.CanAdd);
        }

        private void Tell(EditableListEvent change) => Act(r => r.EditableListEvent = change);

        private Grid Row(EditableListItem item)
        {
            var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            text.Children.Add(new TextBlock { Text = item.Primary, TextWrapping = TextWrapping.Wrap });
            foreach (var line in new[] { item.Secondary, item.Subtitle, item.Note }.Where(l => l.Length > 0))
            {
                text.Children.Add(Controls.Note(line));
            }
            var parts = new List<(UIElement, bool)>();
            if (item.State != Indicator.Types.State.Unknown)
            {
                parts.Add((Controls.StateIcon(item.State), false));
            }
            parts.Add((text, true));
            if (item.Editable)
            {
                var edit = Controls.IconButton("\uE70F", $"Edit {item.Primary}");
                edit.Click += (_, _) => _ = Edit(item, "Edit", "Save", item.Editor, commit => new() { Kind = EditableListEvent.Types.Kind.Edit, ItemId = item.Id, Commit = commit });
                parts.Add((edit, false));
            }
            if (item.Removable)
            {
                var remove = Controls.IconButton("\uE74D", $"Remove {item.Primary}");
                remove.Click += (_, _) => Tell(new() { Kind = EditableListEvent.Types.Kind.Remove, ItemId = item.Id });
                parts.Add((remove, false));
            }
            if (item.Actions.Count > 0)
            {
                parts.Add((Controls.MenuButton($"Actions for {item.Primary}", menu =>
                {
                    foreach (var action in item.Actions)
                    {
                        menu.Items.Add(CommandMenus.Item(action.Title, () => _ = Run(item, action)));
                    }
                }), false));
            }
            return Controls.Columns(6, parts.ToArray());
        }

        private async Task Edit(EditableListItem item, string title, string accept, Control editor, Func<EditorCommit, EditableListEvent> change)
        {
            if (await EditorDialog.Show(XamlRoot, title.Length > 0 ? title : item.Primary, accept, editor) is { } commit)
            {
                Tell(change(commit));
            }
        }

        private async Task Run(EditableListItem item, EditableListAction action)
        {
            EditableListEvent Change() => new() { Kind = EditableListEvent.Types.Kind.Action, ItemId = item.Id, ActionId = action.Id };
            if (action.Editor is not null)
            {
                await Edit(item, action.Title, "Save", action.Editor, commit =>
                {
                    var change = Change();
                    change.Commit = commit;
                    return change;
                });
            }
            else if (action.Warning.Length == 0 || await MachineDialogs.Ask(XamlRoot, action.Title, action.Warning, action.Title, null) == MachineDialogs.Answer.Yes)
            {
                Tell(Change());
            }
        }
    }

    private sealed partial class FileReferenceNode : Node
    {
        private FileReference _file = new();
        private readonly TextBlock _name = new() { TextTrimming = TextTrimming.CharacterEllipsis };
        private readonly StackPanel _state = new() { Orientation = Orientation.Horizontal, Spacing = 6 };

        public FileReferenceNode()
        {
            var icon = Controls.Icon("\uE8A5");
            var more = Controls.MenuButton("Actions for this file", menu =>
            {
                foreach (var action in _file.Actions)
                {
                    menu.Items.Add(CommandMenus.Item(action.Title, () => Act(r => r.FileActionId = action.Id)));
                }
                if (_file.Path.Length > 0)
                {
                    menu.Items.Add(CommandMenus.Item("Copy Path", () => Controls.Copy(_file.Path)));
                    if (Owner.ArePathsLocal)
                    {
                        menu.Items.Add(CommandMenus.Item("Show in Folder", () => FileDialogs.Reveal(_file.Path)));
                    }
                }
            });
            Children.Add(Controls.Columns(8, (icon, false), (new StackPanel { Children = { _name, _state } }, true), (more, false)));
        }

        public override void Update(Control control)
        {
            _file = control.FileReference;
            _name.Text = _file.DisplayName.Length > 0 ? _file.DisplayName : Client.Storage.ServerPath.FilenameOf(_file.Path);
            ToolTipService.SetToolTip(_name, _file.Path.Length > 0 ? _file.Path : null);
            _state.Children.Clear();
            if (_file.StateText.Length > 0)
            {
                _state.Children.Add(Controls.StateIcon(_file.State));
                _state.Children.Add(Controls.Caption(_file.StateText));
            }
        }
    }
}

/// <summary>A choice of a few, which tells of the user's picks alone and shows its owner's.</summary>
internal sealed partial class PickList : ComboBox
{
    private readonly List<string> _options = [];
    private int _index = -1;
    private bool _isShowing;

    public PickList()
    {
        MinWidth = 160;
        SelectionChanged += (_, _) =>
        {
            if (!_isShowing && SelectedIndex != _index && SelectedIndex >= 0)
            {
                _index = SelectedIndex;
                Picked?.Invoke(_index);
            }
        };
    }

    public event Action<int>? Picked;

    public void Show(IEnumerable<string> options, int index)
    {
        _isShowing = true;
        var texts = options.ToList();
        if (!texts.SequenceEqual(_options))
        {
            _options.Clear();
            _options.AddRange(texts);
            Items.Clear();
            foreach (var text in texts)
            {
                Items.Add(text);
            }
        }
        SelectedIndex = _index = index < texts.Count ? index : -1;
        _isShowing = false;
    }
}

/// <summary>Edits a tree of fields as one: all of what was typed is kept, or none.</summary>
internal static class EditorDialog
{
    /// <returns>Every field's value, or null for a cancel.</returns>
    public static async Task<EditorCommit?> Show(XamlRoot root, string title, string accept, Control? editor)
    {
        var panel = new StackPanel { Spacing = 10, MinWidth = 360 };
        var fields = new List<Func<EditorFieldValue>>();
        Add(panel, fields, editor);
        var result = await Dialogs.Show(new ContentDialog
        {
            XamlRoot = root,
            Title = title,
            Content = new ScrollViewer { Content = panel },
            PrimaryButtonText = accept,
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        });
        if (result != ContentDialogResult.Primary)
        {
            return null;
        }
        var commit = new EditorCommit();
        commit.Fields.AddRange(fields.Select(read => read()));
        return commit;
    }

    private static void Add(StackPanel panel, List<Func<EditorFieldValue>> fields, Control? control)
    {
        switch (control?.ControlCase)
        {
            case Control.ControlOneofCase.Group:
                if (control.Group.HasLabel && control.Group.Label.Length > 0)
                {
                    panel.Children.Add(Controls.Heading(control.Group.Label));
                }
                foreach (var child in control.Group.Controls)
                {
                    Add(panel, fields, child);
                }
                break;
            case Control.ControlOneofCase.TextInput:
                AddText(control.TextInput.Label, control.TextInput.Value, control.TextInput.Placeholder, control.TextInput.Help);
                if (control.TextInput.Note.Length > 0)
                {
                    AddCaption(control.TextInput.Note);
                }
                break;
            case Control.ControlOneofCase.EditableChoice:
                var choice = control.EditableChoice;
                var box = new AutoSuggestBox { Header = choice.Label, Text = choice.Value, PlaceholderText = choice.Placeholder, ItemsSource = choice.Options.ToList() };
                box.GotFocus += (_, _) => box.IsSuggestionListOpen = choice.Options.Count > 0;
                panel.Children.Add(box);
                fields.Add(() => new() { FieldId = control.Id, StringValue = box.Text });
                break;
            case Control.ControlOneofCase.Choice:
                var list = new PickList { Header = control.Choice.Label };
                list.Show(control.Choice.Options, (int)control.Choice.SelectedIndex);
                panel.Children.Add(list);
                fields.Add(() => new() { FieldId = control.Id, IndexValue = (uint)Math.Max(0, list.SelectedIndex) });
                break;
            case Control.ControlOneofCase.Toggle:
                var toggle = new CheckBox { Content = control.Toggle.Label, IsChecked = control.Toggle.Value };
                panel.Children.Add(toggle);
                fields.Add(() => new() { FieldId = control.Id, BoolValue = toggle.IsChecked == true });
                break;
            case Control.ControlOneofCase.Label:
                AddCaption(control.Label.Text);
                break;
        }

        void AddText(string label, string value, string placeholder, string help)
        {
            var box = new TextBox { Header = label, Text = value, PlaceholderText = placeholder, IsSpellCheckEnabled = false };
            ToolTipService.SetToolTip(box, help.Length > 0 ? help : null);
            panel.Children.Add(box);
            fields.Add(() => new() { FieldId = control.Id, StringValue = box.Text });
        }

        void AddCaption(string text)
        {
            panel.Children.Add(Controls.Note(text));
        }
    }
}
