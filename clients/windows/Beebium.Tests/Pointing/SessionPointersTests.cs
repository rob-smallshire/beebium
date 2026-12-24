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
using Beebium.Client.Display;
using Beebium.Client.Pointing;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Pointing;

/// <summary>The mouse as the machine's pointing device: client specification 15.</summary>
public sealed class SessionPointersTests
{
    private static readonly PointerDescription AmxMouse = new()
    {
        PointerId = "amx-mouse-1", DisplayName = "AMX Mouse",
        Buttons = { new PointerButton { Id = "execute", DisplayName = "Execute" }, new PointerButton { Id = "move", DisplayName = "Move" }, new PointerButton { Id = "cancel", DisplayName = "Cancel" } },
    };

    private static void With(Func<FakeBeebiumServer, MachineSession, SessionPointers, Task> body, HostPointerState state = HostPointerState.ShownWhenApart) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Pointers.Pointers.Add(AmxMouse);
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var pointers = new SessionPointers(session, () => state, _ => { });
        pointers.Point(new(1, 1), HostButtons.None, isWindows: false);
        await session.Connect(server.Endpoint);
        await Until(() => pointers.Devices.Any(), "the device");
        await body(server, session, pointers);
        session.Disconnect();
    });

    private static string Line(PointerEvent e) =>
        $"{e.Sequence} {(e.InputCase == PointerEvent.InputOneofCase.Position ? $"{e.Position.X},{e.Position.Y}" : "left")} {string.Concat(e.Buttons.Select(b => b.Pressed ? 1 : 0))}";

    [Fact]
    public void Every_event_has_the_place_and_all_the_buttons() => With(async (server, _, pointers) =>
    {
        pointers.Point(new(10, 20), HostButtons.None, false);
        pointers.Point(new(11, 20), HostButtons.Left | HostButtons.Right, false);
        pointers.Point(new(11, 20), HostButtons.Middle, false);
        // Off the picture is said once, but a button let go there is said too.
        pointers.Point(null, HostButtons.Middle, false);
        pointers.Point(null, HostButtons.Middle, false);
        pointers.Point(null, HostButtons.None, false);
        await Until(() => server.PointerEvents.Count >= 5, "the events");
        Assert.Equal(["1 10,20 000", "2 11,20 101", "3 11,20 010", "4 left 010", "5 left 000"], server.PointerEvents.Select(Line));
    });

    [Fact]
    public void A_selections_drag_is_never_the_machines_to_its_end() => With(async (server, _, pointers) =>
    {
        pointers.Point(new(1, 1), HostButtons.Left, false);
        pointers.Point(new(2, 2), HostButtons.Left, isWindows: true);
        pointers.Point(new(3, 3), HostButtons.Left, isWindows: false);
        pointers.Point(new(4, 4), HostButtons.None, isWindows: false);
        pointers.Point(new(5, 5), HostButtons.None, isWindows: false);
        await Until(() => server.PointerEvents.Any(e => e.Position?.X == 5), "the pointer again");
        Assert.Equal(["1 1,1 100", "2 left 000", "3 5,5 000"], server.PointerEvents.Select(Line));
    });

    [Fact]
    public void The_cursor_hides_while_the_machines_pointer_is_under_it() => With(async (server, _, pointers) =>
    {
        PointerStatus Together() => new() { Observer = PointerObserver.Memory, Converged = true };
        server.PointerStatuses.Writer.TryWrite(Together());
        pointers.Point(new(1, 1), HostButtons.None, false);
        await Until(() => pointers.HidesCursor, "the cursor hidden");
        pointers.Point(null, HostButtons.None, false);
        Assert.False(pointers.HidesCursor);
        pointers.Point(new(1, 1), HostButtons.None, false);
        Assert.True(pointers.HidesCursor);
        pointers.IsLive = false;
        Assert.False(pointers.HidesCursor);
        pointers.IsLive = true;
        pointers.Point(new(1, 1), HostButtons.None, false);
        server.PointerStatuses.Writer.TryWrite(new(Together()) { Constrained = true });
        await Until(() => !pointers.HidesCursor, "the cursor shown");
    });

    [Fact]
    public void Hidden_and_shown_ask_nothing_of_the_server()
    {
        var together = new PointerStatus { Observer = PointerObserver.Memory, Converged = true };
        Assert.True(HostPointer.IsHidden(HostPointerState.Hidden, new()));
        Assert.False(HostPointer.IsHidden(HostPointerState.Shown, together));
        Assert.False(HostPointer.IsHidden(HostPointerState.ShownWhenApart, new() { Converged = true }));
    }

    [Fact]
    public void The_buttons_are_told_by_the_devices_names() =>
        Assert.Equal("Execute: click. Move: middle button. Cancel: right-click", HostPointer.Legend(AmxMouse));
}
