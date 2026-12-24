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
    [InlineData(1, "1\u00D7")]
    [InlineData(0.25, "1/4")]
    [InlineData(0.3, "0.3\u00D7")]
    [InlineData(2.4049, "2.4\u00D7")]
    [InlineData(12.6, "13\u00D7")]
    public void A_speed_is_named_as_briefly_as_it_can_be(double multiplier, string text) => Assert.Equal(text, SessionSpeed.Name(multiplier));

    [Theory]
    [InlineData(1, new[] { -3, -2, -1, 0, 1, 2, 3 })]
    [InlineData(8, new[] { -3, -2, -1, 0, 1, 2, 3 })]
    [InlineData(9, new[] { -4, -3, -2, -1, 0, 1, 2, 3, 4 })]
    [InlineData(17, new[] { -6, -4, -2, 0, 2, 4, 6 })]
    [InlineData(200, new[] { -8, -6, -4, -2, 0, 2, 4, 6, 8 })]
    public void The_scale_has_real_time_in_the_middle_and_reaches_what_the_computer_can(double attainable, int[] marks) =>
        Assert.Equal(marks, SpeedScale.For(attainable).Marks);

    [Fact]
    public void A_spike_does_not_widen_the_scale_and_a_speed_kept_up_does()
    {
        var reach = new AttainableSpeed();
        for (var i = 0; i < 30; i++)
        {
            reach.Add(6);
        }
        reach.Add(400);
        reach.Add(double.PositiveInfinity);
        Assert.Equal(6, reach.Value);
        for (var i = 0; i < 10; i++)
        {
            reach.Add(30);
        }
        Assert.Equal(30, reach.Value);
        for (var i = 0; i < 60; i++)
        {
            reach.Add(0.5);
        }
        Assert.Equal(1, reach.Value);
    }
}
