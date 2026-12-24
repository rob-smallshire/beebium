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
using Beebium.Client.Network;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Windows.System;

namespace Beebium;

/// <summary>The machine on the Econet: its connection, its station and its transport's panel (client specification 12.4).</summary>
internal sealed partial class NetworkView : StackPanel, ISidebarMode
{
    private readonly SessionEconet _econet;
    private readonly ExtensionPanels _panels;
    private readonly Func<string> _breakKey;
    private readonly TextBlock _nothing = Controls.Note(), _connection = new(), _station = new(), _pending = Controls.Note();
    private readonly TextBlock _collision = Controls.Note(), _lost = Controls.Note("The machine no longer tells of its Econet."), _transportsFailure = Controls.Note();
    private readonly TextBlock _problem = Controls.Note(), _effect = Controls.Note();
    private readonly InfoBar _paused = new()
    {
        Severity = InfoBarSeverity.Warning,
        IsClosable = false,
        Title = "Econet is cut off",
        Message = "The network is a real one, which needs the machine to run in real time. The Processor mode sets the speed.",
    };
    private readonly UiButton _edit = Controls.IconButton("\uE70F", "Change the station number"), _break = new();
    private readonly TextBox _field = new() { Header = "Station number", AllowFocusOnInteraction = true, IsSpellCheckEnabled = false };
    private readonly StackPanel _status = new() { Spacing = 8 }, _editor = new() { Spacing = 8 }, _transports = new() { Spacing = 8 };

    /// <param name="breakKey">The host's key for Break, as it is called; empty when it has none.</param>
    /// <param name="pressBreak">Presses the machine's Break key.</param>
    /// <param name="leave">Gives the keyboard back to the machine.</param>
    public NetworkView(MachineSession session, Func<string> breakKey, Action pressBreak, Action leave)
    {
        (_econet, _panels, _breakKey) = (new SessionEconet(session, App.Current.Log), new ExtensionPanels(session), breakKey);
        Spacing = 8;
        Padding = new Thickness(12);
        _collision.Foreground = _problem.Foreground = Controls.ThemeBrush("SystemFillColorCautionBrush");
        _connection.VerticalAlignment = _station.VerticalAlignment = _pending.VerticalAlignment = VerticalAlignment.Center;

        var save = new UiButton { Content = "Save", Style = (Style)Application.Current.Resources["AccentButtonStyle"] };
        var cancel = new UiButton { Content = "Cancel" };
        _editor.Children.Add(_field);
        _editor.Children.Add(_problem);
        _editor.Children.Add(_effect);
        _editor.Children.Add(new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Children = { save, cancel } });
        _editor.ShowIf(false);

        _status.Children.Add(_paused);
        _status.Children.Add(Controls.Columns(8, (new TextBlock { Text = "Connection" }, true), (_connection, false)));
        _status.Children.Add(Controls.Columns(8, (new TextBlock { Text = "Station", VerticalAlignment = VerticalAlignment.Center }, true),
            (_station, false), (_pending, false), (_break, false), (_edit, false)));
        foreach (var part in new UIElement[] { _editor, _collision, _lost, _transportsFailure, _transports })
        {
            _status.Children.Add(part);
        }
        Children.Add(_nothing);
        Children.Add(_status);

        void Close()
        {
            _editor.ShowIf(false);
            leave();
        }
        async Task Save()
        {
            var (station, problem) = _econet.Read(_field.Text);
            _problem.Say(station is { } number ? await _econet.SetStation(number) ?? "" : problem);
            if (_problem.Text.Length == 0)
            {
                Close();
            }
        }
        _edit.Click += (_, _) => Edit();
        save.Click += (_, _) => _ = Save();
        cancel.Click += (_, _) => Close();
        _field.KeyDown += (_, e) =>
        {
            if (e.Key is VirtualKey.Enter or VirtualKey.Escape)
            {
                e.Handled = true;
                if (e.Key == VirtualKey.Enter)
                {
                    _ = Save();
                }
                else
                {
                    Close();
                }
            }
        };
        _break.Click += (_, _) => pressBreak();
        _econet.Changed += Update;
        Update();
    }

    public bool IsShown { set => _econet.IsShown = _panels.IsShown = value; }

    private void Edit()
    {
        _field.Text = $"{_econet.Station}";
        _field.PlaceholderText = $"{_econet.Status?.StationMin} to {_econet.Status?.StationMax}";
        _problem.Say("");
        _effect.Say(_breakKey() is { Length: > 0 } key ? $"The machine takes a new number at its next Break ({key})." : "The machine takes a new number at its next Break.");
        _editor.ShowIf(true);
        _field.Focus(FocusState.Programmatic);
        _field.SelectAll();
    }

    private void Update()
    {
        _nothing.Say(_econet.IsFitted ? "" : _econet.Status is not null ? "This machine has no Econet."
            : _econet.IsLost ? "The machine does not tell of its Econet." : "Loading...");
        _status.ShowIf(_econet.IsFitted);
        _paused.ShowIf(_econet.IsPausedBySpeed);
        _paused.IsOpen = _econet.IsPausedBySpeed;
        _connection.Text = _econet.Connection;
        _station.Text = $"{_econet.Station}";
        _station.Opacity = _connection.Opacity = _econet.IsLost ? 0.5 : 1;
        _pending.Say(_econet.PendingStation is { } pending ? $"then {pending}" : "");
        _break.ShowIf(_econet.PendingStation is not null);
        _break.Content = _breakKey() is { Length: > 0 } key ? key : "Break";
        AutomationProperties.SetName(_break, "Press Break");
        ToolTipService.SetToolTip(_break, $"The machine takes the number {_econet.PendingStation} at its next Break. Click to press Break.");
        _edit.IsEnabled = _break.IsEnabled = !_econet.IsLost;
        _collision.Say(_econet.Collision);
        ToolTipService.SetToolTip(_collision, "The first of them on the network keeps the number. Give each machine its own.");
        _lost.ShowIf(_econet.IsLost);
        _transportsFailure.Say(_econet.TransportsFailure.Length > 0 ? $"The network connections could not be listed: {_econet.TransportsFailure}" : "");
        var ids = _econet.Transports.Where(t => t.HasUi).Select(t => t.Id).ToList();
        if (!ids.SequenceEqual(_transports.Children.Cast<FrameworkElement>().Select(p => (string)p.Tag)))
        {
            var panels = _panels.For(ids);
            foreach (var id in ids)
            {
                panels[id].Tag = id;
                _transports.Children.Add(panels[id]);
            }
        }
    }
}
