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

// The protocol has messages called Button and Control in this namespace.
global using UiButton = Microsoft.UI.Xaml.Controls.Button;
global using UiControl = Microsoft.UI.Xaml.Controls.Control;

using System.Runtime.InteropServices;
using Beebium.Client.Indicators;
using Microsoft.UI.Input;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.ApplicationModel.DataTransfer;

namespace Beebium;

/// <summary>Small parts the sidebar and the status bar are made of.</summary>
internal static class Controls
{
    public static SolidColorBrush Brush(Rgb colour) => new(Windows.UI.Color.FromArgb(255, colour.R, colour.G, colour.B));

    public static Brush ThemeBrush(string key) => (Brush)Application.Current.Resources[key];

    public static TextBlock Heading(string text) => new()
    {
        Text = text,
        FontWeight = FontWeights.SemiBold,
        TextTrimming = TextTrimming.CharacterEllipsis,
        VerticalAlignment = VerticalAlignment.Center,
    };

    public static TextBlock Caption(string text = "") => new()
    {
        Text = text,
        Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"],
        Foreground = ThemeBrush("TextFillColorSecondaryBrush"),
        TextTrimming = TextTrimming.CharacterEllipsis,
        VerticalAlignment = VerticalAlignment.Center,
    };

    public static FontIcon Icon(string glyph) => new()
    {
        Glyph = glyph,
        FontSize = 16,
        FontFamily = (FontFamily)Application.Current.Resources["SymbolThemeFontFamily"],
    };

