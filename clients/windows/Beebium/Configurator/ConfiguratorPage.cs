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

using Beebium.Client.Application;
using Beebium.Client.Presets;
using Beebium.Client.Servers;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>
/// A machine before it is started, section by section (client specification
/// 5.2). Everything shown is read from the draft again after each edit.
/// </summary>
internal sealed partial class ConfiguratorPage : Grid
{
    // What was chosen in it stands before the server has looked at it.
    private static readonly TimeSpan Pause = TimeSpan.FromMilliseconds(300);

    private readonly HomeWindow _window;
    private readonly PresetListing _preset;
    private readonly ListView _list = new() { Width = 190, SelectionMode = ListViewSelectionMode.Single };
    private readonly ScrollViewer _content = new() { Padding = new Thickness(0, 0, 16, 0) };
    private readonly StackPanel _problems = new() { Spacing = 4 };
    private readonly CommitBox _description = new() { MinWidth = 280, MaxWidth = 460 };
    private readonly UiButton _create = new() { Content = "Create", Style = (Style)Application.Current.Resources["AccentButtonStyle"], IsEnabled = false };
    private readonly UiButton _save = new() { Content = "Save as Preset...", IsEnabled = false };
    private readonly UiButton _revert = new() { Content = "Revert", IsEnabled = false };
    private readonly TextBlock _state = Controls.Caption("Loading the preset.");
    private readonly Dictionary<SectionKind, SectionView> _views = [];
    private IReadOnlyList<DraftSection> _sections = [];
    private string _saved = "";
    private bool _isUpdateDue;

    public ConfiguratorPage(HomeWindow window, PresetListing preset, ServerLocation servers)
    {
        (_window, _preset) = (window, preset);
        Configuration = new(servers, ServerCommand.Run, App.Current.DraftsDirpath, Pause);
        RowSpacing = 10;
        foreach (var height in new[] { GridLength.Auto, new(1, GridUnitType.Star), GridLength.Auto, GridLength.Auto })
        {
            RowDefinitions.Add(new() { Height = height });
        }
        var back = Controls.IconButton("\uE72B", "Back to the presets");
        back.Click += (_, _) => _ = Leave();
        Children.Add(Controls.Columns(10, (back, false), (Controls.Heading(preset.Name), true), (Controls.Caption("Description"), false), (_description, false)));
        var middle = Controls.Columns(16, (_list, false), (_content, true));
        SetRow(middle, 1);
        Children.Add(middle);
        var problems = new ScrollViewer { Content = _problems, MaxHeight = 120 };
        SetRow(problems, 2);
        Children.Add(problems);
        var buttons = Controls.Columns(8, (_state, true), (_revert, false), (_save, false), (_create, false));
        SetRow(buttons, 3);
        Children.Add(buttons);

        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(_description, "Description of this machine");
        _list.SelectionChanged += (_, _) => ShowSection();
        _description.Committed += text => Draft.Set("/machine_description", text.Trim() is { Length: > 0 } description ? description : null);
        _revert.Click += (_, _) => Draft.Revert("");
        _save.Click += (_, _) => _ = SavePreset();
        _create.Click += (_, _) => _ = Create();
        Configuration.Changed += ScheduleUpdate;
        _ = Configuration.Load(preset);
    }

    public MachineConfiguration Configuration { get; }
    public MachineDraft Draft => Configuration.Draft!;
    public PresetSchema Schema => Configuration.Schema!;

    /// <summary>Goes to the section, and to what in it is named so.</summary>
    public void Reveal(SectionKind kind, string target)
    {
        var index = _sections.ToList().FindIndex(s => s.Kind == kind);
        if (index >= 0)
        {
            _list.SelectedIndex = index;
            // Once it is laid out, else there is nowhere to scroll to.
            DispatcherQueue.TryEnqueue(Microsoft.UI.Dispatching.DispatcherQueuePriority.Low, () => _views[kind].Reveal(target));
        }
    }

