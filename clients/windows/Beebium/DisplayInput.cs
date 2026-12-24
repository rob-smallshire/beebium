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
using Beebium.Client.Pointing;
using Beebium.Client.Selection;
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
/// selecting text (client specification 6.5) or moving the machine's own
/// pointer (15).
/// </summary>
internal sealed class DisplayInput
{
    private readonly DisplaySurface _surface;
    private readonly DisplayRenderer _renderer;
    private readonly ScreenSelection _selection;
    private readonly SessionPointers _pointers;
    private readonly KeyboardInput _keyboard;
    private readonly Lazy<InputCursor> _blank = new(Native.BlankCursor), _text = new(() => InputSystemCursor.Create(InputSystemCursorShape.IBeam));
    private bool _isDragging, _isTextMode;

    public DisplayInput(DisplaySurface surface, DisplayRenderer renderer, ScreenSelection selection, SessionPointers pointers, KeyboardInput keyboard)
    {
        (_surface, _renderer, _selection, _pointers, _keyboard) = (surface, renderer, selection, pointers, keyboard);
        surface.PointerPressed += OnPressed;
        surface.PointerMoved += OnMoved;
        surface.PointerReleased += (_, e) =>
        {
            Point(e, isWindows: _isTextMode);
            _isDragging = false;
            surface.ReleasePointerCapture(e.Pointer);
        };
        surface.PointerExited += (_, _) => Leave();
        surface.PointerCaptureLost += (_, _) =>
        {
            _isDragging = false;
            Leave();
        };
        // The modifiers are the selection's to the end of it.
        selection.Changed += () => keyboard.AreModifiersWithheld = selection.IsSelecting;
        pointers.CursorChanged += ShowCursor;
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
            _pointers.Point(null, HostButtons.None, isWindows: true);
            ShowCursor();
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
        var held = CommandMenus.HeldNow();
        var isWindows = _isTextMode || _selection.IsSelecting;
        if (e.GetCurrentPoint(_surface).Properties.IsLeftButtonPressed && SelectionKeys.Starts(held, _isTextMode))
        {
            isWindows = true;
            _keyboard.YieldToWindow();
            var (x, y) = Pixel(e);
            _isDragging = _selection.Begin(x, y, SelectionKeys.For(held, _isTextMode));
        }
        else if (!_isTextMode)
        {
            // A click gives the machine back, and is not the machine's.
            _selection.Cancel();
        }
        Point(e, isWindows);
        // A drag goes on to its end, wherever that is.
        _surface.CapturePointer(e.Pointer);
    }

    private void OnMoved(object sender, PointerRoutedEventArgs e)
    {
        if (_isDragging)
        {
            Interpret();
            var (x, y) = Pixel(e);
            _selection.MoveTo(x, y);
        }
        Point(e, _isDragging || _isTextMode);
    }

    private void Leave() => _pointers.Point(null, HostButtons.None, _isTextMode);

    private void Point(PointerRoutedEventArgs e, bool isWindows)
    {
        var properties = e.GetCurrentPoint(_surface).Properties;
        var (x, y) = Pixel(e);
        _pointers.Point(_selection.FrameAt(x, y),
            (properties.IsLeftButtonPressed ? HostButtons.Left : 0) | (properties.IsMiddleButtonPressed ? HostButtons.Middle : 0) | (properties.IsRightButtonPressed ? HostButtons.Right : 0),
            isWindows);
    }

    private void ShowCursor() => _surface.Cursor = _pointers.HidesCursor ? _blank.Value : _isTextMode ? _text.Value : null;

    private (double X, double Y) Pixel(PointerRoutedEventArgs e)
    {
        var at = e.GetCurrentPoint(_renderer.Panel).Position;
        return (at.X * _renderer.Panel.CompositionScaleX, at.Y * _renderer.Panel.CompositionScaleY);
    }
}
