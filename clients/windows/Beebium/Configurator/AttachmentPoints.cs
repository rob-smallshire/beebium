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

using Beebium.Client.Presets;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>An extension's parameters, drawn by the shared renderer over the draft.</summary>
internal sealed partial class ParameterFormView : StackPanel
{
    private readonly ConfiguratorPage _page;
    private readonly ParameterForm _form;
    private readonly ControlView _view = new();

    public ParameterFormView(ConfiguratorPage page, SchemaExtension extension, string pointer)
    {
        (_page, _form) = (page, new(extension, pointer, page.Schema));
        Children.Add(_view);
        _view.Acted += request => _ = Act(request);
        if (extension.Parameters.Any(p => p.ChoicesFrom == "serial-ports"))
        {
            _ = ListPorts();
        }
    }

    public void Update() => _view.Show(_form.View(_page.Draft, _page.Configuration.Diagnostics));

    private async Task Act(DispatchRequest request)
    {
        if (_form.Apply(request, _page.Draft) is { } wanted)
        {
            if (await _page.Choose(wanted) is { } path)
            {
                _form.SetPath(_page.Draft, wanted.Key, path);
            }
        }
        // A member of a group can be chosen with nothing yet written to the draft.
        Update();
    }

    private async Task ListPorts()
    {
        _form.SerialPorts = await _page.Configuration.SerialPorts();
        Update();
    }
}

/// <summary>The machine's connectors and what is attached to each, with those that brings in turn.</summary>
internal sealed partial class AttachmentPointsView : StackPanel
{
    private readonly ConfiguratorPage _page;
    private readonly Func<SchemaAttachmentPoint, bool> _isShown;
    private readonly bool _hasUnattached;
    private readonly List<(string Pointer, ParameterFormView? Form, DiagnosticLine Problems)> _cards = [];
    private readonly Dictionary<string, FrameworkElement> _points = [];
    private string _structure = "";

    public AttachmentPointsView(ConfiguratorPage page, Func<SchemaAttachmentPoint, bool> isShown, bool hasUnattached)
    {
        (_page, _isShown, _hasUnattached) = (page, isShown, hasUnattached);
        Spacing = 16;
    }

    private ExtensionsDraft Extensions => new(_page.Draft, _page.Schema);

    public void Update()
    {
        var extensions = Extensions;
        // Drawn again only for another set of extensions, never for an edit to one's parameters.
        var structure = string.Join('\n', extensions.Instances.Select(i => $"{i.Name} {i.Id} {MachineDraft.TextOf(_page.Draft.Get($"{ExtensionsDraft.Pointer}/{i.Index}/config/at"))}")) + "\n.";
        if (structure != _structure)
        {
            _structure = structure;
            Rebuild(extensions);
        }
        foreach (var (pointer, form, problems) in _cards)
        {
            form?.Update();
            problems.Show(_page.Configuration.Diagnostics.Where(d => d.Path == pointer));
        }
    }

    public void Reveal(string pointId) => _points.GetValueOrDefault(pointId)?.StartBringIntoView();

    private static string NameOf(SchemaAttachmentPoint point) => point.DisplayName.Length > 0 ? point.DisplayName : point.Id;

    private void Rebuild(ExtensionsDraft extensions)
    {
        Children.Clear();
        _cards.Clear();
        _points.Clear();
        foreach (var point in extensions.ModelPoints.Where(_isShown))
        {
            Children.Add(_points[point.Id] = Point(extensions, point, null));
        }
        if (_hasUnattached && extensions.Unattached is { Count: > 0 } unattached)
        {
            var group = new StackPanel { Spacing = 6, Children = { Controls.Heading("Unattached"), Controls.Note("There is nowhere on this machine for these to attach.") } };
            foreach (var instance in unattached)
            {
                group.Children.Add(Card(extensions, null, instance));
            }
            Children.Add(group);
        }
    }

