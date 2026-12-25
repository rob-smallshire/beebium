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
using Beebium.Client.Machines;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>
/// The processor's sidebar: how fast the machine is to run, and how fast it
/// does (client specification 5.6), and which server runs it (4.2a).
/// </summary>
internal sealed partial class ProcessorView : StackPanel, ISidebarMode
{
    private readonly SessionSpeed _speed;
    private readonly SpeedControl _control = new();
    private readonly ToggleSwitch _unlimited = new() { OnContent = "", OffContent = "", MinWidth = 0 };
    private readonly InfoBar _warning = new()
    {
        Severity = InfoBarSeverity.Warning,
        IsClosable = false,
        Title = "Econet is cut off",
        Message = "The Econet connection is to a real network, which needs the machine to run in real time.",
    };
    private readonly MachineSession _session;
    private readonly TextBlock _version = Controls.Note(), _build = Controls.Note(), _otherVersion = Controls.Caution();
    private bool _isShowing;

    public ProcessorView(MachineSession session)
    {
        _session = session;
        _speed = new(session, App.Current.Log);
        Spacing = 10;
        Padding = new Thickness(12);
        AutomationProperties.SetName(_unlimited, "Unlimited");
        ToolTipService.SetToolTip(_unlimited, "Run the machine as fast as this computer can");
        var unlimited = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12 };
        unlimited.Children.Add(new TextBlock { Text = "Unlimited", VerticalAlignment = VerticalAlignment.Center });
        unlimited.Children.Add(_unlimited);
        // For a bug report to quote.
        _version.IsTextSelectionEnabled = _build.IsTextSelectionEnabled = true;
        var server = new StackPanel { Spacing = 2, Children = { _version, _build, _otherVersion } };
        foreach (var part in new UIElement[] { Controls.Heading("Emulation Speed"), _control, unlimited, _warning, Controls.Heading("Server"), server })
        {
            Children.Add(part);
        }
        _control.Chosen += multiplier => _ = _speed.Set(multiplier);
        _unlimited.Toggled += (_, _) =>
        {
            if (!_isShowing)
            {
                _ = _speed.SetUnlimited(_unlimited.IsOn);
            }
        };
        _speed.Changed += Update;
        Update();
        session.Connected += ShowServer;
        ShowServer();
    }

    private void ShowServer()
    {
        var (version, build) = (_session.Info.ServerVersion, _session.Info.BuildId);
        _version.Say(version.Length > 0 ? $"Beebium {version}" : "");
        _build.Say(build.Length > 0 ? $"Build {build}" : "");
        _otherVersion.Say(_session.VersionNotice);
    }

    public bool IsShown { set => _speed.IsShown = value; }

    private void Update()
    {
        _isShowing = true;
        _unlimited.IsOn = _speed.IsUnlimited;
        _isShowing = false;
        _control.Show(_speed.Scale, _speed.Multiplier, _speed.IsUnlimited, _speed.Achieved);
        _warning.IsOpen = _speed.IsEconetCutOff;
    }
}
