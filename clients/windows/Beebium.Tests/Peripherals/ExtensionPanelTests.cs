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
using Beebium.Client.Peripherals;
using Beebium.Tests.Support;
using Grpc.Core;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Peripherals;

/// <summary>An extension's panel: client specification 12.1.</summary>
public sealed class ExtensionPanelTests
{
    private static async Task<(FakeBeebiumServer, MachineSession, ExtensionPanel)> Show(string id = "ext-1")
    {
        var server = FakeBeebiumServer.Start();
        server.Views.Writer.TryWrite(new View { ExtensionId = "ext-1", ViewRevision = 7 });
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var panel = new ExtensionPanel(session, id, _ => { }) { IsShown = true };
        await session.Connect(server.Endpoint);
        return (server, session, panel);
    }

    [Fact]
    public void A_panel_put_away_lets_go_of_its_stream_and_keeps_its_view() => Run(async () =>
    {
        var (server, session, panel) = await Show();
        await using var stopped = server;
        await Until(() => panel.View?.ViewRevision == 7, "the view");
        panel.IsShown = false;
        await Until(() => server.ViewSubscribers == 0, "the stream's end");
        Assert.NotNull(panel.View);
        panel.IsShown = true;
        server.Views.Writer.TryWrite(new View { ViewRevision = 8 });
        await Until(() => panel.View?.ViewRevision == 8, "the next view");
        session.Disconnect();
    });

    [Fact]
    public void What_is_refused_is_said_until_something_is_not() => Run(async () =>
    {
        var (server, session, panel) = await Show();
        await using var stopped = server;
        await Until(() => panel.View is not null, "the view");
        await panel.Dispatch(new() { ExtensionId = "ext-1", ControlId = "c", ViewRevision = 6 });
        Assert.Equal("The view has changed.", panel.Refusal);
        Assert.Equal(7u, panel.View!.ViewRevision);
        await panel.Dispatch(new() { ExtensionId = "ext-1", ControlId = "c", ViewRevision = 7 });
        Assert.Equal("", panel.Refusal);
        session.Disconnect();
    });

    [Theory]
    [InlineData(StatusCode.OK, false)]
    [InlineData(StatusCode.Unavailable, true)]
    public void An_extension_that_goes_takes_its_view_and_a_server_that_goes_does_not(StatusCode end, bool isKept) => Run(async () =>
    {
        var (server, session, panel) = await Show();
        await using var stopped = server;
        await Until(() => panel.View is not null, "the view");
        server.ViewsEnd = new Status(end, "gone");
        server.Views.Writer.Complete();
        await Until(() => isKept ? panel.IsStale : panel.View is null, "the end");
        Assert.Equal(isKept, panel.View is not null);
        session.Disconnect();
    });

    [Fact]
    public void An_extension_that_is_not_there_is_no_error() => Run(async () =>
    {
        var changes = 0;
        await using var server = FakeBeebiumServer.Start();
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var panel = new ExtensionPanel(session, "none", _ => { }) { IsShown = true };
        panel.Changed += () => changes++;
        await session.Connect(server.Endpoint);
        await Until(() => changes == 1, "the end");
        Assert.Equal((null, false, ""), (panel.View, panel.IsStale, panel.Refusal));
        session.Disconnect();
    });
}
