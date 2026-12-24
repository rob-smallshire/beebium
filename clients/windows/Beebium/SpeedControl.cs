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

using Beebium.Client.Machines;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Shapes;

namespace Beebium;

/// <summary>
/// The speed asked for, on a slider with real time in the middle, and over it
/// a marker for the speed achieved, on the same scale. Each mark's label sets
/// exactly its speed.
/// </summary>
internal sealed partial class SpeedControl : StackPanel
{
    private const double MarkerSize = 6, MarkerHeight = 8;
    // The server's samples are this far apart, so the marker never stops between them.
    private static readonly Duration Glide = new(TimeSpan.FromMilliseconds(500));
    private static readonly double ThumbWidth = Application.Current.Resources.TryGetValue("SliderHorizontalThumbWidth", out var width) && width is double known ? known : 18;

    private readonly Slider _slider = new()
    {
        StepFrequency = 0.01,
        SmallChange = 0.25,
        TickPlacement = Microsoft.UI.Xaml.Controls.Primitives.TickPlacement.Outside,
        ThumbToolTipValueConverter = new SpeedName(),
    };
    private readonly Canvas _markerLane = new() { Height = MarkerHeight }, _labels = new() { Height = 22 };
    private readonly TranslateTransform _markerPlace = new();
    private readonly Polygon _marker = new()
    {
        Points = { new(-MarkerSize, 0), new(MarkerSize, 0), new(0, MarkerHeight) },
        Fill = Controls.ThemeBrush("AccentFillColorDefaultBrush"),
        Visibility = Visibility.Collapsed,
    };
    private SpeedScale _scale;
    private double? _achieved;
    private bool _isShowing, _isHeld;

    public SpeedControl()
    {
        AutomationProperties.SetName(_slider, "Emulation speed");
        // No part of a scale with a middle is the filled part: the whole track shows through.
        foreach (var state in new[] { "", "PointerOver", "Pressed" })
        {
            _slider.Resources[$"SliderTrackValueFill{state}"] = new SolidColorBrush(Microsoft.UI.Colors.Transparent);
        }
        _marker.RenderTransform = _markerPlace;
        _markerLane.Children.Add(_marker);
        Children.Add(_markerLane);
        Children.Add(_slider);
        Children.Add(_labels);
        _slider.ValueChanged += (_, _) =>
        {
            if (!_isShowing && !_isHeld)
            {
                Choose();
            }
        };
        // The slider has dealt with these itself.
        _slider.AddHandler(PointerPressedEvent, new PointerEventHandler((_, _) => _isHeld = true), handledEventsToo: true);
        _slider.AddHandler(PointerCaptureLostEvent, new PointerEventHandler((_, _) =>
        {
            if (_isHeld)
            {
                _isHeld = false;
                Choose();
            }
        }), handledEventsToo: true);
        SizeChanged += (_, _) =>
        {
            PlaceLabels();
            PlaceMarker(isGliding: false);
        };
    }

    /// <summary>The user's choice, once a drag is over.</summary>
    public event Action<double>? Chosen;

    public void Show(SpeedScale scale, double asked, bool isUnlimited, double? achieved)
    {
        // Under the user's hand it is theirs: the server's last word may be the one before.
        if (!_isHeld)
        {
            _isShowing = true;
            if (scale != _scale)
            {
                _scale = scale;
                (_slider.Minimum, _slider.Maximum) = (-scale.Reach, scale.Reach);
                _slider.TickFrequency = _slider.LargeChange = scale.DoublingsPerMark;
                PlaceLabels();
            }
            _slider.Value = Math.Clamp(Math.Log2(asked), -scale.Reach, scale.Reach);
            _isShowing = false;
        }
        // Still to be used: a speed chosen ends Unlimited.
        _slider.Opacity = isUnlimited ? 0.5 : 1;
        var isFirst = _achieved is null;
        _achieved = achieved;
        PlaceMarker(isGliding: !isFirst);
    }

    private void Choose() => Chosen?.Invoke(Math.Pow(2, _slider.Value));

    // The slider's thumb stops with its edge at the slider's.
    private double PlaceOf(double doublings) =>
        (ThumbWidth / 2) + ((Math.Clamp(doublings, -_scale.Reach, _scale.Reach) + _scale.Reach) / (2 * _scale.Reach) * (ActualWidth - ThumbWidth));

    private void PlaceLabels()
    {
        _labels.Children.Clear();
        if (_scale.Reach == 0 || ActualWidth <= ThumbWidth)
        {
            return;
        }
        var width = (ActualWidth - ThumbWidth) / (2 * _scale.MarksEachSide);
        foreach (var mark in _scale.Marks)
        {
            var multiplier = Math.Pow(2, mark);
            var label = new UiButton
            {
                Content = SessionSpeed.Name(multiplier),
                FontSize = 11,
                Width = width,
                MinWidth = 0,
                MinHeight = 0,
                Padding = new Thickness(0, 2, 0, 3),
                Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
                BorderThickness = new Thickness(0),
                Foreground = Controls.ThemeBrush("TextFillColorSecondaryBrush"),
            };
            label.Click += (_, _) => Chosen?.Invoke(multiplier);
            Canvas.SetLeft(label, PlaceOf(mark) - (width / 2));
            _labels.Children.Add(label);
        }
    }

    private void PlaceMarker(bool isGliding)
    {
        _marker.ShowIf(_achieved is > 0 && _scale.Reach > 0 && ActualWidth > ThumbWidth);
        if (_marker.Visibility == Visibility.Collapsed)
        {
            return;
        }
        var said = $"Achieved: {SessionSpeed.Name(_achieved!.Value)}";
        ToolTipService.SetToolTip(_marker, said);
        AutomationProperties.SetItemStatus(_slider, said);
        var animation = new DoubleAnimation { To = PlaceOf(Math.Log2(_achieved.Value)), Duration = isGliding ? Glide : new(TimeSpan.Zero) };
        Storyboard.SetTarget(animation, _markerPlace);
        Storyboard.SetTargetProperty(animation, "X");
        var story = new Storyboard();
        story.Children.Add(animation);
        story.Begin();
    }

    private sealed partial class SpeedName : Microsoft.UI.Xaml.Data.IValueConverter
    {
        public object Convert(object value, Type targetType, object parameter, string language) => SessionSpeed.Name(Math.Pow(2, (double)value));

        public object ConvertBack(object value, Type targetType, object parameter, string language) => throw new NotSupportedException();
    }
}
