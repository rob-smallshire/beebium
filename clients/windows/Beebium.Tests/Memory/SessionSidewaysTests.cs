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
using Beebium.Client.Memory;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Memory;

public sealed class SessionSidewaysTests
{
    private static (FakeBeebiumServer, MachineSession, SessionSideways) Make()
    {
        var server = FakeBeebiumServer.Start();
        server.OsRom = new GetOsRomResponse { Title = "Acorn MOS 1.20" };
        server.Slots.Sockets.Add(new SocketStatus { SocketIndex = 0, AliasedSlots = { 0 }, Type = SidewaysSlotType.Ram });
        server.Slots.Sockets.Add(new SocketStatus { SocketIndex = 15, AliasedSlots = { 15 }, Type = SidewaysSlotType.Ram });
        server.Slots.ProtectionGroups.Add(new SidewaysProtectionGroup { Id = "board", Slots = { 0, 15 }, SupportsWriteProtect = true });
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        return (server, session, new SessionSideways(session, _ => { }));
    }

    [Fact]
    public void The_memory_is_followed_only_while_it_is_shown() => Run(async () =>
    {
        var (server, session, memory) = Make();
        await using var stopped = server;
        await session.Connect(server.Endpoint);
        await Task.Delay(50);
        Assert.Equal((false, 0), (memory.IsLoaded, server.SidewaysSubscribers));

        memory.IsShown = true;
        await Until(() => memory.IsLoaded && server.SidewaysSubscribers == 1, "the memory");
        Assert.Equal("Acorn MOS 1.20", memory.OsRom!.Name);
        Assert.Equal([15u, 0u], memory.Sockets.Select(s => s.Priority!.Value));

        memory.IsShown = false;
        await Until(() => server.SidewaysSubscribers == 0, "the stream's end");
        Assert.True(memory.IsLoaded);
        session.Disconnect();
    });

    [Fact]
    public void A_ROM_loaded_into_RAM_is_named_as_it_arrives() => Run(async () =>
    {
        var (server, session, memory) = Make();
        await using var stopped = server;
        memory.IsShown = true;
        await session.Connect(server.Endpoint);
        await Until(() => memory.IsLoaded, "the memory");
        server.Push(new SidewaysEvent { SlotHeaderChanged = new() { Slot = 15, RomHeader = new RomHeader { Recognised = true, Title = "Toolkit" } } });
        await Until(() => memory.Sockets[0].Name == "Toolkit", "the title");
        session.Disconnect();
    });

    [Fact]
    public void A_switch_shows_what_the_server_made_of_it_on_every_socket() => Run(async () =>
    {
        var (server, session, memory) = Make();
        await using var stopped = server;
        memory.IsShown = true;
        await session.Connect(server.Endpoint);
        await Until(() => memory.IsLoaded, "the memory");
        Assert.Null(await memory.Protect(memory.Sockets[0].WriteProtect!, SidewaysProtectionKind.WriteProtect, true));
        Assert.All(memory.Sockets, s => Assert.True(s.WriteProtect!.WriteProtected));

        Assert.Equal("There is no such switch.", await memory.Protect(new SidewaysProtectionGroup { Id = "gone" }, SidewaysProtectionKind.Hide, true));
        session.Disconnect();
    });

    [Fact]
    public void Another_machine_brings_its_own_OS_ROM() => Run(async () =>
    {
        var (server, session, memory) = Make();
        await using var stopped = server;
        memory.IsShown = true;
        await session.Connect(server.Endpoint);
        await Until(() => memory.OsRom is not null, "the OS ROM");
        server.OsRom = new GetOsRomResponse { Title = "Acorn MOS 3.50" };
        await session.Reconnect();
        await Until(() => memory.OsRom?.Name == "Acorn MOS 3.50", "the other");
        server.OsRom = null;
        await session.Reconnect();
        await Until(() => memory.IsLoaded, "the memory");
        Assert.Null(memory.OsRom);
        session.Disconnect();
    });
}
