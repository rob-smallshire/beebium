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
using Beebium.Client.Discovery;
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>The presets, searched by one field, and a machine started from one (client specification 5.1).</summary>
internal sealed partial class PresetsPage : Grid
{
    private const string PresetSuffix = ".beebium-preset";
    private readonly HomeWindow _window;
    private readonly AutoSuggestBox _search = new() { PlaceholderText = "Search presets", QueryIcon = new SymbolIcon(Symbol.Find), MaxWidth = 420, HorizontalAlignment = HorizontalAlignment.Stretch };
    private readonly TextBlock _nothing = new() { TextWrapping = TextWrapping.Wrap, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(24) };
    private readonly StackPanel _groups = new() { Spacing = 8 };
    private readonly UiButton _launch = new() { Content = "Launch", Style = (Style)Application.Current.Resources["AccentButtonStyle"], IsEnabled = false };
    private readonly UiButton _configure = new() { Content = "Configure...", IsEnabled = false };
    private PresetListing? _chosen;

    public PresetsPage(HomeWindow window)
    {
        _window = window;
        RowSpacing = 8;
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        RowDefinitions.Add(new RowDefinition());
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var list = new ScrollViewer { Content = new Grid { Children = { _groups, _nothing } } };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { _configure, _launch } };
        SetRow(list, 1);
        var import = new UiButton { Content = "Import Preset..." };
        import.Click += (_, _) => _ = Import();
        var foot = Controls.Columns(8, (import, false), (buttons, true));
        SetRow(foot, 2);
        Children.Add(_search);
        Children.Add(list);
        Children.Add(foot);
        _search.TextChanged += (_, _) => Fill();
        _launch.Click += (_, _) => Launch(_chosen);
        _configure.Click += (_, _) => _window.Configure(_chosen!);
        _ = Load();
    }

    public async Task Load()
    {
        _groups.Children.Clear();
        Say("Loading the presets.");
        await App.Current.Presets.Load();
        Fill();
    }

    private void Fill()
    {
        var catalogue = App.Current.Presets;
        var found = catalogue.Presets.Where(p => p.Matches(_search.Text)).ToList();
        _groups.Children.Clear();
        Choose(null);
        AddGroup("Built In", found.Where(p => p.IsBuiltIn));
        AddGroup("Your Presets", found.Where(p => !p.IsBuiltIn));
        Say(catalogue.Failure.Length > 0 ? $"{catalogue.Failure}\nUse File, Servers to say where it is."
            : !catalogue.IsLoaded ? "Loading the presets."
            : found.Count == 0 ? "No preset matches the search." : "");
    }

    private void AddGroup(string title, IEnumerable<PresetListing> presets)
    {
        var grid = new CardGrid();
        foreach (var preset in presets)
        {
            grid.AddCard(preset, preset.Name, new[] { preset.Description }, App.Current.Presets.Thumbnail(preset), menu: Menu(preset));
        }
        if (grid.Items.Count == 0)
        {
            return;
        }
        grid.SelectionChanged += (_, _) =>
        {
            if (grid.Chosen is PresetListing preset)
            {
                // One choice over all the groups.
                foreach (var other in _groups.Children.OfType<CardGrid>().Where(g => g != grid))
                {
                    other.SelectedItem = null;
                }
                Choose(preset);
            }
        };
        grid.Opened += preset => Launch((PresetListing)preset);
        _groups.Children.Add(Controls.Heading(title));
        _groups.Children.Add(grid);
    }

    private MenuFlyout Menu(PresetListing preset)
    {
        var menu = new MenuFlyout();
        menu.Items.Add(CommandMenus.Item("Launch", () => Launch(preset)));
        menu.Items.Add(CommandMenus.Item("Configure...", () => _window.Configure(preset)));
        menu.Items.Add(new MenuFlyoutSeparator());
        menu.Items.Add(CommandMenus.Item("Duplicate...", () => _ = Duplicate(preset)));
        menu.Items.Add(CommandMenus.Item("Export...", () => _ = Export(preset)));
        if (preset.Filepath.Length > 0)
        {
            menu.Items.Add(CommandMenus.Item("Show in Explorer", () => FileDialogs.Reveal(preset.Filepath)));
        }
        if (!preset.IsBuiltIn)
        {
            menu.Items.Add(CommandMenus.Item("Delete...", () => _ = Delete(preset)));
        }
        return menu;
    }

    private async Task Import()
    {
        if (await FileDialogs.Open(XamlRoot, FileDialog.ImportPreset, "Import a preset", "Beebium presets", new[] { PresetSuffix, ".json" }) is { } filepath)
        {
            await Report("The preset could not be imported.", App.Current.Presets.Import(filepath));
        }
    }

    private async Task Duplicate(PresetListing preset)
    {
        if (await MachineDialogs.Name(_window, "Duplicate the preset", "Duplicate", App.Current.Presets.NameForCopy(preset), null, canReplace: false, isFolderName: false) is { } chosen)
        {
            await Report("The preset could not be duplicated.", App.Current.Presets.Duplicate(preset, chosen.Chosen));
        }
    }

    private async Task Export(PresetListing preset)
    {
        if (await FileDialogs.Save(XamlRoot, FileDialog.ExportPreset, $"Export {preset.Name}", PresetCatalogue.FilenameFor(preset), "Beebium presets") is { } filepath)
        {
            await Report("The preset could not be exported.", App.Current.Presets.Export(preset, filepath));
        }
    }

    private async Task Delete(PresetListing preset)
    {
        if (await MachineDialogs.Ask(XamlRoot, $"Delete {preset.Name}?", "The preset is deleted from this computer. Machines made from it are not.", "Delete", null, isDestructive: true) == MachineDialogs.Answer.Yes)
        {
            await Report("The preset could not be deleted.", App.Current.Presets.Delete(preset));
        }
    }

    private async Task Report(string title, Task<string?> done)
    {
        if (await done is { } failure)
        {
            await MachineDialogs.Tell(XamlRoot, title, failure);
        }
        else
        {
            await Load();
        }
    }

    private void Choose(PresetListing? preset)
    {
        _chosen = preset;
        _launch.IsEnabled = _configure.IsEnabled = preset is not null;
    }

    private void Launch(PresetListing? preset)
    {
        if (preset is not null)
        {
            _ = App.Current.Launch(preset, _window);
        }
    }

    private void Say(string text)
    {
        _nothing.Text = text;
        _nothing.ShowIf(text.Length > 0);
    }
}

