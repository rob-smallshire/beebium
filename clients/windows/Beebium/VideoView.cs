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

namespace Beebium;

/// <summary>How this window shows the picture, and how new ones will (client specification 6.3, 6.6).</summary>
internal sealed partial class VideoView : StackPanel
{
    private readonly RadioButton _authentic = new() { Content = "Authentic", GroupName = "Pixels" }, _crisp = new() { Content = "Crisp", GroupName = "Pixels" };
    private readonly Slider _margin = new() { Header = "Edge margin", Maximum = VideoSettings.MaxEdgeMarginPercent, StepFrequency = 1 };
    private readonly ColourButton _marginColour = new("Edge margin colour"), _boxing = new("Boxing colour");
    private readonly UiButton _reset = new() { Content = "Restore Defaults" }, _keep = new() { Content = "Use for New Windows" };
    private bool _isShowing;

    public VideoView(VideoSettings settings)
    {
        Settings = settings;
        Spacing = 10;
        Padding = new Thickness(12);
        ToolTipService.SetToolTip(_authentic, "The slightly narrow pixels of a television.");
        ToolTipService.SetToolTip(_crisp, "Square pixels.");
        ToolTipService.SetToolTip(_keep, "Windows already open stay as they are.");
        foreach (var part in new UIElement[]
        {
            Controls.Heading("Pixels"), _authentic, _crisp, _margin,
            Controls.Columns(8, (new TextBlock { Text = "Edge margin colour", VerticalAlignment = VerticalAlignment.Center }, true), (_marginColour, false)),
            Controls.Columns(8, (new TextBlock { Text = "Boxing colour", VerticalAlignment = VerticalAlignment.Center }, true), (_boxing, false)),
            Controls.Columns(8, (_reset, false), (_keep, false)),
        })
        {
            Children.Add(part);
        }
        _authentic.Click += (_, _) => Set(Settings with { Pixels = PixelShape.Authentic });
        _crisp.Click += (_, _) => Set(Settings with { Pixels = PixelShape.Crisp });
        _margin.ValueChanged += (_, e) => Set(Settings with { EdgeMarginPercent = (int)e.NewValue });
        _marginColour.Chosen += colour => Set(Settings.WithEdgeMargin(colour));
        _boxing.Chosen += colour => Set(Settings.WithBoxing(colour));
        _reset.Click += (_, _) => Set(VideoSettings.Default);
        _keep.Click += (_, _) =>
        {
            App.Current.Settings.Update(s => s with { Video = Settings });
            Update();
        };
        Update();
    }

    public event Action? Changed;

    public VideoSettings Settings { get; private set; }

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
        _margin.Value = Settings.EdgeMarginPercent;
        _marginColour.Show(Settings.EdgeMargin());
        _boxing.Show(Settings.Boxing());
        _reset.IsEnabled = Settings != VideoSettings.Default;
        _keep.IsEnabled = Settings != App.Current.Settings.Current.Video;
        _isShowing = false;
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
