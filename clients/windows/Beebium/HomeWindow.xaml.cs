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
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.Graphics;

namespace Beebium;

/// <summary>The home window's pages, in their order.</summary>
public enum HomePage
{
    Presets,
    Saved,
    Running,
}

/// <summary>
/// The client's own window, where machines are made, opened and connected to
/// (client specification 13.4), with the commands that are the application's.
/// </summary>
public sealed partial class HomeWindow : Window
{
    private readonly PresetsPage _presets;
    private readonly SavedMachinesPage _saved;
    private readonly RunningMachinesPage _running;
    private readonly SettingsPage _settings = new();
    private ConfiguratorPage? _configurator;

    public HomeWindow(HomePage page)
    {
        InitializeComponent();
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "Assets", "beebium.ico"));
        var scale = Native.ScaleOf(this);
        AppWindow.Resize(new SizeInt32((int)(1040 * scale), (int)(720 * scale)));
        _presets = new PresetsPage(this);
        _saved = new SavedMachinesPage(this);
        _running = new RunningMachinesPage(() => _ = ConnectDialog.Show(this));
        Menus.Items.Add(CommandMenus.Menu("File",
            CommandMenus.Item("New Machine", () => Show(HomePage.Presets), WindowCommand.NewMachine),
            CommandMenus.Item("Open Saved Machine...", () => _ = OpenOther(), WindowCommand.OpenMachine),
            CommandMenus.Item("Connect...", () => _ = ConnectDialog.Show(this), WindowCommand.Connect),
            new MenuFlyoutSeparator(),
            CommandMenus.Item("Settings...", ShowSettings),
            new MenuFlyoutSeparator(),
            CommandMenus.Item("Close Window", Close, WindowCommand.CloseWindow),
            CommandMenus.Item("Quit", () => _ = App.Current.Quit(), WindowCommand.Quit)));
        Menus.Items.Add(CommandMenus.Help(this));
        Root.PreviewKeyDown += (_, e) => e.Handled = CommandMenus.RunShortcut(this, e, RunOwn);
        App.Current.MachinesChanged += OnMachinesChanged;
        Activated += (_, e) =>
        {
            // Machines may have been started or stopped by others meanwhile.
            if (e.WindowActivationState != WindowActivationState.Deactivated)
            {
                _ = _saved.Refresh();
            }
        };
        Closed += (_, _) => App.Current.MachinesChanged -= OnMachinesChanged;
        Show(page);
    }

    public void Show(HomePage page) => Pages.SelectedItem = Pages.Items[(int)page];

    /// <summary>The application's settings, which are no page of machines: none of those is then selected.</summary>
    public void ShowSettings()
    {
        Pages.SelectedItem = null;
        ShowPage();
    }

    private void OnSettings(object sender, RoutedEventArgs e) => ShowSettings();

    /// <summary>The servers in use changed: everything they told of is asked for again.</summary>
    public void Reload()
    {
        CloseConfigurator();
        _ = _presets.Load();
        _ = _saved.Refresh();
    }

    /// <summary>Opens a preset to be changed before a machine is made of it. It takes the presets' place until it is done with.</summary>
    internal void Configure(Client.Servers.PresetListing preset)
    {
        if (App.Current.Servers is { } servers)
        {
            _configurator = new(this, preset, servers);
            Show(HomePage.Presets);
            ShowPage();
        }
    }

    internal void CloseConfigurator()
    {
        _configurator = null;
        ShowPage();
    }

    internal void ReloadPresets() => _ = _presets.Load();

    /// <summary>Says what is being done, until it is done.</summary>
    public void ShowBusy(string text)
    {
        (Notice.Severity, Notice.Title, Notice.Message) = (InfoBarSeverity.Informational, text, "");
        (Notice.IsClosable, Notice.IsOpen) = (false, true);
    }

    public void ShowDone() => Notice.IsOpen = false;

    public void ShowFailure(string title, string message)
    {
        (Notice.Severity, Notice.Title, Notice.Message) = (InfoBarSeverity.Error, title, message);
        (Notice.IsClosable, Notice.IsOpen) = (true, true);
    }

    /// <summary>Asks for a saved machine by the document file in its folder.</summary>
    public async Task OpenOther()
    {
        if (await FileDialogs.Open(Content.XamlRoot, FileDialog.OpenMachine, "Open a saved machine", "Beebium machines", new[] { Client.Machines.MachineNames.Suffix }) is { } filepath)
        {
            await App.Current.OpenSaved(filepath);
        }
    }

    private bool RunOwn(WindowCommand command)
    {
        switch (command)
        {
            case WindowCommand.NewMachine:
                Show(HomePage.Presets);
                return true;
            case WindowCommand.OpenMachine:
                _ = OpenOther();
                return true;
            case WindowCommand.Connect:
                _ = ConnectDialog.Show(this);
                return true;
            case WindowCommand.CloseWindow:
                // After the key event, which the window must outlive.
                DispatcherQueue.TryEnqueue(Close);
                return true;
            default:
                return false;
        }
    }

    private void OnMachinesChanged()
    {
        _running.Refresh();
        _ = _saved.Refresh();
    }

    private void OnPageSelected(SelectorBar sender, SelectorBarSelectionChangedEventArgs args) => ShowPage();

    private void ShowPage() => Page.Content = Pages.SelectedItem is not { } selected ? _settings
        : (HomePage)Pages.Items.IndexOf(selected) switch
        {
            HomePage.Saved => _saved,
            HomePage.Running => _running,
            _ => _configurator is not null ? _configurator : _presets,
        };
}