    /// <summary>
    /// A button with a hint that also shows while it is disabled, which a
    /// button's own does not: the hint is on what is around it.
    /// </summary>
    public static Border Hinted(UiControl control, string hint)
    {
        var border = new Border { Child = control, Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent) };
        SetHint(border, control, hint);
        return border;
    }

    public static void SetHint(Border border, UiControl control, string hint)
    {
        ToolTipService.SetToolTip(border, hint);
        AutomationProperties.SetHelpText(control, hint);
    }

    /// <summary>An icon that is a button: with no border until it is pointed at.</summary>
    public static UiButton IconButton(string glyph, string name)
    {
        var button = KeyButton(glyph, name);
        button.Style = (Style)Application.Current.Resources["SubtleButtonStyle"];
        return button;
    }

    /// <summary>How far a borderless icon goes out to the left for its picture to stand under a heading's text.</summary>
    public static readonly Thickness IconAtEdge = new(-8, 0, 0, 0);

    /// <summary>An icon on a button drawn as one, for the keys of a deck or a drive.</summary>
    public static UiButton KeyButton(string glyph, string name)
    {
        var button = new UiButton { Content = Icon(glyph), Padding = new Thickness(8, 6, 8, 6) };
        AutomationProperties.SetName(button, name);
        return button;
    }

    /// <summary>The line between two parts of a sidebar mode.</summary>
    public static Border Divider() => new() { Height = 1, Background = ThemeBrush("DividerStrokeColorDefaultBrush"), Margin = new Thickness(0, 4, 0, 4) };

    /// <summary>A button with a menu that is filled as it opens, so that it is as things are.</summary>
    public static UiButton MenuButton(string name, Action<MenuFlyout> fill) => MenuButton(name, menu =>
    {
        fill(menu);
        return Task.CompletedTask;
    });

    public static UiButton MenuButton(string name, Func<MenuFlyout, Task> fill)
    {
        var button = IconButton("\uE712", name);
        button.VerticalAlignment = VerticalAlignment.Center;
        var isFilling = false;
        button.Click += async (_, _) =>
        {
            if (!isFilling)
            {
                isFilling = true;
                var menu = new MenuFlyout { Placement = Microsoft.UI.Xaml.Controls.Primitives.FlyoutPlacementMode.BottomEdgeAlignedRight };
                await fill(menu);
                isFilling = false;
                menu.ShowAt(button);
            }
        };
        return button;
    }

    public static UIElement StateIcon(Indicator.Types.State state)
    {
        var (glyph, brush, name) = state switch
        {
            Indicator.Types.State.Ok => ("\uE73E", "SystemFillColorSuccessBrush", "OK"),
            Indicator.Types.State.Warn => ("\uE7BA", "SystemFillColorCautionBrush", "Warning"),
            Indicator.Types.State.Error => ("\uEA39", "SystemFillColorCriticalBrush", "Error"),
            _ => ("\uE9CE", "TextFillColorSecondaryBrush", "Unknown"),
        };
        var icon = Icon(glyph);
        (icon.FontSize, icon.Foreground, icon.VerticalAlignment) = (12, ThemeBrush(brush), VerticalAlignment.Center);
        AutomationProperties.SetName(icon, name);
        return icon;
    }

    public static MenuFlyoutItem Greyed(string text) => new() { Text = text, IsEnabled = false };

    /// <summary>Parts side by side, those marked sharing the width there is.</summary>
    public static Grid Columns(double spacing, params (UIElement Part, bool Grows)[] parts)
    {
        var grid = new Grid { ColumnSpacing = spacing };
        foreach (var (part, grows) in parts)
        {
            Grid.SetColumn((FrameworkElement)part, grid.ColumnDefinitions.Count);
            grid.ColumnDefinitions.Add(new() { Width = grows ? new GridLength(1, GridUnitType.Star) : GridLength.Auto });
            grid.Children.Add(part);
        }
        return grid;
    }

    /// <summary>A caption that says as much as it has to.</summary>
    public static TextBlock Note(string text = "")
    {
        var note = Caption(text);
        note.TextWrapping = TextWrapping.Wrap;
        note.ShowIf(text.Length > 0);
        return note;
    }

    /// <summary>A note of what may matter, though nothing is wrong yet.</summary>
    public static TextBlock Caution(string text = "")
    {
        var note = Note(text);
        note.Foreground = ThemeBrush("SystemFillColorCautionBrush");
        return note;
    }

    public static void Say(this TextBlock note, string text)
    {
        note.Text = text;
        note.ShowIf(text.Length > 0);
    }

    public static void ShowIf(this UIElement element, bool isShown) =>
        element.Visibility = isShown ? Visibility.Visible : Visibility.Collapsed;

    public static void Copy(string text)
    {
        var data = new DataPackage();
        data.SetText(text);
        try
        {
            Clipboard.SetContent(data);
        }
        catch (COMException e)
        {
            App.Current.Log($"the clipboard refused a text: {e.Message}");
        }
    }
}

/// <summary>
/// An LED as every client draws it: a ring that thickens with brightness,
/// from a hairline to a disc, with its label.
/// </summary>
internal sealed partial class LedView : StackPanel
{
    private const double Diameter = 11;
    private readonly Microsoft.UI.Xaml.Shapes.Ellipse _ring;

    /// <param name="tap">Presses a BBC key by its name.</param>
    public LedView(Led led, Action<string> tap)
    {
        if (led.Key.Length > 0)
        {
            // The space between its parts is its own too.
            Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent);
            ToolTipService.SetToolTip(this, $"Click to press {led.Key} on the machine.");
            PointerPressed += (_, e) =>
            {
                // Else the click would take the focus from the machine's picture.
                e.Handled = true;
                tap(led.Key);
            };
        }
        Orientation = Orientation.Horizontal;
        Spacing = 4;
        _ring = new Microsoft.UI.Xaml.Shapes.Ellipse { Width = Diameter, Height = Diameter, Stroke = Controls.Brush(led.Colour) };
        var outline = new Microsoft.UI.Xaml.Shapes.Ellipse
        {
            Width = Diameter + 1,
            Height = Diameter + 1,
            Stroke = Controls.Brush(LedColour.Outline(led.Colour)),
            StrokeThickness = 1,
        };
        Children.Add(new Grid { Children = { _ring, outline }, VerticalAlignment = VerticalAlignment.Center });
        Children.Add(Controls.Caption(led.Label));
        AutomationProperties.SetName(this, led.Label);
        Show(0);
    }

    public void Show(byte brightness)
    {
        _ring.StrokeThickness = Diameter / 2 * brightness / byte.MaxValue;
        AutomationProperties.SetItemStatus(this, brightness == 0 ? "off" : "on");
    }
}

