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
using Beebium.Client.Machines;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Machines;

/// <summary>The emulation speed: client specification 5.6.</summary>
public class SpeedTests
{
    [Fact]
    public void The_speed_is_the_servers_and_unlimited_goes_back_to_what_it_was() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Econet = new() { RequiresRealTime = true };
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var speed = new SessionSpeed(session, _ => { }) { IsShown = true };
        await session.Connect(server.Endpoint);
        server.Pacing.Writer.TryWrite(new() { SpeedMultiplier = 4, AchievedSpeedMultiplier = 3.2 });
        await Until(() => speed.Achieved is 3.2, "the sample");
        Assert.Equal((4, false), (speed.Multiplier, speed.IsUnlimited));

        await speed.SetUnlimited(true);
        Assert.Equal((4, true), (speed.Multiplier, speed.IsUnlimited));
        await speed.SetUnlimited(false);
        await speed.Set(1);
        Assert.Equal(["speed 0", "speed 4", "speed 1"], server.Machine.Where(c => c.StartsWith("speed", StringComparison.Ordinal)));
        session.Disconnect();
    });

    [Fact]
    public void Econet_that_needs_real_time_is_mentioned_only_at_another_speed() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Econet = new() { RequiresRealTime = true };
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var speed = new SessionSpeed(session, _ => { }) { IsShown = true };
        await session.Connect(server.Endpoint);
        await speed.Set(2);
        await Until(() => speed.IsEconetCutOff, "the warning");
        await speed.Set(1);
        Assert.False(speed.IsEconetCutOff);
        session.Disconnect();
    });

    [Theory]
    [InlineData(1, "1x")]
    [InlineData(0.25, "0.25x")]
    [InlineData(2.4049, "2.4x")]
    [InlineData(12.6, "13x")]
    public void A_speed_is_named_as_briefly_as_it_can_be(double multiplier, string text) => Assert.Equal(text, SessionSpeed.Name(multiplier));
}
