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

    public PresetsPage(HomeWindow window)
    {
        _window = window;
        RowSpacing = 8;
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        RowDefinitions.Add(new RowDefinition());
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var list = new ScrollViewer { Content = new Grid { Children = { _groups, _nothing } } };
        SetRow(list, 1);
        var foot = NewMachineButton();
        SetRow(foot, 2);
        Children.Add(_search);
        Children.Add(list);
        Children.Add(foot);
        _search.TextChanged += (_, _) => Fill();
        _ = Load();
    }

    /// <summary>The way to a machine that is not just a preset, on each page that has machines to start.</summary>
    internal static UiButton NewMachineButton()
    {
        var button = new UiButton { Content = "New Machine...", HorizontalAlignment = HorizontalAlignment.Right };
        ToolTipService.SetToolTip(button, "Choose a preset and change it before it starts");
        button.Click += (_, _) => _ = App.Current.ShowNewMachine();
        return button;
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
        foreach (var group in PresetGroup.Of(found))
        {
            AddGroup(group);
        }
        Say(catalogue.Failure.Length > 0 ? $"{catalogue.Failure}\nSettings has where to look for it."
            : !catalogue.IsLoaded ? "Loading the presets."
            : found.Count == 0 ? "No preset matches the search." : "");
    }

    private void AddGroup(PresetGroup group)
    {
        _groups.Children.Add(Controls.Heading(group.Title));
        foreach (var part in group.Parts)
        {
            if (part != group.Parts[0])
            {
                _groups.Children.Add(Controls.Divider());
            }
            var grid = new CardGrid();
            foreach (var preset in part)
            {
                grid.AddCard(preset, preset.Name, new[] { preset.Description }, App.Current.Presets.Thumbnail(preset), menu: Menu(preset));
            }
            grid.Opened += preset => Launch((PresetListing)preset);
            _groups.Children.Add(grid);
        }
    }

    private MenuFlyout Menu(PresetListing preset)
    {
        var menu = new MenuFlyout();
        menu.Items.Add(CommandMenus.Item("Launch", () => Launch(preset)));
        menu.Items.Add(CommandMenus.Item("Configure...", () => _ = App.Current.ShowNewMachine(preset)));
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

    public async Task Import()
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

    private void Launch(PresetListing preset) => _ = App.Current.Launch(preset, _window);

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
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { other, PresetsPage.NewMachineButton() } };
        SetRow(buttons, 1);
        Children.Add(_cards);
        Children.Add(_nothing);
        Children.Add(buttons);
        _cards.Opened += machine => Open((SavedMachine)machine);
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
        var byAddress = new UiButton { Content = "Connect to Machine...", HorizontalAlignment = HorizontalAlignment.Right };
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
            _list.Items.Add(RowFor(machine, detail));
        }
    }

    /// <summary>A machine as a list has it: its name over what more there is to say, and whether it has a window.</summary>
    internal static Grid RowFor(DiscoveredMachine machine, params string[] details)
    {
        var row = Controls.Columns(8, (new StackPanel { Children = { Controls.Heading(machine.Name), Controls.Caption(string.Join(", ", details.Where(d => d.Length > 0))), Controls.Caution(machine.VersionNotice) } }, true),
            (Controls.Caption(App.Current.WindowFor(machine) is { IsEnded: false } ? "Connected" : ""), false));
        (row.Tag, row.Padding) = (machine, new Thickness(0, 8, 0, 8));
        ToolTipService.SetToolTip(row, machine.Endpoint.ToString());
        var menu = new MenuFlyout();
        menu.Items.Add(CommandMenus.Item("Copy Address", () => Controls.Copy(machine.Endpoint.ToString())));
        row.ContextFlyout = menu;
        return row;
    }
}