/// <summary>
/// The tape as a plain bar with a marker over it for the head (client
/// specification 9.0): coloured only where the tape carries signal. A drag
/// moves the marker and seeks when it is let go.
/// </summary>
internal sealed partial class TapeTimeline : Canvas
{
    private const double MarkerSize = 5, BarTop = 9, BarHeight = 5;
    private readonly Microsoft.UI.Xaml.Shapes.Polygon _marker = new()
    {
        Points = { new(-MarkerSize, 0), new(MarkerSize, 0), new(0, BarTop - 1) },
        Fill = Controls.ThemeBrush("TextFillColorPrimaryBrush"),
    };
    private byte[] _levels = [];
    private double _duration, _position;

    public TapeTimeline()
    {
        Height = BarTop + BarHeight + 3;
        Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent);
        ProtectedCursor = InputSystemCursor.Create(InputSystemCursorShape.SizeWestEast);
        AutomationProperties.SetName(this, "Position on the tape");
        SizeChanged += (_, _) => DrawBar();
        PointerPressed += (_, e) =>
        {
            IsHeld = CapturePointer(e.Pointer);
            Drag(e.GetCurrentPoint(this).Position.X);
            e.Handled = true;
        };
        PointerMoved += (_, e) => Drag(e.GetCurrentPoint(this).Position.X);
        PointerReleased += (_, e) =>
        {
            if (IsHeld)
            {
                IsHeld = false;
                ReleasePointerCapture(e.Pointer);
                Released?.Invoke(_position);
            }
        };
        PointerCaptureLost += (_, _) => IsHeld = false;
    }

    public event Action<double>? Dragged, Released;

    /// <summary>The user has the marker: it is not to be moved from under them.</summary>
    public bool IsHeld { get; private set; }

    public void Show(double position, double duration, ReadOnlySpan<byte> levels)
    {
        if (duration != _duration || !levels.SequenceEqual(_levels))
        {
            (_duration, _levels) = (duration, levels.ToArray());
            DrawBar();
        }
        if (!IsHeld)
        {
            _position = position;
            PlaceMarker();
        }
    }

    private double Span => Math.Max(1, ActualWidth - (2 * MarkerSize));

    private void Drag(double x)
    {
        if (IsHeld)
        {
            _position = Math.Clamp((x - MarkerSize) / Span, 0, 1) * _duration;
            PlaceMarker();
            Dragged?.Invoke(_position);
        }
    }

    private void PlaceMarker() =>
        SetLeft(_marker, MarkerSize + (_duration > 0 ? Math.Clamp(_position / _duration, 0, 1) * Span : 0));

    private void DrawBar()
    {
        Children.Clear();
        AddBar(0, Span, Controls.ThemeBrush("ControlStrongFillColorDefaultBrush"));
        foreach (var (start, length) in Client.Storage.DeckPanel.SignalRuns(_levels, _duration, (int)Span))
        {
            AddBar(start, length, Controls.ThemeBrush("AccentFillColorDefaultBrush"));
        }
        Children.Add(_marker);
        PlaceMarker();
    }

    private void AddBar(double start, double length, Brush fill)
    {
        var bar = new Microsoft.UI.Xaml.Shapes.Rectangle { Width = length, Height = BarHeight, Fill = fill };
        SetLeft(bar, MarkerSize + start);
        SetTop(bar, BarTop);
        Children.Add(bar);
    }
}