    private StackPanel Point(ExtensionsDraft extensions, SchemaAttachmentPoint point, ExtensionInstance? provider)
    {
        var attached = extensions.Attached(point, provider);
        var name = NameOf(point);
        var group = new StackPanel { Spacing = 6 };
        var count = Controls.Caption(point.MaxOccupancy is { } most ? $"{attached.Count} of {most}" : $"{attached.Count}");
        var add = new UiButton { Content = "Add..." };
        AutomationProperties.SetName(add, $"Add to {name}");
        add.ShowIf(extensions.Addable(point, provider).Count > 0);
        add.Click += async (_, _) =>
        {
            if (await AttachmentChooser.Show(XamlRoot, $"Add to {name}", "Add", extensions.Addable(point, provider), _page.Schema) is { } chosen)
            {
                Extensions.Add(chosen, point, provider);
            }
        };
        group.Children.Add(Controls.Columns(8, (new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { Controls.Heading(name), count } }, true), (add, false)));
        group.Children.Add(Controls.Note(point.Description));
        if (attached.Count == 0)
        {
            group.Children.Add(Controls.Note("Nothing attached."));
        }
        foreach (var instance in attached)
        {
            group.Children.Add(Card(extensions, point, instance));
        }
        return group;
    }

    private Border Card(ExtensionsDraft extensions, SchemaAttachmentPoint? point, ExtensionInstance instance)
    {
        var (name, extension) = (extensions.DisplayName(instance.Name), _page.Schema.Extension(instance.Name));
        var parts = new StackPanel { Spacing = 8 };
        var remove = Controls.IconButton("\uE74D", $"Remove {name}");
        remove.Click += (_, _) => Extensions.Remove(instance);
        var change = new UiButton { Content = "Change..." };
        AutomationProperties.SetName(change, $"Change {name}");
        change.ShowIf(point is { MaxOccupancy: 1 } && extensions.Alternatives(point, instance).Count > 0);
        change.Click += async (_, _) =>
        {
            if (await AttachmentChooser.Show(XamlRoot, $"Change {NameOf(point!)}", "Change", extensions.Alternatives(point!, instance), _page.Schema) is { } chosen)
            {
                Extensions.Change(instance, chosen);
            }
        };
        parts.Children.Add(Controls.Columns(6, (Controls.Heading(name), true), (change, false), (remove, false)));
        parts.Children.Add(Controls.Note(extension?.Description ?? "The server does not know this extension."));
        if (point is not null && extension?.ProvidesSideways is not null)
        {
            AddBanks(parts, point);
        }
        var pointer = $"{ExtensionsDraft.Pointer}/{instance.Index}";
        ParameterFormView? form = null;
        if (extension?.Parameters.Count > 0)
        {
            parts.Children.Add(form = new(_page, extension, $"{pointer}/config"));
        }
        var problems = new DiagnosticLine();
        parts.Children.Add(problems);
        _cards.Add((pointer, form, problems));
        foreach (var provided in point is null ? Array.Empty<SchemaAttachmentPoint>() : extensions.ProvidedPoints(instance))
        {
            parts.Children.Add(Point(extensions, provided, instance));
        }
        return new Border
        {
            Child = parts,
            Padding = new Thickness(12, 8, 12, 12),
            CornerRadius = new CornerRadius(6),
            BorderThickness = new Thickness(1),
            BorderBrush = Controls.ThemeBrush("CardStrokeColorDefaultBrush"),
            Background = Controls.ThemeBrush("CardBackgroundFillColorDefaultBrush"),
        };
    }

    // The images of a cartridge's banks are chosen with all the others.
    private void AddBanks(StackPanel parts, SchemaAttachmentPoint point)
    {
        var slots = _page.Schema.Sockets.Where(s => s.ProvidedByPoint == point.Id).SelectMany(s => s.Slots).ToList();
        if (slots.Count == 0)
        {
            return;
        }
        parts.Children.Add(Controls.Note(slots.Count == 1 ? $"Provides sideways bank {slots[0]}."
            : $"Provides sideways banks {string.Join(", ", slots.SkipLast(1))} and {slots[^1]}."));
        var links = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4 };
        foreach (var slot in slots)
        {
            var link = new HyperlinkButton { Content = $"Bank {slot} in Memory", Padding = new Thickness(4, 2, 4, 2) };
            link.Click += (_, _) => _page.Reveal(SectionKind.Memory, $"{slot}");
            links.Children.Add(link);
        }
        parts.Children.Add(links);
    }
}

/// <summary>Chooses an extension from those that fit, each as its manifest describes it.</summary>
internal static class AttachmentChooser
{
    /// <returns>The name of the one chosen, or null.</returns>
    public static async Task<string?> Show(XamlRoot root, string title, string accept, IReadOnlyList<SchemaExtension> extensions, PresetSchema schema, SchemaChoice? none = null, string selected = "")
    {
        var list = new ListView { MinWidth = 420, MaxHeight = 380 };
        void Add(string name, string displayName, params string[] lines)
        {
            var row = new StackPanel { Tag = name, Padding = new Thickness(0, 8, 0, 8), Children = { Controls.Heading(displayName) } };
            foreach (var line in lines.Where(l => l.Length > 0))
            {
                row.Children.Add(Controls.Note(line));
            }
            AutomationProperties.SetName(row, displayName);
            list.Items.Add(row);
            if (name == selected)
            {
                list.SelectedItem = row;
            }
        }
        if (none is not null)
        {
            Add("", none.Label, none.Description);
        }
        foreach (var extension in extensions)
        {
            var needs = string.Join(", ", extension.Parameters.Select(p => p.Label.Length > 0 ? p.Label : p.Key));
            var provides = string.Join(", ", schema.Points.Where(p => extension.Provides.Contains(p.Id)).Select(p => p.DisplayName.Length > 0 ? p.DisplayName : p.Id));
            Add(extension.Name, extension.DisplayName.Length > 0 ? extension.DisplayName : extension.Name, extension.Description,
                needs.Length > 0 ? $"Settings: {needs}" : "", provides.Length > 0 ? $"Provides: {provides}" : "");
        }
        var dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = title,
            Content = list,
            PrimaryButtonText = accept,
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
            IsPrimaryButtonEnabled = list.SelectedItem is not null,
        };
        list.SelectionChanged += (_, _) => dialog.IsPrimaryButtonEnabled = list.SelectedItem is not null;
        return await Dialogs.Show(dialog) == ContentDialogResult.Primary ? (string)((FrameworkElement)list.SelectedItem!).Tag : null;
    }
}
