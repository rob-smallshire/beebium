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
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>File, Connect: a machine by its address, with the recent ones offered (client specification 4.1).</summary>
internal static class ConnectDialog
{
    public static async Task Show(Window window)
    {
        var recents = App.Current.Settings.Current.Recents.Select(r => r.ToString()).ToList();
        var address = new AutoSuggestBox
        {
            Header = "Address",
            Text = new Endpoint("localhost").ToString(),
            ItemsSource = recents,
        };
        var hint = new TextBlock
        {
            Text = $"A host, or a host and a port, as in localhost:{Endpoint.DefaultPort}.",
            Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"],
            TextWrapping = TextWrapping.Wrap,
        };
        var dialog = new ContentDialog
        {
            XamlRoot = window.Content.XamlRoot,
            Title = "Connect to a machine",
            Content = new StackPanel { Spacing = 8, MinWidth = 320, Children = { address, hint } },
            PrimaryButtonText = "Connect",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        var isSubmitted = false;
        address.TextChanged += (_, e) =>
        {
            dialog.IsPrimaryButtonEnabled = Endpoint.Parse(address.Text) is not null;
            if (e.Reason == AutoSuggestionBoxTextChangeReason.UserInput)
            {
                address.ItemsSource = recents.Where(r => r.Contains(address.Text, StringComparison.OrdinalIgnoreCase)).ToList();
            }
        };
        // Return, which the box keeps from the dialog's default button.
        address.QuerySubmitted += (_, _) =>
        {
            if (Endpoint.Parse(address.Text) is not null)
            {
                isSubmitted = true;
                dialog.Hide();
            }
        };
        address.Loaded += (_, _) =>
        {
            if (FindTextBox(address) is { } box)
            {
                box.IsSpellCheckEnabled = false;
                box.SelectAll();
            }
            address.IsSuggestionListOpen = recents.Count > 0;
        };
        var result = await Dialogs.Show(dialog);
        if ((isSubmitted || result == ContentDialogResult.Primary) && Endpoint.Parse(address.Text) is { } endpoint)
        {
            App.Current.Open(endpoint);
        }
    }

    private static TextBox? FindTextBox(DependencyObject parent)
    {
        for (var i = 0; i < Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            var child = Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChild(parent, i);
            if ((child as TextBox ?? FindTextBox(child)) is { } box)
            {
                return box;
            }
        }
        return null;
    }
}