/// <summary>The machines saved, the latest used first, one that runs marked so (client specification 5.3, 13.4).</summary>
internal sealed partial class SavedMachinesPage : Grid
{
    private readonly CardGrid _cards = new();
    private readonly TextBlock _nothing = new()
    {
        Text = "No recent machines yet.\nSave a running machine and it appears here.",
        TextAlignment = TextAlignment.Center,
        HorizontalAlignment = HorizontalAlignment.Center,
        VerticalAlignment = VerticalAlignment.Center,
    };
    private bool _isRefreshing, _isStale;

    public SavedMachinesPage(HomeWindow window)
    {
        RowSpacing = 8;
        RowDefinitions.Add(new RowDefinition());
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var other = new UiButton { Content = "Open Other..." };
        var open = new UiButton { Content = "Open", Style = (Style)Application.Current.Resources["AccentButtonStyle"], IsEnabled = false };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { other, open } };
        SetRow(buttons, 1);
        Children.Add(_cards);
        Children.Add(_nothing);
        Children.Add(buttons);
        _cards.SelectionChanged += (_, _) => open.IsEnabled = _cards.Chosen is not null;
        _cards.Opened += machine => Open((SavedMachine)machine);
        open.Click += (_, _) => Open((SavedMachine)_cards.Chosen!);
        other.Click += (_, _) => _ = window.OpenOther();
        _ = Refresh();
    }

    public async Task Refresh()
    {
        _isStale = true;
        if (_isRefreshing)
        {
            return;
        }
        _isRefreshing = true;
        while (_isStale)
        {
            _isStale = false;
            var before = App.Current.Saved.Machines;
            await App.Current.Saved.Load();
            // The running marks and pictures are all that change on their own.
            if (_cards.Items.Count == 0 || !before.Select(Key).SequenceEqual(App.Current.Saved.Machines.Select(Key)))
            {
                Fill();
            }
        }
        _isRefreshing = false;
        _nothing.ShowIf(_cards.Items.Count == 0);
    }

    private static object Key(SavedMachine machine) => (machine.MachineDirpath, machine.Name, machine.LastUsed, machine.IsRunning);

    private void Fill()
    {
        var chosen = (_cards.Chosen as SavedMachine)?.MachineDirpath;
        _cards.Items.Clear();
        var machines = App.Current.Saved.Machines;
        foreach (var machine in machines)
        {
            var menu = new MenuFlyout();
            menu.Items.Add(CommandMenus.Item("Open", () => Open(machine)));
            menu.Items.Add(CommandMenus.Item("Show in Explorer", () => FileDialogs.Reveal(machine.MachineDirpath)));
            menu.Items.Add(new MenuFlyoutSeparator());
            menu.Items.Add(CommandMenus.Item("Remove from List", () =>
            {
                App.Current.Saved.Forget(machine.MachineDirpath);
                Fill();
            }));
            _cards.AddCard(machine, machine.Name,
                new[] { SavedMachines.TellingFolder(machine, machines), machine.ModelName, machine.LastUsed is { } when ? $"Last used {when.LocalDateTime:g}" : "Not run yet" },
                Task.FromResult<string?>(machine.ThumbnailFilepath), machine.IsRunning ? "Running" : "", menu);
            if (machine.MachineDirpath == chosen)
            {
                _cards.SelectedIndex = _cards.Items.Count - 1;
            }
        }
        _nothing.ShowIf(_cards.Items.Count == 0);
    }

    private static void Open(SavedMachine machine) => _ = App.Current.OpenSaved(machine.MachineDirpath);
}

