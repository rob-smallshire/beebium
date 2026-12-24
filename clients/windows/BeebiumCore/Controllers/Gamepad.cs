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

namespace Beebium.Client.Controllers;

/// <summary>A gamepad's buttons, in the order a machine's controller takes them.</summary>
[Flags]
public enum GamepadButtons
{
    None = 0,
    A = 1 << 0,
    B = 1 << 1,
    X = 1 << 2,
    Y = 1 << 3,
    LeftShoulder = 1 << 4,
    RightShoulder = 1 << 5,
    View = 1 << 6,
    Menu = 1 << 7,
    LeftStick = 1 << 8,
    RightStick = 1 << 9,
    Up = 1 << 10,
    Down = 1 << 11,
    Left = 1 << 12,
    Right = 1 << 13,
}

/// <summary>What a gamepad's sticks and buttons are at. The sticks are -1 to 1, positive to the right and up.</summary>
public readonly record struct GamepadReading(double LeftX, double LeftY, double RightX, double RightY, GamepadButtons Buttons);

/// <summary>The host's gamepads.</summary>
public interface IGamepads
{
    /// <summary>What a gamepad is at, by its number from 0; null if there is none of that number.</summary>
    GamepadReading? Read(int number);
}

/// <summary>A gamepad's sticks and buttons as the controls a machine's controller publishes (client specification 14).</summary>
public static class GamepadMapping
{
    private const double DeadZone = 0.2;
    private const int Centre = 32768;
    // The directions of the pad are the last of the buttons.
    private const int ButtonsBeforePad = 10;

    /// <summary>
    /// The values of a group of controls, whatever they are: its axes are
    /// the left stick across and up, then the right's, and its buttons the
    /// gamepad's in their order. The pad moves the first two axes unless its
    /// directions are needed as buttons.
    /// </summary>
    public static IReadOnlyList<ControlValue> Values(IEnumerable<ControlInfo> group, GamepadReading reading)
    {
        var controls = group.ToList();
        var (x, y) = (reading.LeftX, reading.LeftY);
        if (controls.Count(c => c.Kind == ControlType.Button) <= ButtonsBeforePad)
        {
            double Pad(GamepadButtons more, GamepadButtons less, double stick) =>
                reading.Buttons.HasFlag(more) ? 1 : reading.Buttons.HasFlag(less) ? -1 : stick;
            (x, y) = (Pad(GamepadButtons.Right, GamepadButtons.Left, x), Pad(GamepadButtons.Up, GamepadButtons.Down, y));
        }
        double[] sticks = [x, y, reading.RightX, reading.RightY];
        var (axis, button) = (0, 0);
        return controls.Select(control => control.Kind == ControlType.Axis
            ? new ControlValue { Id = control.Id, Axis = Level(axis < sticks.Length ? sticks[axis] : 0, isAcross: axis++ % 2 == 0) }
            : new ControlValue { Id = control.Id, Pressed = ((int)reading.Buttons & (1 << button++)) != 0 }).ToList();
    }

    // On the BBC's joysticks the low end is right, and down.
    private static uint Level(double stick, bool isAcross)
    {
        var beyond = Math.Clamp((Math.Abs(stick) - DeadZone) / (1 - DeadZone), 0, 1) * Math.Sign(stick) * (isAcross ? -1 : 1);
        return (uint)Math.Clamp(Math.Round(Centre + (beyond * Centre)), 0, 65535);
    }
}
