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

using System.Runtime.InteropServices;
using Microsoft.UI.Input;
using Microsoft.UI.Xaml;

namespace Beebium;

internal static partial class Native
{
    /// <summary>Device pixels to a view pixel on the window's monitor, before it has been laid out.</summary>
    public static double ScaleOf(Window window) => GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(window)) / 96.0;

    /// <summary>The system's sound for what cannot be done.</summary>
    public static void Beep() => MessageBeep(0);

    /// <summary>
    /// A cursor with nothing in it: the framework has none, and null is the
    /// arrow. By IInputCursorStaticsInterop, whose one method follows
    /// IInspectable's six.
    /// </summary>
    public static unsafe InputCursor BlankCursor()
    {
        ReadOnlySpan<byte> and = [0xFF], xor = [0];
        var handle = CreateCursor(0, 0, 0, 1, 1, and, xor);
        using var factory = WinRT.ActivationFactory.Get("Microsoft.UI.Input.InputCursor", new Guid("ac6f5065-90c4-46ce-beb7-05e138e54117"));
        nint cursor;
        var self = factory.ThisPtr;
        Marshal.ThrowExceptionForHR(((delegate* unmanaged[Stdcall]<nint, nint, nint*, int>)(*(void***)self)[6])(self, handle, &cursor));
        try
        {
            return InputCursor.FromAbi(cursor);
        }
        finally
        {
            Marshal.Release(cursor);
        }
    }

    [LibraryImport("user32.dll")]
    private static partial nint CreateCursor(nint instance, int hotX, int hotY, int width, int height, ReadOnlySpan<byte> and, ReadOnlySpan<byte> xor);

    [LibraryImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool MessageBeep(uint type);

    [LibraryImport("user32.dll")]
    private static partial uint GetDpiForWindow(nint window);
}
