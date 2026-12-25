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

using Beebium.Client.Application;
using Beebium.Client.Connection;
using Beebium.Client.Keyboard;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Connection;

/// <summary>The session and its recovery against an in-process server over real gRPC.</summary>
public sealed class MachineSessionTests
{
    private readonly List<ConnectionFailure> _failures = [];

    private MachineSession MakeSession()
    {
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        session.ConnectionFailed += _failures.Add;
        return session;
    }

    [Fact]
    public void Connecting_learns_the_machine_and_whether_it_is_here() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        await session.Connect(server.Endpoint);
        Assert.Empty(_failures);
        Assert.True(session.IsConnected);
        Assert.True(session.IsServerLocal);
        Assert.Equal("Model B #1", session.DisplayName);
        Assert.Equal(65u, session.KeyTable.IkByName("A"));

        session.Disconnect();
        Assert.False(session.IsConnected);
        Assert.False(session.IsServerLocal);
    });

    [Fact]
    public void A_server_on_another_host_is_not_local() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Info.HostFingerprint = "";
        var session = MakeSession();
        await session.Connect(server.Endpoint);
        Assert.True(session.IsConnected);
        Assert.False(session.IsServerLocal);
        session.Disconnect();
    });

    [Fact]
    public void A_server_of_another_version_is_used_and_named() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Info.ServerVersion = "0.28.1";
        var session = MakeSession();
        Assert.Equal("", session.VersionNotice);
        await session.Connect(server.Endpoint);
        Assert.True(session.IsConnected);
        Assert.StartsWith("This server is Beebium 0.28.1; ", session.VersionNotice, StringComparison.Ordinal);
        session.Disconnect();
        Assert.Equal("", session.VersionNotice);

        server.Info.ServerVersion = AppVersion.Number;
        await session.Connect(server.Endpoint);
        Assert.Equal("", session.VersionNotice);
        session.Disconnect();
    });

    [Theory]
    [InlineData("another-protocol", "different protocol")]
    [InlineData("", "does not report its protocol")]
    public void Another_protocol_is_refused_naming_both_and_the_server(string fingerprint, string sentence) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Info.ProtocolFingerprint = fingerprint;
        var session = MakeSession();
        await session.Connect(server.Endpoint);
        var failure = Assert.Single(_failures);
        Assert.Equal(FailureKind.Incompatible, failure.Kind);
        Assert.Contains(sentence, failure.Sentence, StringComparison.Ordinal);
        Assert.Contains("/opt/beebium/bin/beebium-server", failure.Detail, StringComparison.Ordinal);
        Assert.Contains(fingerprint, failure.Detail, StringComparison.Ordinal);
        Assert.Contains(FakeBeebiumServer.Fingerprint, failure.Detail, StringComparison.Ordinal);
        Assert.False(session.IsConnected);
        Assert.Equal(0, server.StatusSubscribers);
    });

    [Fact]
    public void Nothing_at_the_address_is_unreachable() => Run(async () =>
    {
        var server = FakeBeebiumServer.Start();
        await server.DisposeAsync();
        await MakeSession().Connect(server.Endpoint);
        Assert.Equal(FailureKind.Unreachable, Assert.Single(_failures).Kind);
    });

    [Fact]
    public void Frames_arrive_with_their_pixels_and_malformed_ones_are_skipped() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        await session.Connect(server.Endpoint);
        server.Push(FakeBeebiumServer.MakeFrame(6, missingBytes: 4));
        server.Push(FakeBeebiumServer.MakeFrame(7));
        VideoFrame? frame = null;
        await Until(() => (frame = session.Frames.Take()) is not null, "a frame");
        Assert.Equal(7ul, frame!.Header.FrameNumber);
        Assert.Equal((4u, 2u), (frame.Header.Width, frame.Header.Height));
        Assert.Equal(FieldOrder.EvenFirst, frame.Header.FieldOrder);
        Assert.Equal(4u, Assert.Single(frame.Header.Regions).PixelWidth);
        Assert.Equal(Enumerable.Repeat((byte)7, 32), frame.Pixels);
        frame.Dispose();
        session.Disconnect();
    });

    [Fact]
    public void Keys_go_one_at_a_time_and_a_last_release_survives_disconnecting() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.KeyCallTakes = TimeSpan.FromMilliseconds(20);
        var session = MakeSession();
        await session.Connect(server.Endpoint);
        session.Send([new(WireAction.KeyDown, 0), new(WireAction.KeyDown, 65), new(WireAction.BreakDown), new(WireAction.BreakUp)]);
        session.Send([new(WireAction.KeyUp, 65), new(WireAction.KeyUp, 0)]);
        session.Disconnect();
        await Until(() => server.Keys.Count == 6, "six key calls");
        Assert.Equal(["down 0", "down 65", "break down", "break up", "up 65", "up 0"], server.Keys);
    });

    [Theory]
    [InlineData(true, 0)]
    [InlineData(false, 2)]
    public void A_Caps_Lock_sync_taps_only_a_guest_that_disagrees(bool guestIsOn, int calls) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.GuestCapsLockIsOn = guestIsOn;
        var session = MakeSession();
        await session.Connect(server.Endpoint);
        session.Send([new(WireAction.CapsLockSync, 0, CapsLockOn: true), new(WireAction.KeyDown, 65)]);
        await Until(() => server.Keys.Contains("down 65"), "the key after it");
        Assert.Equal(calls, server.Keys.Count - 1);
        session.Disconnect();
    });

    [Fact]
    public void Status_events_carry_identity_and_readiness() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        var ready = new List<bool>();
        session.GuestReadyReported += ready.Add;
        await session.Connect(server.Endpoint);
        server.Push(new ServerStatusEvent { Status = ServerStatusType.ServerStatusMachineReset });
        server.Push(new ServerStatusEvent
        {
            Status = ServerStatusType.ServerStatusIdentityChanged,
            Identity = new MachineIdentity { Name = "Renamed" },
            GuestReady = true,
        });
        await Until(() => ready.Count == 2, "two events");
        Assert.Equal([false, true], ready);
        Assert.Equal("Renamed", session.DisplayName);
        session.Disconnect();
    });

    [Fact]
    public void A_rename_before_the_status_stream_began_is_in_its_first_event() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Push(new ServerStatusEvent
        {
            Status = ServerStatusType.ServerStatusReady,
            Identity = new MachineIdentity { Uuid = "u-1", Name = "Renamed" },
        });
        var session = MakeSession();
        var changes = 0;
        session.IdentityChanged += () => changes++;
        await session.Connect(server.Endpoint);
        await Until(() => session.DisplayName == "Renamed", "the new name");
        Assert.Equal(1, changes);
        session.Disconnect();
    });

    [Fact]
    public void A_server_that_announces_its_stop_is_not_fought() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        var recovery = new ConnectionRecovery(session, TimeProvider.System);
        await session.Connect(server.Endpoint);
        await Until(() => server.StatusSubscribers == 1, "the status stream");
        server.Push(ServerStatusType.ServerStatusShuttingDown);
        server.EndStatus();
        await Until(() => recovery.Verdict == ConnectionVerdict.Stopped, "stopped");
        await Task.Delay(700);   // past the first retry's delay
        Assert.Equal(ConnectionVerdict.Stopped, recovery.Verdict);
        Assert.Equal(1, server.StatusSubscribers);
        session.Disconnect();
    });

    [Fact]
    public void A_machine_that_stopped_and_came_back_can_be_connected_to_again() => Run(async () =>
    {
        var session = MakeSession();
        var recovery = new ConnectionRecovery(session, TimeProvider.System);
        int port;
        await using (var server = FakeBeebiumServer.Start())
        {
            port = server.Endpoint.Port;
            await session.Connect(server.Endpoint);
            await Until(() => server.StatusSubscribers == 1, "the status stream");
            server.Push(ServerStatusType.ServerStatusShuttingDown);
            server.EndStatus();
            await Until(() => recovery.Verdict == ConnectionVerdict.Stopped, "stopped");
        }
        await using var restarted = FakeBeebiumServer.Start(port);
        await session.Reconnect();
        Assert.True(session.IsConnected);
        Assert.Equal(ConnectionVerdict.Live, recovery.Verdict);
        session.Disconnect();
    });

    [Fact]
    public void A_server_that_dies_and_returns_is_reconnected_to() => Run(async () =>
    {
        var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        var recovery = new ConnectionRecovery(session, TimeProvider.System);
        var seen = new List<(ConnectionVerdict, int)>();
        recovery.VerdictChanged += () => seen.Add((recovery.Verdict, recovery.Attempt));
        await session.Connect(server.Endpoint);
        server.Push(ServerStatusType.ServerStatusHeartbeat);
        await server.DisposeAsync();
        await Until(() => seen.Contains((ConnectionVerdict.Reconnecting, 2)), "a second attempt");
        Assert.DoesNotContain(seen, s => s.Item1 == ConnectionVerdict.Died);

        await using var again = FakeBeebiumServer.Start(server.Endpoint.Port);
        await Until(() => recovery.Verdict == ConnectionVerdict.Live, "the connection back");
        Assert.True(session.IsConnected);
        session.Disconnect();
    });

    [Fact]
    public void Our_own_disconnect_is_no_loss() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        var changes = 0;
        session.LivenessChanged += () => changes++;
        await session.Connect(server.Endpoint);
        await Until(() => server.StatusSubscribers == 1, "the status stream");
        session.Disconnect();
        await Task.Delay(300);
        Assert.Equal(0, changes);
    });

    [Fact]
    public void Waking_rebuilds_a_connection_that_still_looks_alive_unless_the_machine_was_stopped() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = MakeSession();
        var recovery = new ConnectionRecovery(session, TimeProvider.System);
        await session.Connect(server.Endpoint);
        server.Push(ServerStatusType.ServerStatusReady);
        await Until(() => server.StatusSubscribers == 1, "the status stream");
        recovery.OnWillSleep();
        recovery.OnWake();
        await Until(() => server.StatusSubscribers == 2 && recovery.Verdict == ConnectionVerdict.Live, "the new connection");

        server.Push(ServerStatusType.ServerStatusShuttingDown);
        server.EndStatus();
        await Until(() => recovery.Verdict == ConnectionVerdict.Stopped, "the stop");
        recovery.OnWake();
        await Task.Delay(50);
        Assert.Equal(ConnectionVerdict.Stopped, recovery.Verdict);
        Assert.Equal(2, server.StatusSubscribers);
        session.Disconnect();
    });
}
