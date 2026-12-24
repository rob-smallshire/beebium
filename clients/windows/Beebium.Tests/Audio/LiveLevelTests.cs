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

using Beebium.Client.Audio;
using Beebium.Client.Storage;

namespace Beebium.Tests.Audio;

/// <summary>A live input's meter, and the judgement that it is not keeping up (client specification 9.0).</summary>
public sealed class LiveLevelTests
{
    [Fact]
    public void The_bar_rises_at_once_and_the_peak_is_held_two_seconds()
    {
        var meter = new LevelMeter();
        Assert.Equal((LevelMeter.Floor, LevelMeter.Floor), (meter.Bar(9), meter.Peak(9)));
        meter.Take([0.1f, -0.5f, 0.2f], 1, 10);
        Assert.Equal(-6.02, meter.Bar(10), 2);
        meter.Take([0.001f], 1, 11);
        Assert.Equal(-26.02, meter.Bar(11), 2);
        Assert.Equal(-6.02, meter.Peak(12), 2);
        Assert.Equal(-16.02, meter.Peak(13), 2);
        Assert.Equal(LevelMeter.Floor, meter.Peak(60));
        Assert.Equal((0, 0.8, 1), (LevelMeter.Fraction(-70), LevelMeter.Fraction(-12), LevelMeter.Fraction(0)));
    }

    [Fact]
    public void Only_three_full_scale_samples_running_are_clipping_and_only_on_the_left()
    {
        var meter = new LevelMeter();
        meter.Take([1, 1, 0.5f, 1], 1, 0);
        Assert.False(meter.IsClipping(0));
        // The run goes on into the next packet.
        meter.Take([-1, 1], 1, 1);
        Assert.True(meter.IsClipping(2.9));
        Assert.False(meter.IsClipping(3));

        var stereo = new LevelMeter();
        stereo.Take([0, 1, 0, 1, 0, 1], 2, 0);
        Assert.False(stereo.IsClipping(0));
        Assert.Equal(LevelMeter.Floor, stereo.Bar(0));
    }

    [Fact]
    public void A_device_of_many_channels_gives_its_first_two() =>
        Assert.Equal([1, 2, 5, 6], InputFormat.FirstChannels([1, 2, 3, 4, 5, 6, 7, 8], 4, 2));

    [Fact]
    public void Starving_is_raised_after_three_seconds_and_again_only_once_it_has_cleared()
    {
        var detector = new LiveStarveDetector();
        // What the stream began with is no growth.
        Assert.Equal([LiveStarve.None, LiveStarve.None, LiveStarve.None, LiveStarve.Underrun, LiveStarve.None, LiveStarve.None],
            new ulong[] { 50, 60, 70, 80, 90, 100 }.Select(n => detector.Feed(0, n)).ToList());
        // Still for two seconds only: not cleared.
        Assert.All(new ulong[] { 100, 100, 110, 120, 130 }, n => Assert.Equal(LiveStarve.None, detector.Feed(0, n)));
        // The other condition is its own.
        Assert.Equal([LiveStarve.None, LiveStarve.None, LiveStarve.Overrun], new ulong[] { 1, 2, 3 }.Select(n => detector.Feed(n, 130)).ToList());
        Assert.Equal([LiveStarve.None, LiveStarve.None, LiveStarve.Underrun], new ulong[] { 140, 150, 160 }.Select(n => detector.Feed(3, n)).ToList());
    }
}
