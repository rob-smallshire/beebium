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

using Beebium.Client.Connection;
using Beebium.Client.Discovery;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>
/// File, Connect to Machine (client specification 4.1): the machines found,
/// by name, over the address of the one to connect to. Choosing one fills
/// that in; any other can be typed, or be one of the recent.
/// </summary>
internal sealed partial class ConnectDialog : ContentDialog
{
    private readonly ListView _list = new() { Height = 200, SelectionMode = ListViewSelectionMode.Single };
    private readonly TextBlock _nothing = Controls.Note("-");
    private readonly TextBox _address = new() { Text = new Endpoint("localhost").ToString(), IsSpellCheckEnabled = false };
    private bool _isFilling, _isAccepted, _isFocused;

    private ConnectDialog(XamlRoot root)
    {
        XamlRoot = root;
        Title = "Connect to Machine";
        (PrimaryButtonText, CloseButtonText, DefaultButton) = ("Connect", "Cancel", ContentDialogButton.Primary);
        // Else a dialog made of a class of its own has none of a dialog's looks.
        Style = (Style)Application.Current.Resources["DefaultContentDialogStyle"];

        AutomationProperties.SetName(_list, "Discovered Machines");
        AutomationProperties.SetName(_address, "Address");
        (_nothing.TextAlignment, _nothing.VerticalAlignment, _nothing.Margin) = (TextAlignment.Center, VerticalAlignment.Center, new Thickness(24));
        var frame = new Border
        {
            Child = new Grid { Children = { _list, _nothing } },
            BorderBrush = Controls.ThemeBrush("CardStrokeColorDefaultBrush"),
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(4),
        };
        var recent = Controls.IconButton("\uE70D", "Recent addresses");
        ToolTipService.SetToolTip(recent, "Recent addresses");
        var recents = App.Current.Settings.Current.Recents;
        var menu = new MenuFlyout { Placement = Microsoft.UI.Xaml.Controls.Primitives.FlyoutPlacementMode.BottomEdgeAlignedRight };
        foreach (var endpoint in recents)
        {
            menu.Items.Add(CommandMenus.Item(endpoint.ToString(), () => _address.Text = endpoint.ToString()));
        }
        recent.Flyout = menu;
        recent.IsEnabled = recents.Count > 0;
        Content = new StackPanel
        {
            Spacing = 8,
            MinWidth = 440,
            Children = { Controls.Caption("Discovered Machines"), frame, Controls.Caption("Address"), Controls.Columns(4, (_address, true), (recent, false)) },
        };

        _list.SelectionChanged += (_, _) =>
        {
            if (!_isFilling && Chosen is { } machine)
            {
                _address.Text = machine.Endpoint.ToString();
            }
        };
        _address.TextChanged += (_, _) =>
        {
            IsPrimaryButtonEnabled = Endpoint.Parse(_address.Text) is not null;
            Mark();
        };
        // The dialog gives the focus to the first thing in it. What is typed is an address.
        _list.GettingFocus += (_, e) =>
        {
            if (!_isFocused && e.TrySetNewFocusedElement(_address))
            {
                e.Handled = true;
            }
            _isFocused = true;
        };
        _address.GotFocus += (_, _) =>
        {
            _isFocused = true;
            _address.SelectAll();
        };
        App.Current.MachinesChanged += Fill;
        Closed += (_, _) => App.Current.MachinesChanged -= Fill;
        Fill();
    }

    private DiscoveredMachine? Chosen => (_list.SelectedItem as FrameworkElement)?.Tag as DiscoveredMachine;

    public static async Task Show(Window window)
    {
        var dialog = new ConnectDialog(window.Content.XamlRoot);
        var result = await Dialogs.Show(dialog);
        if (!dialog._isAccepted && result != ContentDialogResult.Primary)
        {
            return;
        }
        if (dialog.Chosen is { } machine)
        {
            App.Current.Open(machine);
        }
        else if (Endpoint.Parse(dialog._address.Text) is { } endpoint)
        {
            App.Current.Open(endpoint);
        }
    }

    private void Fill()
    {
        var machines = App.Current.Machines;
        _isFilling = true;
        _list.Items.Clear();
        foreach (var (title, isHere) in new[] { ("This Computer", true), ("Network", false) })
        {
            var members = machines.Where(m => m.IsOnThisHost == isHere).ToList();
            if (members.Count > 0)
            {
                _list.Items.Add(new ListViewItem { Content = Controls.Caption(title), IsEnabled = false, MinHeight = 28 });
            }
            foreach (var machine in members)
            {
                var row = RunningMachinesPage.RowFor(machine, machine.ModelName, isHere ? "" : machine.Endpoint.Host);
                row.Background = new Microsoft.UI.Xaml.Media.SolidColorBrush(Microsoft.UI.Colors.Transparent);
                row.DoubleTapped += (_, _) =>
                {
                    _isAccepted = true;
                    Hide();
                };
                _list.Items.Add(row);
            }
        }
        _isFilling = false;
        _nothing.Say(machines.Count > 0 ? ""
            : App.Current.IsBrowsing ? "No machines have been found on this computer or the network. Start one with --advertise, or enter an address below."
            : "This computer cannot look for machines on the network. Enter an address below.");
        Mark();
    }

    // The machine whose address it is, if it is one of those found, is the one marked.
    private void Mark()
    {
        var endpoint = Endpoint.Parse(_address.Text);
        _isFilling = true;
        if (Chosen is null || Chosen.Endpoint != endpoint)
        {
            _list.SelectedItem = _list.Items.OfType<FrameworkElement>().FirstOrDefault(i => i.Tag is DiscoveredMachine machine && machine.Endpoint == endpoint);
        }
        _isFilling = false;
    }
}
