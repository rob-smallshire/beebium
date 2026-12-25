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

using Beebium.Client.Display;
using Beebium.Client.Indicators;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.Globalization.NumberFormatting;
using Windows.System;

namespace Beebium;

/// <summary>
/// How a picture is shown (client specification 6.3, 6.6): a window's own in
/// its sidebar, a new window's in the settings.
/// </summary>
internal sealed partial class VideoView : StackPanel
{
    private readonly RadioButton _authentic = new() { Content = "Authentic" }, _crisp = new() { Content = "Crisp" };
    private readonly Dictionary<string, RadioButton> _styles = [];
    private readonly StackPanel _edgeMargin;
    private readonly NumberBox _margin = new()
    {
        Maximum = VideoSettings.MaxEdgeMarginPercent,
        SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline,
        NumberFormatter = new Percent(),
        // A number is typed in it, though little else of the sidebar takes the keyboard.
        AllowFocusOnInteraction = true,
    };
    private readonly ColourButton _marginColour = new("Edge margin colour"), _boxing = new("Boxing colour");
    private readonly UiButton _marginReset, _marginColourReset, _boxingReset;
    private bool _isShowing;

    /// <param name="leave">Gives the keyboard back when a number has been typed.</param>
    public VideoView(VideoSettings settings, Action? leave = null)
    {
        Settings = settings;
        Spacing = 8;
        Padding = new Thickness(12);
        ToolTipService.SetToolTip(_authentic, "The slightly narrow pixels of a television.");
        ToolTipService.SetToolTip(_crisp, "Square pixels.");
        AutomationProperties.SetName(_margin, "Edge margin size");
        _marginReset = Reset("edge margin size", s => s with { EdgeMarginPercent = VideoSettings.Default.EdgeMarginPercent });
        _marginColourReset = Reset("edge margin colour", s => s with { EdgeMarginColour = VideoSettings.Default.EdgeMarginColour });
        _boxingReset = Reset("boxing colour", s => s with { BoxingColour = VideoSettings.Default.BoxingColour });
        foreach (var style in DisplayStyle.All)
        {
            var choice = _styles[style.Id] = new RadioButton { Content = style.Name };
            ToolTipService.SetToolTip(choice, style.Description);
            choice.Click += (_, _) => Set(Settings with { StyleId = style.Id });
        }
        _edgeMargin = new StackPanel
        {
            Spacing = 8,
            Children = { Controls.Caption("Edge margin"), Row("Size", _margin, _marginReset), Row("Colour", _marginColour, _marginColourReset), Controls.Divider() },
        };
        foreach (var part in new UIElement[]
        {
            Controls.Caption("Pixels"), Controls.Columns(8, (_authentic, true), (_crisp, true)),
            Controls.Divider(),
            Controls.Caption("Display Style"), Controls.Columns(8, _styles.Values.Select(choice => ((UIElement)choice, true)).ToArray()),
            Controls.Divider(),
            _edgeMargin,
            Row("Boxing Colour", _boxing, _boxingReset),
        })
        {
            Children.Add(part);
        }
        _authentic.Click += (_, _) => Set(Settings with { Pixels = PixelShape.Authentic });
        _crisp.Click += (_, _) => Set(Settings with { Pixels = PixelShape.Crisp });
        _margin.ValueChanged += (_, e) =>
        {
            if (double.IsNaN(e.NewValue))
            {
                Update();  // emptied: what it was
            }
            else
            {
                Set(Settings with { EdgeMarginPercent = (int)Math.Round(e.NewValue) });
            }
        };
        // The box itself has dealt with the key by then.
        _margin.AddHandler(KeyUpEvent, new KeyEventHandler((_, e) =>
        {
            if (e.Key is VirtualKey.Enter or VirtualKey.Escape)
            {
                leave?.Invoke();
            }
        }), handledEventsToo: true);
        _marginColour.Chosen += colour => Set(Settings.WithEdgeMargin(colour));
        _boxing.Chosen += colour => Set(Settings.WithBoxing(colour));
        Update();
    }