    /// <summary>Asks for a path that a control wants, in the dialog that remembers the folder for it.</summary>
    public async Task<string?> Choose(PathRequest request, string kind = "", IReadOnlyList<string>? extensions = null)
    {
        var dialog = FileDialog.Configure(request.Key, request.Chooser == PathChooser.SaveFile);
        return request.Chooser switch
        {
            PathChooser.Folder => await FileDialogs.Folder(XamlRoot, dialog),
            PathChooser.SaveFile => await FileDialogs.Save(XamlRoot, dialog, request.Label, Path.GetFileName(request.Current), ""),
            _ => await FileDialogs.Open(XamlRoot, dialog, request.Label, kind, extensions ?? Array.Empty<string>()),
        };
    }

    // An edit is often made from within the event of a control that the update
    // changes, and one edit can be several changes.
    private void ScheduleUpdate()
    {
        if (!_isUpdateDue)
        {
            _isUpdateDue = true;
            DispatcherQueue.TryEnqueue(() =>
            {
                _isUpdateDue = false;
                Update();
            });
        }
    }

    private void Update()
    {
        if (Configuration.Draft is null || Configuration.Schema is null)
        {
            _state.Text = "";
            ShowProblems();
            return;
        }
        if (_sections.Count == 0)
        {
            _sections = DraftSection.For(Schema);
            foreach (var section in _sections)
            {
                _list.Items.Add(new Grid());
            }
            _list.SelectedIndex = 0;
        }
        for (var i = 0; i < _sections.Count; i++)
        {
            ShowRow((Grid)_list.Items[i], _sections[i]);
        }
        foreach (var view in _views.Values)
        {
            view.Update();
        }
        _description.Show(Draft.Text("/machine_description"));
        _state.Text = !Draft.IsChanged("") ? "" : Draft.Serialise() == _saved ? "Saved as a preset" : "Changed from the preset";
        _create.IsEnabled = Configuration.CanCreate;
        _save.IsEnabled = true;
        _revert.IsEnabled = Draft.IsChanged("");
        ShowProblems();
    }

    private void ShowRow(Grid row, DraftSection section)
    {
        var (isChanged, worst) = (section.IsChanged(Draft), Configuration.Diagnostics.Where(d => section.Holds(d, Draft)).OrderByDescending(d => d.IsError).FirstOrDefault());
        var text = section.Title + (isChanged ? ", changed" : "") + (worst is null ? "" : worst.IsError ? ", has an error" : ", has a warning");
        if (Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(row) == text)
        {
            return;
        }
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(row, text);
        row.Children.Clear();
        var mark = new Microsoft.UI.Xaml.Shapes.Ellipse { Width = 7, Height = 7, Fill = Controls.ThemeBrush("AccentFillColorDefaultBrush"), VerticalAlignment = VerticalAlignment.Center };
        ToolTipService.SetToolTip(mark, "Changed from the preset");
        mark.ShowIf(isChanged);
        var parts = Controls.Columns(8, (new TextBlock { Text = section.Title }, true), (mark, false));
        if (worst is not null)
        {
            parts = Controls.Columns(8, (parts, true), (DiagnosticLine.Mark(worst), false));
        }
        row.Children.Add(parts);
    }

    private void ShowSection()
    {
        if (_list.SelectedIndex < 0)
        {
            return;
        }
        var kind = _sections[_list.SelectedIndex].Kind;
        if (!_views.TryGetValue(kind, out var view))
        {
            view = _views[kind] = kind switch
            {
                SectionKind.Storage => new StorageSection(this),
                SectionKind.Memory => new MemorySection(this),
                SectionKind.Peripherals => new PeripheralsSection(this),
                SectionKind.Keyboard => new KeyboardSection(this),
                SectionKind.Processor => new ProcessorSection(this),
                _ => new NetworkSection(this),
            };
            view.Update();
        }
        _content.Content = view;
        _content.ChangeView(null, 0, null, disableAnimation: true);
    }

