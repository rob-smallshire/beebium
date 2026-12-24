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
using Beebium.Client.Keyboard;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;
using Windows.UI.Core;

namespace Beebium;

/// <summary>
/// The menus both windows have, and their shortcuts. The shortcuts are
/// matched here from the table and only named in the menus: a
/// KeyboardAccelerator would see the machine's keys before the display does.
/// </summary>
internal static class CommandMenus
{
    public static MenuFlyoutItem Item(string text, Action run, WindowCommand? command = null)
    {
        var item = new MenuFlyoutItem { Text = text };
        if (command is { } shortcut)
        {
            item.KeyboardAcceleratorTextOverride = WindowShortcuts.For(shortcut).Text;
        }
        item.Click += (_, _) => run();
        return item;
    }

    public static MenuBarItem File(Window window) => Menu("File",
        new MenuFlyoutItem { Text = "New Machine...", IsEnabled = false },
        Item("Machines", App.Current.ShowHome, WindowCommand.ShowMachines),
        Item("Connect...", () => ShowConnect(window), WindowCommand.Connect),
        new MenuFlyoutSeparator(),
        Item("Close Window", window.Close, WindowCommand.CloseWindow));

    public static MenuBarItem Help(Window window) => Menu("Help",
        Item("About Beebium", () => _ = AboutDialog.Show(window)));

    public static MenuBarItem Menu(string title, params MenuFlyoutItemBase[] items)
    {
        var menu = new MenuBarItem { Title = title };
        foreach (var item in items)
        {
            menu.Items.Add(item);
        }
        return menu;
    }

    /// <summary>
    /// Runs the shortcut a key press is, if any. <paramref name="runOwn"/>
    /// has the commands that are one window's alone.
    /// </summary>
    public static bool RunShortcut(Window window, KeyRoutedEventArgs e, Func<WindowCommand, bool> runOwn)
    {
        if (e.KeyStatus.WasKeyDown || WindowShortcuts.Match(HeldNow(), e.Key.ToString()) is not { } command)
        {
            return false;
        }
        if (runOwn(command))
        {
            return true;
        }
        switch (command)
        {
            case WindowCommand.ShowMachines:
                App.Current.ShowHome();
                return true;
            case WindowCommand.Connect:
                ShowConnect(window);
                return true;
            case WindowCommand.CloseWindow:
                // After the key event, which the window must outlive.
                window.DispatcherQueue.TryEnqueue(window.Close);
                return true;
            default:
                return false;
        }
    }

    private static void ShowConnect(Window window) => _ = ConnectDialog.Show(window);

    private static HostModifiers HeldNow()
    {
        static bool IsDown(VirtualKey key) => InputKeyboardSource.GetKeyStateForCurrentThread(key).HasFlag(CoreVirtualKeyStates.Down);
        return (IsDown(VirtualKey.Shift) ? HostModifiers.Shift : 0)
            | (IsDown(VirtualKey.Control) ? HostModifiers.Control : 0)
            | (IsDown(VirtualKey.Menu) ? HostModifiers.Alt : 0)
            | (IsDown(VirtualKey.LeftWindows) || IsDown(VirtualKey.RightWindows) ? HostModifiers.Meta : 0);
    }
}