    public event Action? Changed;

    public VideoSettings Settings { get; private set; }

    private static Grid Row(string name, UIElement control, UiButton reset) =>
        Controls.Columns(4, (new TextBlock { Text = name, VerticalAlignment = VerticalAlignment.Center }, true), (control, false), (reset, false));

    private UiButton Reset(string what, Func<VideoSettings, VideoSettings> change)
    {
        var button = Controls.IconButton("\uE7A7", $"Restore the default {what}");
        ToolTipService.SetToolTip(button, "Restore the default");
        button.Click += (_, _) => Set(change(Settings));
        return button;
    }

    private void Set(VideoSettings settings)
    {
        if (!_isShowing && settings != Settings)
        {
            Settings = settings;
            Update();
            Changed?.Invoke();
        }
    }

    private void Update()
    {
        _isShowing = true;
        (_authentic.IsChecked, _crisp.IsChecked) = (Settings.Pixels == PixelShape.Authentic, Settings.Pixels == PixelShape.Crisp);
        foreach (var (id, choice) in _styles)
        {
            choice.IsChecked = id == Settings.Style().Id;
        }
        _edgeMargin.ShowIf(Settings.Style().HasEdgeMargin);
        _margin.Value = Settings.EdgeMarginPercent;
        _marginColour.Show(Settings.EdgeMargin());
        _boxing.Show(Settings.Boxing());
        _marginReset.IsEnabled = Settings.EdgeMarginPercent != VideoSettings.Default.EdgeMarginPercent;
        _marginColourReset.IsEnabled = Settings.EdgeMargin() != VideoSettings.Default.EdgeMargin();
        _boxingReset.IsEnabled = Settings.Boxing() != VideoSettings.Default.Boxing();
        _isShowing = false;
    }

    /// <summary>Whole hundredths, shown and typed with or without their sign.</summary>
    private sealed partial class Percent : INumberFormatter2, INumberParser
    {
        public string FormatInt(long value) => $"{value}%";
        public string FormatUInt(ulong value) => $"{value}%";
        public string FormatDouble(double value) => $"{Math.Round(value)}%";
        public long? ParseInt(string text) => (long?)ParseDouble(text);
        public ulong? ParseUInt(string text) => ParseDouble(text) is >= 0 and { } value ? (ulong)value : null;
        public double? ParseDouble(string text) => double.TryParse(text.Replace("%", "", StringComparison.Ordinal), out var value) ? Math.Round(value) : null;
    }

    /// <summary>A colour, and a picker for another.</summary>
    private sealed partial class ColourButton : UiButton
    {
        private readonly Border _swatch = new() { Width = 32, Height = 16, CornerRadius = new CornerRadius(2), BorderThickness = new Thickness(1), BorderBrush = Controls.ThemeBrush("ControlStrongStrokeColorDefaultBrush") };
        private readonly ColorPicker _picker = new() { IsMoreButtonVisible = false, IsAlphaEnabled = false, IsColorChannelTextInputVisible = false, AllowFocusOnInteraction = true };
        private bool _isShowing;

        public ColourButton(string name)
        {
            Content = _swatch;
            AutomationProperties.SetName(this, name);
            // Its box for a number is typed in, though nothing else of the sidebar takes the keyboard.
            Flyout = new Flyout { Content = _picker, AllowFocusOnInteraction = true };
            _picker.ColorChanged += (_, e) =>
            {
                if (!_isShowing)
                {
                    Chosen?.Invoke(new Rgb(e.NewColor.R, e.NewColor.G, e.NewColor.B));
                }
            };
        }

        public event Action<Rgb>? Chosen;

        public void Show(Rgb colour)
        {
            _isShowing = true;
            _swatch.Background = Controls.Brush(colour);
            _picker.Color = Windows.UI.Color.FromArgb(255, colour.R, colour.G, colour.B);
            _isShowing = false;
        }
    }
}
