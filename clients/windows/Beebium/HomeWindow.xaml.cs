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

using Beebium.Client.Discovery;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.Graphics;

namespace Beebium;

/// <summary>One line of the list of machines.</summary>
public sealed class MachineRow
{
    public MachineRow(DiscoveredMachine machine, bool isOpen)
    {
        Machine = machine;
        Name = machine.Name;
        Detail = string.Join(", ", new[] { machine.ModelName, machine.IsOnThisHost ? "on this computer" : "on the network", machine.Endpoint.ToString() }
            .Where(part => part.Length > 0));
        State = isOpen ? "Connected" : "";
    }

    internal DiscoveredMachine Machine { get; }
    public string Name { get; }
    public string Detail { get; }
    public string State { get; }
}

/// <summary>The client's own window: the machines running on this computer and the network.</summary>
public sealed partial class HomeWindow : Window
{
    public HomeWindow()
    {
        InitializeComponent();
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "Assets", "beebium.ico"));
        var scale = Native.ScaleOf(this);
        AppWindow.Resize(new SizeInt32((int)(520 * scale), (int)(560 * scale)));
        Menus.Items.Add(CommandMenus.File(this));
        Menus.Items.Add(CommandMenus.Help(this));
        Root.PreviewKeyDown += (_, e) => e.Handled = CommandMenus.RunShortcut(this, e, _ => false);
        App.Current.MachinesChanged += Refresh;
        Closed += (_, _) => App.Current.MachinesChanged -= Refresh;
        Refresh();
    }

    private void Refresh()
    {
        var machines = App.Current.Machines;
        Summary.Text = !App.Current.IsBrowsing ? "This computer cannot look for machines on the network. Use Connect and give an address."
            : machines.Count == 0 ? "Looking for machines on this computer and the network."
            : "Choose a machine to connect to it.";
        MachinesList.ItemsSource = machines.Select(m => new MachineRow(m, App.Current.WindowFor(m) is { IsEnded: false })).ToList();
    }

    private void OnMachineClicked(object sender, ItemClickEventArgs e) => App.Current.Open(((MachineRow)e.ClickedItem).Machine);
}
