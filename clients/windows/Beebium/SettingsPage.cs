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
using Beebium.Client.Servers;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>
/// The settings that are the application's and no one machine's (client
/// specification 13.3). As in Windows' own, each holds as soon as it is made.
/// </summary>
internal sealed partial class SettingsPage : UserControl
{
    private readonly TextBlock _servers = Controls.Note("-");
    private readonly TextBlock _otherVersion = Controls.Note();
    private readonly UiButton _useDefault = new() { Content = "Use the Default" };

    public SettingsPage()
    {
        _otherVersion.Foreground = Controls.ThemeBrush("SystemFillColorCautionBrush");
        var browse = new UiButton { Content = "Browse..." };
        browse.Click += (_, _) => _ = ChooseServers();
        ToolTipService.SetToolTip(_useDefault, "Use the Beebium server installed with this application, or else the one on the path");
        _useDefault.Click += (_, _) => UseServers("");

        var video = new VideoView(App.Current.Settings.Current.Video) { Padding = new Thickness(0), Width = 280 };
        video.Changed += () => App.Current.Settings.UpdateOften(s => s with { Video = video.Settings });

        var folder = new UiButton { Content = "Open Folder" };
        folder.Click += (_, _) => App.Current.RevealMappings();

        var cards = new StackPanel
        {
            Spacing = 4,
            MaxWidth = 800,
            Children =
            {
                new TextBlock { Text = "Settings", Style = (Style)Application.Current.Resources["SubtitleTextBlockStyle"], Margin = new Thickness(0, 4, 0, 8) },
                Card("Beebium server", new StackPanel { Children = { _servers, _otherVersion } }, new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { _useDefault, browse } }),
                Card("Video in new windows", Controls.Note("Windows already open stay as they are. Each has its own in its Video sidebar."), video),
                Card("Keyboard mappings", Controls.Note("A mapping file put in this folder is offered in the Keyboard sidebar when that is next shown."), folder),
            },
        };
        Content = new ScrollViewer { Content = cards };
        ShowServers();
    }

    private static Border Card(string title, UIElement about, FrameworkElement control)
    {
        control.VerticalAlignment = VerticalAlignment.Center;
        return new Border
        {
            Background = Controls.ThemeBrush("CardBackgroundFillColorDefaultBrush"),
            BorderBrush = Controls.ThemeBrush("CardStrokeColorDefaultBrush"),
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(4),
            Padding = new Thickness(16),
            Child = Controls.Columns(24, (new StackPanel { VerticalAlignment = VerticalAlignment.Center, Children = { new TextBlock { Text = title }, about } }, true), (control, false)),
        };
    }

    private async Task ChooseServers()
    {
        if (await FileDialogs.Folder(XamlRoot, FileDialog.ChooseServers) is { } dirpath)
        {
            UseServers(dirpath);
        }
    }

    private void UseServers(string dirpath)
    {
        App.Current.UseServers(dirpath);
        ShowServers();
    }

    private void ShowServers()
    {
        var chosen = App.Current.Settings.Current.ServersDirpath;
        _useDefault.IsEnabled = chosen.Length > 0;
        _servers.Text = App.Current.Servers is { } found ? $"The one in {found.BinDirpath} is used."
            : chosen.Length > 0 ? $"There is no Beebium server in {chosen}."
            : "No Beebium server was found with this application or on the path. Install it, or choose the folder it is in.";
        _ = ShowVersion();
    }

    private async Task ShowVersion()
    {
        _otherVersion.Say("");
        // Others may be chosen before these have answered.
        if (App.Current.Servers is { } servers && await ServerVersion.Of(servers, ServerCommand.Run) is { } version && servers == App.Current.Servers)
        {
            _otherVersion.Say(ServerVersion.Notice(version, AppVersion.Number));
        }
    }
}