    // All there are, errors first: a machine is not made with one, and the section in view may not show it.
    private void ShowProblems()
    {
        _problems.Children.Clear();
        if (Configuration.Failure.Length > 0)
        {
            _problems.Children.Add(new DiagnosticLine(new() { Severity = "error", Message = Configuration.Failure }));
        }
        foreach (var diagnostic in Configuration.Diagnostics.OrderByDescending(d => d.IsError))
        {
            var line = new DiagnosticLine(diagnostic);
            if (Configuration.Draft is not null && _sections.FirstOrDefault(s => s.Holds(diagnostic, Draft)) is { } section)
            {
                var go = new HyperlinkButton { Content = section.Title, Padding = new Thickness(4, 0, 4, 0) };
                go.Click += (_, _) => Reveal(section.Kind, "");
                _problems.Children.Add(Controls.Columns(8, (line, true), (go, false)));
            }
            else
            {
                _problems.Children.Add(line);
            }
        }
    }

    private async Task Leave()
    {
        CommitBox.CommitFocused(XamlRoot);
        if (Configuration.Draft?.IsChanged("") != true || Draft.Serialise() == _saved
            || await MachineDialogs.Ask(XamlRoot, "Discard the changes?", $"The changes made to {_preset.Name} have not been used or saved.", "Discard", null, isDestructive: true) == MachineDialogs.Answer.Yes)
        {
            _window.CloseConfigurator();
        }
    }

    private async Task Create()
    {
        CommitBox.CommitFocused(XamlRoot);
        _create.IsEnabled = false;
        if (!await Settled())
        {
            return;
        }
        if (await App.Current.LaunchDraft(_preset, Draft.IsChanged("") ? Configuration.WriteDraft() : null, _window))
        {
            _window.CloseConfigurator();
        }
        else
        {
            _create.IsEnabled = Configuration.CanCreate;
        }
    }

    // What was typed last has yet to be looked at by the server.
    private async Task<bool> Settled()
    {
        while (!Configuration.IsSettled)
        {
            await Task.Delay(50);
        }
        return Configuration.CanCreate;
    }

    private async Task SavePreset()
    {
        CommitBox.CommitFocused(XamlRoot);
        if (await MachineDialogs.Name(_window, "Save as Preset", "Save", $"{_preset.Name} Copy", null, canReplace: false, isFolderName: false) is not { } name)
        {
            return;
        }
        if (await Configuration.SaveAsPreset(name.Chosen) is { } failure)
        {
            await MachineDialogs.Tell(_window, "The preset could not be saved.", failure);
        }
        else
        {
            _saved = Draft.Serialise();
            _state.Text = $"Saved as {name.Chosen}";
            _window.ReloadPresets();
        }
    }
}

/// <summary>A section's controls over the draft.</summary>
internal abstract partial class SectionView : StackPanel
{
    protected SectionView(ConfiguratorPage page)
    {
        Page = page;
        Spacing = 14;
        Padding = new Thickness(0, 0, 0, 16);
    }

    protected ConfiguratorPage Page { get; }
    protected MachineConfiguration Configuration => Page.Configuration;
    protected MachineDraft Draft => Page.Draft;
    protected PresetSchema Schema => Page.Schema;

    /// <summary>Shows the draft as it is, leaving an edit under way alone.</summary>
    public abstract void Update();

    public virtual void Reveal(string target)
    {
    }
}

/// <summary>What the server finds wrong, by the thing it is about.</summary>
internal sealed partial class DiagnosticLine : StackPanel
{
    public DiagnosticLine()
    {
        Spacing = 4;
        this.ShowIf(false);
    }

    public DiagnosticLine(PresetDiagnostic diagnostic) : this() => Show(new[] { diagnostic });

    public void Show(IEnumerable<PresetDiagnostic> diagnostics)
    {
        Children.Clear();
        foreach (var diagnostic in diagnostics)
        {
            Children.Add(Controls.Columns(6, (Mark(diagnostic), false), (new TextBlock { Text = diagnostic.Message, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true }, true)));
        }
        this.ShowIf(Children.Count > 0);
    }

    public static UIElement Mark(PresetDiagnostic diagnostic) => Controls.StateIcon(diagnostic.IsError ? Indicator.Types.State.Error : Indicator.Types.State.Warn);
}
