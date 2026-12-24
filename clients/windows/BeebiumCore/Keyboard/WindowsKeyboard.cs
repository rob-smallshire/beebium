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
using System.Runtime.Versioning;

namespace Beebium.Client.Keyboard;

/// <summary>The foreground thread's keyboard layout and lock states, from user32.</summary>
[SupportedOSPlatform("windows")]
public sealed partial class WindowsKeyboard : IHostKeyboard
{
    private const int VkShift = 0x10, VkControl = 0x11, VkMenu = 0x12, VkCapital = 0x14;
    private const byte IsDown = 0x80, IsToggled = 0x01;
    // Leaves the layout's dead-key state alone, so asking never eats an accent.
    private const uint KeepDeadKeyState = 0x4;

    public bool IsCapsLockOn => (GetKeyState(VkCapital) & IsToggled) != 0;

    public unsafe string CharacterFor(HostKeyEvent key, bool shift, bool altGr)
    {
        // A scratch state with Ctrl up: the layout folds Ctrl+M into a
        // carriage return, and the BBC applies CTRL itself (R9).
        var state = stackalloc byte[256];
        new Span<byte>(state, 256).Clear();
        if (shift)
        {
            state[VkShift] = IsDown;
        }
        if (altGr)
        {
            state[VkControl] = state[VkMenu] = IsDown;
        }
        if (IsCapsLockOn)
        {
            state[VkCapital] = IsToggled;
        }
        const int Capacity = 8;
        var buffer = stackalloc char[Capacity];
        var length = ToUnicodeEx(key.VirtualKey, key.ScanCode, state, buffer, Capacity, KeepDeadKeyState, GetKeyboardLayout(0));
        var text = length > 0 ? new string(buffer, 0, Math.Min(length, Capacity)) : "";
        // Return and Tab are known by theirs. With AltGr, which is Ctrl and
        // Alt to the layout, one is only the Ctrl folded in.
        return altGr && text.Any(char.IsControl) ? "" : text;
    }

    [LibraryImport("user32.dll")]
    private static partial short GetKeyState(int virtualKey);

    [LibraryImport("user32.dll")]
    private static partial nint GetKeyboardLayout(uint threadId);

    [LibraryImport("user32.dll")]
    private static unsafe partial int ToUnicodeEx(uint virtualKey, uint scanCode, byte* state, char* buffer, int capacity, uint flags, nint layout);
}
