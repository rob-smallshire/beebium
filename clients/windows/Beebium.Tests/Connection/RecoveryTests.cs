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

namespace Beebium.Tests.Connection;

/// <summary>Liveness, the reconnect policy and the verdict: client specification 4.3 and 4.4.</summary>
public sealed class RecoveryTests
{
    private static TimeSpan Seconds(double seconds) => TimeSpan.FromSeconds(seconds);

    [Fact]
    public void Silence_for_longer_than_the_watchdog_is_unreachable_until_the_next_event()
    {
        var liveness = new LivenessTracker();
        liveness.OnTick(Seconds(100));
        Assert.Equal(Liveness.Active, liveness.State);   // not armed before the first event
        liveness.OnEvent(Seconds(100), false);
        liveness.OnTick(Seconds(102));
        Assert.Equal(Liveness.Active, liveness.State);
        liveness.OnTick(Seconds(102.1));
        Assert.Equal(Liveness.Unreachable, liveness.State);
        liveness.OnEvent(Seconds(103), false);
        Assert.Equal(Liveness.Active, liveness.State);
    }

    [Theory]
    [InlineData(true, Liveness.Stopped)]
    [InlineData(false, Liveness.Died)]
    public void An_ended_stream_was_stopped_if_announced_and_died_if_not(bool announced, Liveness expected)
    {
        var liveness = new LivenessTracker();
        liveness.OnEvent(Seconds(1), announced);
        liveness.OnEvent(Seconds(2), false);
        liveness.OnStreamEnd();
        Assert.Equal(expected, liveness.State);
        liveness.OnEvent(Seconds(3), false);
        Assert.Equal(expected, liveness.State);          // terminal
    }

    [Fact]
    public void A_lost_connection_is_retried_after_half_a_second_doubling_to_eight_eight_times()
    {
        var policy = new ReconnectPolicy();
        var delays = new List<double>();
        for (var delay = policy.OnConnectionLost(); delay is { } wait; delay = policy.OnAttemptFailed())
        {
            delays.Add(wait.TotalSeconds);
            Assert.Equal(TimeSpan.Zero, policy.OnTimer());
        }
        Assert.Equal([0.5, 1, 2, 4, 8, 8, 8, 8], delays);
        Assert.Equal(RecoveryPhase.GaveUp, policy.Phase);

        Assert.Equal(TimeSpan.Zero, policy.OnRetry());
        Assert.Equal(1, policy.Attempt);
        Assert.Equal(Seconds(1), policy.OnAttemptFailed());
    }

    [Fact]
    public void A_graceful_stop_is_never_fought()
    {
        var policy = new ReconnectPolicy();
        policy.OnConnectionLost();
        policy.OnGracefulStop();
        Assert.Null(policy.OnTimer());
        Assert.Null(policy.OnWake(connectionIsLive: false));
        Assert.Equal(RecoveryPhase.Idle, policy.Phase);
    }

    [Fact]
    public void Closing_the_window_cancels_recovery_for_good()
    {
        var policy = new ReconnectPolicy();
        policy.OnConnectionLost();
        policy.OnWindowClosing();
        Assert.Null(policy.OnTimer());
        Assert.Null(policy.OnConnectionLost());
        Assert.Null(policy.OnWake(connectionIsLive: true));
    }

    [Fact]
    public void Waking_tries_at_once_whatever_the_connection_looked_like()
    {
        var policy = new ReconnectPolicy();
        policy.OnConnectionLost();
        policy.OnWillSleep();
        Assert.Null(policy.OnTimer());
        Assert.Equal(TimeSpan.Zero, policy.OnWake(connectionIsLive: false));
        Assert.Equal(TimeSpan.Zero, new ReconnectPolicy().OnWake(connectionIsLive: true));
    }

    [Theory]
    [InlineData(Liveness.Active, RecoveryPhase.Idle, ConnectionVerdict.Live)]
    [InlineData(Liveness.Unreachable, RecoveryPhase.Idle, ConnectionVerdict.Unreachable)]
    [InlineData(Liveness.Stopped, RecoveryPhase.Idle, ConnectionVerdict.Stopped)]
    [InlineData(Liveness.Died, RecoveryPhase.Idle, ConnectionVerdict.Died)]
    [InlineData(Liveness.Died, RecoveryPhase.Waiting, ConnectionVerdict.Reconnecting)]
    [InlineData(Liveness.Active, RecoveryPhase.Attempting, ConnectionVerdict.Reconnecting)]
    [InlineData(Liveness.Died, RecoveryPhase.GaveUp, ConnectionVerdict.CouldNotReconnect)]
    public void Recovery_outranks_liveness(Liveness liveness, RecoveryPhase phase, ConnectionVerdict verdict) =>
        Assert.Equal(verdict, OverlayContent.Verdict(liveness, phase));

    [Fact]
    public void Every_loss_has_words_of_its_own_and_only_giving_up_offers_Retry()
    {
        var losses = Enum.GetValues<ConnectionVerdict>().Where(v => v != ConnectionVerdict.Live)
            .Select(v => OverlayContent.For(v, "Model B", 3)!).ToList();
        Assert.Equal(losses.Count, losses.Select(l => l.Title).Distinct().Count());
        Assert.Equal("Could not reconnect to Model B", Assert.Single(losses, l => l.CanRetry).Title);
        Assert.Null(OverlayContent.For(ConnectionVerdict.Live, "Model B", 0));
    }
}
