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
using Beebium.Client.Network;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Network;

/// <summary>The Econet as the sidebar shows it: client specification 12.4.</summary>
public sealed class SessionEconetTests
{
    private static GetEconetStatusResponse Status(uint configured = 101, uint inForce = 101) =>
        new() { HasEconetSocket = true, Enabled = true, Connected = true, StationId = configured, StationInForce = inForce, StationMin = 1, StationMax = 254 };

    private static void With(GetEconetStatusResponse status, Func<FakeBeebiumServer, SessionEconet, Task> body) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Econet = status;
        server.Transports.Transports.Add(new EconetTransport { Id = "opaque", Name = "aun", HasUi = true });
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var econet = new SessionEconet(session, _ => { }) { IsShown = true };
        await session.Connect(server.Endpoint);
        await Until(() => econet.Status is not null && econet.Transports.Count == 1, "the status");
        await body(server, econet);
        session.Disconnect();
    });

    [Fact]
    public void A_new_number_is_pending_until_the_guest_takes_it() => With(Status(), async (server, econet) =>
    {
        Assert.Equal((101u, null), (econet.Station, econet.PendingStation));
        Assert.Null(await econet.SetStation(7));
        // Until the server says so nothing has changed.
        Assert.Null(econet.PendingStation);
        server.EconetStatuses.Writer.TryWrite(Status(configured: 7));
        await Until(() => econet.PendingStation == 7, "the pending number");
        Assert.Equal(101u, econet.Station);
        server.EconetStatuses.Writer.TryWrite(Status(configured: 7, inForce: 7));
        await Until(() => econet.Station == 7, "the Break");
        Assert.Null(econet.PendingStation);
        Assert.Equal("Thirteen is unlucky.", await econet.SetStation(13));
    });

    [Theory]
    [InlineData(" 7 ", 7u)]
    [InlineData("254", 254u)]
    [InlineData("0", null)]
    [InlineData("255", null)]
    [InlineData("-1", null)]
    [InlineData("", null)]
    [InlineData("99999999999", null)]
    public void A_typed_number_is_held_to_the_servers_bounds(string text, uint? station) => With(Status(), (_, econet) =>
    {
        var (read, problem) = econet.Read(text);
        Assert.Equal(station, read);
        Assert.Equal(station is null ? "A station's number is from 1 to 254." : "", problem);
        return Task.CompletedTask;
    });

    [Fact]
    public void A_lost_status_keeps_what_is_set_and_not_what_is_live() => With(Status(), async (server, econet) =>
    {
        var clash = Status();
        (clash.AunStationCollisionCount, clash.AunLastStationCollision, clash.GatedBySpeed) = (2, "0.101 at HOST", true);
        server.EconetStatuses.Writer.TryWrite(clash);
        await Until(() => econet.Collision.Length > 0, "the collision");
        Assert.Equal("Two stations have the same number: 0.101 at HOST (and 1 more)", econet.Collision);
        Assert.Equal(("Connected", true), (econet.Connection, econet.IsPausedBySpeed));

        server.EconetStatuses.Writer.Complete();
        await Until(() => econet.IsLost, "the loss");
        Assert.Equal(("Unknown", "", false, 101u, true), (econet.Connection, econet.Collision, econet.IsPausedBySpeed, econet.Station, econet.IsFitted));
    });
}
