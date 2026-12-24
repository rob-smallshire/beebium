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
using Microsoft.UI.Xaml.Input;

namespace Beebium;

/// <summary>The processor's sidebar: how fast the machine is to run, and how fast it does (client specification 5.6).</summary>
internal sealed partial class ProcessorView : StackPanel, ISidebarMode
{
    // The slider goes by doublings, a quarter of one at a time.
    private const double Slowest = -2, Fastest = 4;
    private readonly SessionSpeed _speed;
    private readonly Slider _slider = new() { Header = "Emulation speed", Minimum = Slowest, Maximum = Fastest, StepFrequency = 0.25, TickFrequency = 1, TickPlacement = Microsoft.UI.Xaml.Controls.Primitives.TickPlacement.Outside, ThumbToolTipValueConverter = new SpeedName() };
    private readonly TextBlock _asked = new(), _achieved = Controls.Note();
    private readonly CheckBox _unlimited = new() { Content = "As fast as this computer can" };
    private readonly UiButton _real = new() { Content = "Real Time" };
    private readonly InfoBar _warning = new()
    {
        Severity = InfoBarSeverity.Warning,
        IsClosable = false,
        Title = "Econet is cut off",
        Message = "The Econet connection is to a real network, which needs the machine to run in real time.",
    };
    private bool _isShowing, _isHeld;

    public ProcessorView(MachineSession session)
    {
        _speed = new(session, App.Current.Log);
        Spacing = 10;
        Padding = new Thickness(12);
        AutomationProperties.SetName(_unlimited, "Unlimited speed");
        foreach (var part in new UIElement[] { _slider, _asked, _achieved, _unlimited, _real, _warning })
        {
            Children.Add(part);
        }
        _slider.ValueChanged += (_, e) =>
        {
            if (!_isShowing)
            {
                _ = _speed.Set(Math.Pow(2, e.NewValue));
            }
        };
        // The slider has dealt with these itself.
        _slider.AddHandler(PointerPressedEvent, new PointerEventHandler((_, _) => _isHeld = true), handledEventsToo: true);
        _slider.AddHandler(PointerCaptureLostEvent, new PointerEventHandler((_, _) => _isHeld = false), handledEventsToo: true);
        _unlimited.Click += (_, _) => _ = _speed.SetUnlimited(_unlimited.IsChecked == true);
        _real.Click += (_, _) => _ = _speed.Set(1);
        _speed.Changed += Update;
        Update();
    }

    public bool IsShown { set => _speed.IsShown = value; }

    private void Update()
    {
        _isShowing = true;
        // Under the user's hand it is theirs: the server's last word may be the one before.
        if (!_isHeld)
        {
            _slider.Value = Math.Clamp(Math.Log2(_speed.Multiplier), Slowest, Fastest);
        }
        _slider.IsEnabled = !_speed.IsUnlimited;
        _unlimited.IsChecked = _speed.IsUnlimited;
        _isShowing = false;
        _asked.Text = _speed.IsUnlimited ? "Asked for: unlimited" : $"Asked for: {SessionSpeed.Name(_speed.Multiplier)}";
        _achieved.Say(_speed.Achieved is { } achieved ? $"Achieved: {SessionSpeed.Name(achieved)}" : "");
        _real.IsEnabled = _speed.IsUnlimited || _speed.Multiplier != 1;
        _warning.IsOpen = _speed.IsEconetCutOff;
    }

    private sealed partial class SpeedName : Microsoft.UI.Xaml.Data.IValueConverter
    {
        public object Convert(object value, Type targetType, object parameter, string language) => SessionSpeed.Name(Math.Pow(2, (double)value));

        public object ConvertBack(object value, Type targetType, object parameter, string language) => throw new NotSupportedException();
    }
}
