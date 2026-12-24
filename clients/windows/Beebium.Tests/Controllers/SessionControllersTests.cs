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

using Beebium.Client.Connection;
using Beebium.Client.Controllers;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Controllers;

/// <summary>The machine's controllers, worked by gamepads: client specification 14.</summary>
public sealed class SessionControllersTests
{
    private sealed class FakeGamepads : IGamepads
    {
        public readonly GamepadReading?[] At = new GamepadReading?[4];
        public GamepadReading? Read(int number) => At[number];
    }

    private static ControlInfo Axis(string id, string group) => new() { Id = id, Group = group, Kind = ControlType.Axis };
    private static ControlInfo Button(string id, string group) => new() { Id = id, Group = group, Kind = ControlType.Button };

    private static readonly ControllerDescription Joystick = new()
    {
        ControllerId = "joystick-1", DisplayName = "Joystick",
        Controls = { Axis("stick1.x", "Stick 1"), Axis("stick1.y", "Stick 1"), Button("fire1", "Stick 1"), Axis("stick2.x", "Stick 2"), Axis("stick2.y", "Stick 2"), Button("fire2", "Stick 2") },
    };

    private static string Line(IEnumerable<ControlValue> values) =>
        string.Join(' ', values.Select(v => $"{v.Id}={(v.ValueCase == ControlValue.ValueOneofCase.Axis ? v.Axis.ToString() : v.Pressed.ToString())}"));

    private static string Values(GamepadReading reading) => Line(GamepadMapping.Values(Joystick.Controls.Take(3), reading));

    private static void With(Func<FakeBeebiumServer, SessionControllers, FakeGamepads, Task> body) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Controllers.Controllers.Add(Joystick);
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var gamepads = new FakeGamepads();
        var controllers = new SessionControllers(session, gamepads, _ => { });
        await session.Connect(server.Endpoint);
        await Until(() => controllers.Groups.Count == 2, "the controllers");
        await body(server, controllers, gamepads);
        session.Disconnect();
    });

    private static List<string> Sent(FakeBeebiumServer server) => server.Asked.OfType<SetControlsRequest>().Select(r => Line(r.Values)).ToList();

    [Fact]
    public void Right_and_down_are_the_low_ends_and_a_stick_at_rest_is_the_centre()
    {
        Assert.Equal("stick1.x=0 stick1.y=0 fire1=True", Values(new(1, -1, 0, 0, GamepadButtons.A)));
        Assert.Equal("stick1.x=65535 stick1.y=65535 fire1=False", Values(new(-1, 1, 0, 0, GamepadButtons.B)));
        Assert.Equal("stick1.x=32768 stick1.y=32768 fire1=False", Values(new(0.15, -0.15, 1, 1, 0)));
        Assert.Equal("stick1.x=16384 stick1.y=32768 fire1=False", Values(new(0.6, 0, 0, 0, 0)));
    }

    [Fact]
    public void The_pad_is_a_stick_until_its_directions_are_wanted_as_buttons()
    {
        Assert.Equal("stick1.x=0 stick1.y=65535 fire1=False", Values(new(0, 0, 0, 0, GamepadButtons.Right | GamepadButtons.Up)));
        var handset = new[] { Axis("x", "") }.Concat(Enumerable.Range(0, 12).Select(i => Button($"key{i}", "")));
        Assert.Equal("x=32768 key10=True", Line(GamepadMapping.Values(handset, new(0, 0, 0, 0, GamepadButtons.Up)).Where(v => v.Axis > 0 || v.Pressed)));
    }

    [Fact]
    public void Each_group_has_a_gamepad_and_only_what_changes_is_sent() => With(async (server, controllers, gamepads) =>
    {
        controllers.Update(isActive: true);
        Assert.Empty(Sent(server));
        gamepads.At[1] = default(GamepadReading);
        controllers.Update(isActive: true);
        await Until(() => controllers.Groups[1].Sent.Count == 3, "the stick at rest");
        gamepads.At[1] = new(0, 0, 0, 0, GamepadButtons.A);
        controllers.Update(isActive: true);
        controllers.Update(isActive: true);
        await Until(() => Sent(server).Count == 2, "the button");
        await Until(() => controllers.Groups[1].Sent.Any(v => v.Pressed), "its answer");
        // The window is no longer the user's.
        controllers.Update(isActive: false);
        await Until(() => Sent(server).Count == 3, "the release");
        Assert.Equal(["stick2.x=32768 stick2.y=32768 fire2=False", "fire2=True", "fire2=False"], Sent(server));
    });

    [Fact]
    public void A_refusal_is_told_and_not_repeated() => With(async (server, controllers, gamepads) =>
    {
        server.ControlsRefusal = "There is no such control.";
        gamepads.At[0] = default(GamepadReading);
        controllers.Update(isActive: true);
        await Until(() => controllers.Groups[0].Problem.Length > 0, "the refusal");
        Assert.Equal("There is no such control.", controllers.Groups[0].Problem);
        controllers.Update(isActive: true);
        Assert.Single(Sent(server));
        Assert.Null(controllers.Groups[0].Gamepad);
    });
}
