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

using Beebium.Client.Keyboard;
using Beebium.Client.Selection;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Beebium;

/// <summary>What the picture is drawn on. Only an element itself may say what the cursor over it is.</summary>
internal sealed partial class DisplaySurface : Grid
{
    /// <summary>Null is the arrow.</summary>
    public InputCursor? Cursor { set => ProtectedCursor = value; }
}

/// <summary>
/// The mouse over the display, and the keys that qualify what it does:
/// selecting text (client specification 6.5).
/// </summary>
internal sealed class DisplayInput
{
    private readonly DisplaySurface _surface;
    private readonly CanvasSwapChainPanel _panel;
    private readonly ScreenSelection _selection;
    private readonly KeyboardInput _keyboard;
    private bool _isDragging, _isTextMode;

    public DisplayInput(DisplaySurface surface, CanvasSwapChainPanel panel, ScreenSelection selection, KeyboardInput keyboard)
    {
        (_surface, _panel, _selection, _keyboard) = (surface, panel, selection, keyboard);
        surface.PointerPressed += OnPressed;
        surface.PointerMoved += OnMoved;
        surface.PointerReleased += (_, e) =>
        {
            _isDragging = false;
            surface.ReleasePointerCapture(e.Pointer);
        };
        surface.PointerCaptureLost += (_, _) => _isDragging = false;
        // The modifiers are the selection's to the end of it.
        selection.Changed += () => keyboard.AreModifiersWithheld = selection.IsSelecting;
    }

    public event Action? TextModeChanged;

    /// <summary>Select Screen Text: a plain drag selects, and no key is the machine's.</summary>
    public bool IsTextMode
    {
        get => _isTextMode;
        set
        {
            if (_isTextMode == value)
            {
                return;
            }
            _keyboard.YieldToWindow();
            _keyboard.IsWithheld = _isTextMode = value;
            _surface.Cursor = value ? InputSystemCursor.Create(InputSystemCursorShape.IBeam) : null;
            if (!value)
            {
                _keyboard.SyncCapsLock();
            }
            TextModeChanged?.Invoke();
        }
    }

    /// <summary>A key went down, with the display focused. True if it was for the selection alone.</summary>
    public bool KeyDown(VirtualKey key)
    {
        if (key == VirtualKey.Escape && (_isTextMode || _selection.IsSelecting))
        {
            _isDragging = IsTextMode = false;
            _selection.Cancel();
            return true;
        }
        Interpret();
        return false;
    }

    public void KeyUp() => Interpret();

    private void Interpret() => _selection.Interpret(SelectionKeys.For(CommandMenus.HeldNow(), _isTextMode));

    private void OnPressed(object sender, PointerRoutedEventArgs e)
    {
        var (held, point) = (CommandMenus.HeldNow(), e.GetCurrentPoint(_panel));
        if (point.Properties.IsLeftButtonPressed && SelectionKeys.Starts(held, _isTextMode))
        {
            _keyboard.YieldToWindow();
            var (x, y) = Pixel(point);
            _isDragging = _selection.Begin(x, y, SelectionKeys.For(held, _isTextMode)) && _surface.CapturePointer(e.Pointer);
        }
        else if (!_isTextMode)
        {
            // A click gives the machine back.
            _selection.Cancel();
        }
    }

    private void OnMoved(object sender, PointerRoutedEventArgs e)
    {
        if (_isDragging)
        {
            Interpret();
            var (x, y) = Pixel(e.GetCurrentPoint(_panel));
            _selection.MoveTo(x, y);
        }
    }

    private (double X, double Y) Pixel(PointerPoint point) => (point.Position.X * _panel.CompositionScaleX, point.Position.Y * _panel.CompositionScaleY);
}
