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
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>The questions asked about a machine as a whole.</summary>
internal static class MachineDialogs
{
    public enum Answer
    {
        Cancel,
        Yes,
        No,
    }

    public static Task<Answer> Ask(Window window, string title, string text, string yes, string? no, bool isDestructive = false) =>
        Ask(window.Content.XamlRoot, title, text, yes, no, isDestructive);

    /// <param name="isDestructive">Whether a yes loses something, and so must be meant: Return is then a cancel.</param>
    public static async Task<Answer> Ask(XamlRoot root, string title, string text, string yes, string? no, bool isDestructive = false)
    {
        var dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = title,
            Content = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap },
            PrimaryButtonText = yes,
            CloseButtonText = "Cancel",
            DefaultButton = isDestructive ? ContentDialogButton.Close : ContentDialogButton.Primary,
        };
        if (no is not null)
        {
            dialog.SecondaryButtonText = no;
        }
        return await Dialogs.Show(dialog) switch
        {
            ContentDialogResult.Primary => Answer.Yes,
            ContentDialogResult.Secondary => Answer.No,
            _ => Answer.Cancel,
        };
    }

    public static Task Tell(Window window, string title, string text) => Tell(window.Content.XamlRoot, title, text);

    public static async Task Tell(XamlRoot root, string title, string text) => await Dialogs.Show(new ContentDialog
    {
        XamlRoot = root,
        Title = title,
        Content = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true },
        CloseButtonText = "Close",
    });

    /// <summary>
    /// A machine's name, and the folder to keep it in if one is asked for. A
    /// saved machine there already is replaced only by saying so.
    /// </summary>
    /// <param name="isFolderName">Whether the name becomes a folder's, and so must be one Windows allows.</param>
    /// <returns>The name, or the machine's directory if a folder was asked for.</returns>
    public static async Task<(string Chosen, bool MayReplace)?> Name(Window window, string title, string accept, string name, FileDialog? folder, bool canReplace, bool isFolderName)
    {
        var nameBox = new TextBox { Header = "Name", Text = isFolderName ? MachineNames.ForFolder(name) : name, IsSpellCheckEnabled = false };
        var problem = new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Controls.ThemeBrush("SystemFillColorCriticalBrush") };
        var replace = new CheckBox { Content = "Replace the machine that is there" };
        var panel = new StackPanel { Spacing = 8, MinWidth = 420, Children = { nameBox } };
        var dirpath = folder is { } start ? App.Current.Dialogs.StartDirpath(start) : "";
        var dialog = new ContentDialog
        {
            XamlRoot = window.Content.XamlRoot,
            Title = title,
            Content = panel,
            PrimaryButtonText = accept,
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        string Chosen() => folder is null ? nameBox.Text.Trim() : MachineNames.DirpathFor(dirpath, nameBox.Text);
        void Check()
        {
            var fault = isFolderName ? MachineNames.Problem(nameBox.Text) : nameBox.Text.Trim().Length == 0 ? "A name is needed." : null;
            var isTaken = folder is not null && fault is null && Directory.Exists(Chosen());
            problem.Text = fault ?? (isTaken ? $"There is already something named \"{nameBox.Text.Trim()}\" there." : "");
            problem.ShowIf(problem.Text.Length > 0);
            replace.ShowIf(isTaken && canReplace);
            dialog.IsPrimaryButtonEnabled = problem.Text.Length == 0 || (isTaken && canReplace && replace.IsChecked == true);
        }
        if (folder is { } location)
        {
            var where = new TextBox { Header = "Folder", Text = dirpath, IsReadOnly = true };
            var browse = new UiButton { Content = "Browse...", VerticalAlignment = VerticalAlignment.Bottom };
            browse.Click += async (_, _) =>
            {
                if (await FileDialogs.Folder(window.Content.XamlRoot, location) is { } chosen)
                {
                    where.Text = dirpath = chosen;
                    Check();
                }
            };
            var row = new Grid { ColumnSpacing = 8, ColumnDefinitions = { new ColumnDefinition(), new ColumnDefinition { Width = GridLength.Auto } } };
            Grid.SetColumn(browse, 1);
            row.Children.Add(where);
            row.Children.Add(browse);
            panel.Children.Add(row);
        }
        panel.Children.Add(problem);
        panel.Children.Add(replace);
        nameBox.TextChanged += (_, _) =>
        {
            replace.IsChecked = false;
            Check();
        };
        replace.Click += (_, _) => Check();
        nameBox.Loaded += (_, _) => nameBox.SelectAll();
        Check();
        return await Dialogs.Show(dialog) == ContentDialogResult.Primary ? (Chosen(), replace.IsChecked == true) : null;
    }
}

/// <summary>Where the servers are, for one not on the path.</summary>
internal static class ServersDialog
{
    public static async Task Show(Window window)
    {
        var chosen = App.Current.Settings.Current.ServersDirpath;
        var folder = new TextBox { Header = "Folder of the Beebium server", PlaceholderText = "The one on the path", Text = chosen, IsReadOnly = true };
        var state = new TextBlock { TextWrapping = TextWrapping.Wrap };
        var browse = new UiButton { Content = "Browse..." };
        var clear = new UiButton { Content = "Use the Path" };
        void Check()
        {
            var found = ServerLocation.FindOnThisComputer(chosen);
            folder.Text = chosen;
            clear.IsEnabled = chosen.Length > 0;
            state.Text = found is not null ? $"The servers in {found.BinDirpath} will be used."
                : chosen.Length > 0 ? "There is no Beebium server in that folder."
                : "There is no Beebium server on the path. Install it, or choose the folder it is in.";
        }
        browse.Click += async (_, _) =>
        {
            if (await FileDialogs.Folder(window.Content.XamlRoot, FileDialog.ChooseServers) is { } dirpath)
            {
                chosen = dirpath;
                Check();
            }
        };
        clear.Click += (_, _) =>
        {
            chosen = "";
            Check();
        };
        Check();
        var answer = await Dialogs.Show(new ContentDialog
        {
            XamlRoot = window.Content.XamlRoot,
            Title = "Servers",
            Content = new StackPanel
            {
                Spacing = 8,
                MinWidth = 420,
                Children = { folder, new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { browse, clear } }, state },
            },
            PrimaryButtonText = "OK",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        });
        if (answer == ContentDialogResult.Primary)
        {
            App.Current.UseServers(chosen);
        }
    }
}
