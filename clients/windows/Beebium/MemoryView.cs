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
using Beebium.Client.Memory;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>The memory sidebar: the OS ROM, then the sideways sockets in the order the MOS tries them.</summary>
internal sealed partial class MemoryView : StackPanel, ISidebarMode
{
    private readonly MachineSession _session;
    private readonly SessionSideways _sideways;
    private readonly TextBlock _failure = Controls.Note(), _nothing = Controls.Note();
    private readonly TextBlock _osHeading = Controls.Heading("OS"), _socketsHeading = Controls.Heading("Sideways");
    private readonly StackPanel _os = new(), _sockets = new();

    public MemoryView(MachineSession session)
    {
        _session = session;
        _sideways = new SessionSideways(session, App.Current.Log);
        Spacing = 8;
        Padding = new Thickness(12);
        foreach (var part in new UIElement[] { _failure, _osHeading, _os, _socketsHeading, _sockets, _nothing })
        {
            Children.Add(part);
        }
        _sideways.Changed += Update;
        Update();
    }

    public bool IsShown { set => _sideways.IsShown = value; }

    private void Update()
    {
        _os.Children.Clear();
        _sockets.Children.Clear();
        if (_sideways.OsRom is { } rom)
        {
            _os.Children.Add(Row(rom));
        }
        foreach (var socket in _sideways.Sockets)
        {
            _sockets.Children.Add(Row(socket));
        }
        _osHeading.ShowIf(_os.Children.Count > 0);
        _socketsHeading.ShowIf(_sockets.Children.Count > 0);
        _nothing.Say(_sockets.Children.Count > 0 ? "" : _sideways.IsLoaded ? "This machine has no sideways memory." : "Loading...");
    }

    private Grid Row(SocketRow socket)
    {
        var name = new TextBlock { Text = socket.Name, TextTrimming = TextTrimming.CharacterEllipsis, VerticalAlignment = VerticalAlignment.Center };
        var label = new Grid
        {
            // Without a background only the letters would be pointed at.
            Background = new Microsoft.UI.Xaml.Media.SolidColorBrush(Microsoft.UI.Colors.Transparent),
            Children = { name },
        };
        var path = _session.IsServerLocal ? socket.ImageFilepath : "";
        var details = string.Join('\n', new[] { socket.Details, path }.Where(l => l.Length > 0));
        ToolTipService.SetToolTip(label, details.Length > 0 ? details : null);
        var priority = Cell(socket.Priority?.ToString() ?? "");
        AutomationProperties.SetName(priority, socket.Details);
        // Its place is kept where it is not, so that the columns stand.
        var padlock = new Grid { Width = 34 };
        if (socket.HasPadlock)
        {
            padlock.Children.Add(Padlock(socket.WriteProtect!));
        }
        var actions = new Grid { Width = 34 };
        if (socket.HasActions)
        {
            var more = Controls.IconButton("\uE712", $"Actions for {(socket.Name.Length > 0 ? socket.Name : $"slot {socket.Priority}")}");
            ToolTipService.SetToolTip(more, null);  // one that appears as the menu opens is taken for it
            more.Flyout = Menu(socket);
            label.ContextFlyout = Menu(socket);
            actions.Children.Add(more);
        }
        var row = Controls.Columns(6, (priority, false), (label, true), (padlock, false), (Cell(socket.Status), false), (actions, false));
        row.MinHeight = 32;
        return row;
    }

    private static TextBlock Cell(string text)
    {
        var cell = Controls.Caption(text);
        (cell.Width, cell.TextAlignment, cell.VerticalAlignment) = (30, TextAlignment.Right, VerticalAlignment.Center);
        return cell;
    }

    // It shows the server's state and asks for the other: it moves when the server says so.
    private UiButton Padlock(SidewaysProtectionGroup group)
    {
        var button = Controls.IconButton(group.WriteProtected ? "\uE72E" : "\uE785",
            group.WriteProtected ? "Allow writes to this sideways RAM" : "Write-protect this sideways RAM");
        button.Click += (_, _) => _ = Protect(group, SidewaysProtectionKind.WriteProtect, !group.WriteProtected);
        return button;
    }

    private MenuFlyout Menu(SocketRow socket)
    {
        var menu = new MenuFlyout { Placement = Microsoft.UI.Xaml.Controls.Primitives.FlyoutPlacementMode.BottomEdgeAlignedRight };
        void AddSwitch(string text, SidewaysProtectionGroup? group, SidewaysProtectionKind kind, bool isEngaged)
        {
            if (group is not null)
            {
                var item = new ToggleMenuFlyoutItem { Text = text, IsChecked = isEngaged };
                item.Click += (_, _) =>
                {
                    item.IsChecked = isEngaged;
                    _ = Protect(group, kind, !isEngaged);
                };
                menu.Items.Add(item);
            }
        }
        AddSwitch("Write-Protect", socket.WriteProtect, SidewaysProtectionKind.WriteProtect, socket.WriteProtect?.WriteProtected == true);
        AddSwitch("Hide", socket.Hide, SidewaysProtectionKind.Hide, socket.Hide?.Hidden == true);
        if (menu.Items.Count > 0)
        {
            menu.Items.Add(new MenuFlyoutSeparator());
        }
        var copy = CommandMenus.Item("Copy Path", () => Controls.Copy(socket.ImageFilepath));
        copy.IsEnabled = socket.ImageFilepath.Length > 0;
        menu.Items.Add(copy);
        var reveal = CommandMenus.Item("Show in Folder", () => FileDialogs.Reveal(socket.ImageFilepath));
        reveal.IsEnabled = _session.IsServerLocal && File.Exists(socket.ImageFilepath);
        menu.Items.Add(reveal);
        return menu;
    }

    private async Task Protect(SidewaysProtectionGroup group, SidewaysProtectionKind kind, bool isEngaged) =>
        _failure.Say(await _sideways.Protect(group, kind, isEngaged) ?? "");
}
