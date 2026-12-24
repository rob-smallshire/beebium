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

using Beebium.Client.Audio;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;

namespace Beebium;

/// <summary>
/// How loud a live input is, from -60 dB to full scale: the level, the held
/// peak, a tick where the peak should sit, and a red mark while it clips.
/// </summary>
internal sealed partial class LevelMeterView : Canvas
{
    private const double BarTop = 4, BarHeight = 5, MarkWidth = 8, Gap = 4;
    private static readonly TimeSpan DrawnEvery = TimeSpan.FromMilliseconds(33);

    private readonly Func<(double Bar, double Peak, bool IsClipping)> _level;
    private readonly DispatcherTimer _timer = new() { Interval = DrawnEvery };
    private readonly Rectangle _track = Bar("ControlStrongFillColorDefaultBrush"), _bar = Bar("AccentFillColorDefaultBrush"),
        _peak = Line("TextFillColorPrimaryBrush"), _target = Line("TextFillColorSecondaryBrush");
    private readonly Rectangle _clip = new()
    {
        Width = MarkWidth, Height = BarHeight + 4,
        Fill = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 0xE0, 0x3A, 0x3A)),
    };

    public LevelMeterView(Func<(double Bar, double Peak, bool IsClipping)> level)
    {
        _level = level;
        Height = BarTop + BarHeight + BarTop;
        Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent);
        AutomationProperties.SetName(this, "Input level");
        ToolTipService.SetToolTip(this,
            "The live input's level. Keep the held peak near the tick, and turn the source down if the red mark appears.");
        foreach (var part in new[] { _track, _bar, _target, _peak, _clip })
        {
            Children.Add(part);
        }
        SetTop(_target, 0);
        _target.Height = Height;
        SetTop(_clip, BarTop - 2);
        SizeChanged += (_, _) => Draw();
        _timer.Tick += (_, _) => Draw();
        Unloaded += (_, _) => _timer.Stop();
        SetRunning(false);
    }

    public void SetRunning(bool isRunning)
    {
        this.ShowIf(isRunning);
        if (isRunning != _timer.IsEnabled)
        {
            if (isRunning)
            {
                _timer.Start();
            }
            else
            {
                _timer.Stop();
            }
        }
    }

    private void Draw()
    {
        var span = Math.Max(1, ActualWidth - MarkWidth - Gap);
        var (bar, peak, isClipping) = _level();
        _track.Width = span;
        _bar.Width = span * LevelMeter.Fraction(bar);
        SetLeft(_target, span * LevelMeter.Fraction(LevelMeter.Target));
        SetLeft(_peak, (span * LevelMeter.Fraction(peak)) - _peak.Width);
        _peak.ShowIf(peak > LevelMeter.Floor);
        SetLeft(_clip, span + Gap);
        _clip.ShowIf(isClipping);
        AutomationProperties.SetItemStatus(this, $"{peak:0} dB{(isClipping ? ", clipping" : "")}");
    }

    private static Rectangle Bar(string brush)
    {
        var bar = new Rectangle { Height = BarHeight, RadiusX = 2, RadiusY = 2, Fill = Controls.ThemeBrush(brush) };
        SetTop(bar, BarTop);
        return bar;
    }

    private static Rectangle Line(string brush)
    {
        var line = new Rectangle { Width = 2, Height = BarHeight + 4, Fill = Controls.ThemeBrush(brush) };
        SetTop(line, BarTop - 2);
        return line;
    }
}
