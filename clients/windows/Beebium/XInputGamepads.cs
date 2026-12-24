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
using Beebium.Client.Controllers;

namespace Beebium;

/// <summary>The gamepads Windows numbers 1 to 4, as XInput has them.</summary>
internal sealed partial class XInputGamepads : IGamepads
{
    // Asking after one that is not there takes Windows a while.
    private static readonly TimeSpan LookAgain = TimeSpan.FromSeconds(2);
    private readonly DateTime[] _absentUntil = new DateTime[SessionControllers.Gamepads];

    public GamepadReading? Read(int number)
    {
        if (DateTime.UtcNow < _absentUntil[number])
        {
            return null;
        }
        if (XInputGetState((uint)number, out var state) != 0)
        {
            _absentUntil[number] = DateTime.UtcNow + LookAgain;
            return null;
        }
        return new(Of(state.LeftX), Of(state.LeftY), Of(state.RightX), Of(state.RightY), ButtonsOf(state.Buttons));
    }

    private static double Of(short stick) => Math.Max(-1, stick / 32767.0);

    // XINPUT_GAMEPAD's bits, in its order.
    private static GamepadButtons ButtonsOf(ushort bits)
    {
        ReadOnlySpan<GamepadButtons> each =
        [
            GamepadButtons.Up, GamepadButtons.Down, GamepadButtons.Left, GamepadButtons.Right, GamepadButtons.Menu, GamepadButtons.View,
            GamepadButtons.LeftStick, GamepadButtons.RightStick, GamepadButtons.LeftShoulder, GamepadButtons.RightShoulder, 0, 0,
            GamepadButtons.A, GamepadButtons.B, GamepadButtons.X, GamepadButtons.Y,
        ];
        var buttons = GamepadButtons.None;
        for (var bit = 0; bit < each.Length; bit++)
        {
            buttons |= (bits >> bit & 1) != 0 ? each[bit] : 0;
        }
        return buttons;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct State
    {
        public uint Packet;
        public ushort Buttons;
        public byte LeftTrigger, RightTrigger;
        public short LeftX, LeftY, RightX, RightY;
    }

    [LibraryImport("xinput1_4.dll")]
    private static partial uint XInputGetState(uint number, out State state);
}
