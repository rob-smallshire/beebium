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

using System.Diagnostics;
using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>
/// The sound sidebar (client specification 8.2): the master, then each group
/// the server reports with its own sub-master and any channels beneath it.
/// </summary>
internal sealed partial class SoundView : StackPanel
{
    private static readonly TimeSpan HealthEvery = TimeSpan.FromMilliseconds(500);

    private readonly SessionAudio _audio;
    private readonly MachineSession _session;
    private readonly GlitchWatch _glitches = new();
    private readonly List<(MixerRow Row, string[] Above)> _rows = [];
    private readonly StackPanel _groups = new() { Spacing = 14 };
    private readonly TextBlock _health = Controls.Caption();
    private readonly DispatcherTimer _timer = new() { Interval = HealthEvery };

    public SoundView(MachineSession session, SessionAudio audio)
    {
        _session = session;
        _audio = audio;
        Spacing = 14;
        Padding = new Thickness(12, 10, 12, 12);
        _health.TextWrapping = TextWrapping.Wrap;
        Children.Add(_groups);
        Children.Add(_health);
        audio.LayoutChanged += Rebuild;
        audio.Mixer.Changed += (_, _) => ShowReach();
        _timer.Tick += (_, _) => ShowHealth();
        _timer.Start();
        Rebuild();
    }

    /// <summary>The window is closing.</summary>
    public void Stop() => _timer.Stop();

    private void Rebuild()
    {
        _rows.Clear();
        _groups.Children.Clear();
        Add(_groups, Mixer.Master, "Master", 1, true);
        if (_audio.Layout is { } layout)
        {
            foreach (var group in layout.Groups)
            {
                var section = new StackPanel { Spacing = 2 };
                var control = Mixer.Group(group);
                Add(section, control, group.Name, Loudness.MaximumBoosted, true, Mixer.Master);
                foreach (var channel in group.Channels)
                {
                    var name = layout.Channels[channel].Name;
                    Add(section, Mixer.Channel(layout, channel), $"Channel {name}", 1, false, Mixer.Master, control);
                }
                _groups.Children.Add(section);
            }
        }
        ShowReach();
    }

    private void Add(StackPanel to, string control, string name, double maximum, bool isHeading, params string[] above)
    {
        var row = new MixerRow(_audio.Mixer, control, name, maximum, isHeading);
        _rows.Add((row, above));
        to.Children.Add(row);
    }

    /// <summary>A slider that nothing can be heard through is grey.</summary>
    private void ShowReach()
    {
        foreach (var (row, above) in _rows)
        {
            row.SetReach(above.All(control => !_audio.Mixer[control].IsMuted));
        }
    }

    private void ShowHealth()
    {
        var health = _audio.Health;
        var isGlitching = _glitches.Observe(health, Stopwatch.GetElapsedTime(0));
        var hasNoDevice = _session.Link is not null && _audio.Layout is not null && !_audio.HasOutput;
        _health.Text = hasNoDevice ? "There is no sound device to play on." : health.Text;
        _health.ShowIf(hasNoDevice || isGlitching);
    }
}

/// <summary>A volume: its name, mute, slider and decibels.</summary>
internal sealed partial class MixerRow : Grid
{
    private const double Detent = 0.02;
    private const string Speaker = "\uE767", SpeakerMuted = "\uE74F";
    private readonly Mixer _mixer;
    private readonly string _control;
    private readonly Slider _slider;
    private readonly UiButton _mute;
    private readonly TextBlock _loudness = Controls.Caption();

    public MixerRow(Mixer mixer, string control, string name, double maximum, bool isHeading)
    {
        (_mixer, _control) = (mixer, control);
        ColumnSpacing = 8;
        foreach (var width in new[] { GridLength.Auto, new GridLength(1, GridUnitType.Star), new GridLength(48) })
        {
            ColumnDefinitions.Add(new ColumnDefinition { Width = width });
        }
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var label = isHeading ? Controls.Heading(name) : Controls.Caption(name);
        SetColumnSpan(label, 3);
        _mute = Controls.IconButton(Speaker, "");
        _mute.Margin = Controls.IconAtEdge;
        _mute.Click += (_, _) => mixer[control] = mixer[control] with { IsMuted = !mixer[control].IsMuted };
        _slider = new Slider
        {
            Minimum = 0,
            Maximum = maximum,
            StepFrequency = 0.005,
            SmallChange = 0.025,
            Value = mixer[control].Position,
            IsThumbToolTipEnabled = false,
            VerticalAlignment = VerticalAlignment.Center,
        };
        if (maximum > 1)
        {
            // A mark at unity, where it starts and sticks a little.
            (_slider.TickFrequency, _slider.TickPlacement) = (1, Microsoft.UI.Xaml.Controls.Primitives.TickPlacement.Outside);
        }
        AutomationProperties.SetName(_slider, $"{name} volume");
        _slider.ValueChanged += (_, e) =>
        {
            var position = Math.Abs(e.NewValue - 1) < Detent ? 1 : e.NewValue;
            mixer[control] = mixer[control] with { Position = position };
        };
        SetRow(_mute, 1);
        SetRow(_slider, 1);
        SetRow(_loudness, 1);
        SetColumn(_slider, 1);
        SetColumn(_loudness, 2);
        foreach (var part in new UIElement[] { label, _mute, _slider, _loudness })
        {
            Children.Add(part);
        }
        AutomationProperties.SetName(this, name);
        SetReach(true);
    }

    /// <param name="isHeard">Nothing above this one is muted.</param>
    public void SetReach(bool isHeard)
    {
        var (position, isMuted) = _mixer[_control];
        _slider.IsEnabled = isHeard && !isMuted;
        ((FontIcon)_mute.Content).Glyph = isMuted ? SpeakerMuted : Speaker;
        var action = isMuted ? "Unmute" : "Mute";
        AutomationProperties.SetName(_mute, $"{action} {AutomationProperties.GetName(this)}");
        ToolTipService.SetToolTip(_mute, action);
        _loudness.Text = Loudness.Text(position);
        _loudness.Foreground = Controls.ThemeBrush(position > 1 ? "SystemFillColorCautionBrush" : "TextFillColorSecondaryBrush");
    }
}