/// <summary>The machines running on this computer and the network, and the way to one by its address (client specification 4.1).</summary>
internal sealed partial class RunningMachinesPage : Grid
{
    private readonly TextBlock _summary = Controls.Caption();
    private readonly ListView _list = new() { IsItemClickEnabled = true, SelectionMode = ListViewSelectionMode.None };

    public RunningMachinesPage(Action connect)
    {
        RowSpacing = 8;
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        RowDefinitions.Add(new RowDefinition());
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var byAddress = new UiButton { Content = "Connect...", HorizontalAlignment = HorizontalAlignment.Right };
        byAddress.Click += (_, _) => connect();
        SetRow(_list, 1);
        SetRow(byAddress, 2);
        Children.Add(_summary);
        Children.Add(_list);
        Children.Add(byAddress);
        _list.ItemClick += (_, e) => App.Current.Open((DiscoveredMachine)((FrameworkElement)e.ClickedItem).Tag);
        Refresh();
    }

    public void Refresh()
    {
        var machines = App.Current.Machines;
        _summary.Text = !App.Current.IsBrowsing ? "This computer cannot look for machines on the network. Use Connect and give an address."
            : machines.Count == 0 ? "Looking for machines on this computer and the network."
            : "Choose a machine to connect to it.";
        _list.Items.Clear();
        foreach (var machine in machines)
        {
            var detail = string.Join(", ", new[] { machine.ModelName, machine.IsOnThisHost ? "on this computer" : "on the network", machine.Endpoint.ToString() }.Where(p => p.Length > 0));
            var state = Controls.Caption(App.Current.WindowFor(machine) is { IsEnded: false } ? "Connected" : "");
            var row = new Grid { Tag = machine, Padding = new Thickness(0, 8, 0, 8), ColumnDefinitions = { new ColumnDefinition(), new ColumnDefinition { Width = GridLength.Auto } } };
            row.Children.Add(new StackPanel { Children = { Controls.Heading(machine.Name), Controls.Caption(detail) } });
            SetColumn(state, 1);
            row.Children.Add(state);
            _list.Items.Add(row);
        }
    }
}
