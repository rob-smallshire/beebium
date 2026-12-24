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

namespace Beebium.Tests.Audio;

public sealed class AudioTests
{
    private const int Rate = 48000;

    /// <summary>A Model B's sound, and a Music 5000's if asked.</summary>
    internal static AudioFormat Format(bool withMusic = false)
    {
        var format = new AudioFormat
        {
            SampleRate = Rate,
            SourceCount = 4,
            Groups = { new ChannelGroup { GroupId = 1, GroupName = "Internal Sound" } },
            Sources =
            {
                new AudioSource { SourceIndex = 1, SourceName = "SN76489", Encoding = SourceEncoding.Encoding2X16BitSigned, ChannelNames = { "1", "0" }, GroupId = 1 },
                new AudioSource { SourceIndex = 0, SourceName = "SN76489", Encoding = SourceEncoding.Encoding2X16BitSigned, ChannelNames = { "3", "2" }, GroupId = 1 },
                new AudioSource { SourceIndex = 3, SourceName = "", Encoding = SourceEncoding.EncodingSilence },
            },
        };
        if (withMusic)
        {
            format.Groups.Add(new ChannelGroup { GroupId = 2, GroupName = "Music 5000" });
            format.Sources.Add(new AudioSource { SourceIndex = 2, SourceName = "Music 5000", Encoding = SourceEncoding.Encoding2X16BitSigned, GroupId = 2, Bipolar = true });
        }
        return format;
    }

    private static uint Field(short low, short high = 0) => (ushort)low | ((uint)(ushort)high << 16);

    /// <summary>Plays <paramref name="seconds"/> of frames made by <paramref name="frame"/> and returns the output.</summary>
    private static float[] Play(AudioLayout layout, Mixer mixer, double seconds, Func<int, uint[]> frame)
    {
        mixer.SetLayout(layout);
        var frames = (int)(seconds * Rate);
        var ring = new FrameRing(frames, layout.FieldCount);
        var renderer = new AudioRenderer(layout, ring, mixer);
        ring.Write(Enumerable.Range(0, frames).SelectMany(frame).ToArray());
        var output = new float[2 * frames];
        renderer.Render(output);
        Assert.Equal(0, renderer.Underruns);
        return output;
    }

    /// <summary>The loudest of the last tenth of a second, when filters and glides have settled.</summary>
    private static float Peak(float[] output, int side = 0) =>
        output.Skip(output.Length - (Rate / 5)).Where((_, i) => i % 2 == side).Max(MathF.Abs);

    // A square wave on one half of field 0, as the chip's: from 0 to full scale.
    private static uint[] Tone(int i) => [Field((short)(i / 48 % 2 * 16384)), 0, 0, 0];

    [Fact]
    public void The_layout_is_what_the_format_says()
    {
        var layout = AudioLayout.From(Format(withMusic: true));
        Assert.Equal(["Internal Sound", "Music 5000"], layout.Groups.Select(g => g.Name));
        Assert.Equal(["0", "1", "2", "3"], layout.Groups[0].Channels.Select(c => layout.Channels[c].Name));
        Assert.Equal(["3", "2", "1", "0"], layout.Channels.Select(c => c.Name));
        Assert.Empty(layout.Groups[1].Channels);
        Assert.Equal(new StereoField(2, 1), Assert.Single(layout.StereoFields));
    }

    [Fact]
    public void A_group_the_format_does_not_list_still_has_a_control()
    {
        var format = Format();
        format.Groups.Clear();
        Assert.Equal("Group 1", Assert.Single(AudioLayout.From(format).Groups).Name);
    }

    [Fact]
    public void A_unipolar_channel_loses_its_DC_and_a_bipolar_field_does_not()
    {
        var layout = AudioLayout.From(Format(withMusic: true));
        Assert.Equal(0, Peak(Play(layout, new Mixer(), 1, _ => [Field(16384, 16384), 0, 0, 0])), 3);
        var music = Play(layout, new Mixer(), 0.5, _ => [0, 0, Field(4096, -8192), 0]);
        Assert.Equal(0.25, music[^2], 4);
        Assert.Equal(-0.5, music[^1], 4);
    }

    [Fact]
    public void Each_level_of_the_mixer_scales_what_is_beneath_it()
    {
        var layout = AudioLayout.From(Format(withMusic: true));
        var full = Peak(Play(layout, new Mixer(), 1, Tone));
        Assert.InRange(full, 0.1, 0.2);

        Mixer With(string control, double position, bool isMuted = false) => new() { [control] = new MixerSetting(position, isMuted) };
        var group = Mixer.Group(layout.Groups[0]);
        Assert.Equal(full / 10, Peak(Play(layout, With(Mixer.Master, 0.5), 1, Tone)), 4);
        Assert.Equal(full * 3.981, Peak(Play(layout, With(group, 99), 1, Tone)), 2);
        Assert.Equal(0, Peak(Play(layout, With(group, 1, isMuted: true), 1, Tone)), 4);
        Assert.Equal(0, Peak(Play(layout, With(Mixer.Master, 1, isMuted: true), 1, Tone)), 4);
        Assert.Equal(0, Peak(Play(layout, With(Mixer.Channel(layout, 0), 0), 1, Tone)), 4);
        Assert.Equal(full, Peak(Play(layout, With(Mixer.Channel(layout, 1), 0), 1, Tone)), 4);
        Assert.Equal(full, Peak(Play(layout, With(Mixer.Group(layout.Groups[1]), 0), 1, Tone)), 4);
    }

    [Fact]
    public void A_gain_glides_to_its_new_value()
    {
        var layout = AudioLayout.From(Format(withMusic: true));
        var mixer = new Mixer();
        mixer.SetLayout(layout);
        var ring = new FrameRing(Rate, 4);
        var renderer = new AudioRenderer(layout, ring, mixer);
        ring.Write(Enumerable.Repeat(new uint[] { 0, 0, Field(4096, 4096), 0 }, Rate).SelectMany(f => f).ToArray());
        var output = new float[2 * 2400];
        renderer.Render(output);
        mixer[Mixer.Master] = new MixerSetting(1, IsMuted: true);
        renderer.Render(output);
        Assert.InRange(output[0], 0.24, 0.25);
        Assert.Equal(0.25 / Math.E, output[2 * 240], 2);        // 5 ms on
        Assert.Equal(0, output[^1], 3);
    }

    [Fact]
    public void The_limiter_leaves_ordinary_sound_alone_and_never_clips()
    {
        Assert.Equal(-0.8f, AudioRenderer.SoftLimit(-0.8f));
        Assert.InRange(AudioRenderer.SoftLimit(1.2f), 0.9f, 0.99f);
        Assert.InRange(AudioRenderer.SoftLimit(-100), -1f, -0.99f);
    }

    [Fact]
    public void An_underrun_makes_one_gap_and_a_longer_buffer()
    {
        var layout = AudioLayout.From(Format(withMusic: true));
        var mixer = new Mixer();
        mixer.SetLayout(layout);
        var ring = new FrameRing(Rate, 4);
        var renderer = new AudioRenderer(layout, ring, mixer);
        void Receive(int ms) => ring.Write(Enumerable.Repeat(new uint[] { 0, 0, Field(4096, 4096), 0 }, ms * 48).SelectMany(f => f).ToArray());
        float Next(int ms)
        {
            var output = new float[2 * ms * 48];
            renderer.Render(output);
            return output[0];
        }

        Receive(119);
        Assert.Equal(0, Next(10));
        Assert.Null(renderer.FillError);
        Receive(1);
        Assert.NotEqual(0, Next(100));
        Assert.NotEqual(0, Next(30));       // 20 ms were left
        Assert.Equal((1, 180), (renderer.Underruns, renderer.LatencyMs));
        Receive(179);
        Assert.Equal(0, Next(10));
        Receive(1);
        Assert.NotEqual(0, Next(10));
        Assert.Equal(1, renderer.Underruns);
        for (var i = 0; i < 9; i++)
        {
            Receive(480);
            Next(900);
        }
        Assert.Equal(480, renderer.LatencyMs);
    }

    [Fact]
    public void The_ring_wraps_keeps_frames_whole_and_refuses_what_does_not_fit()
    {
        var ring = new FrameRing(5, 2);
        var read = new uint[6];
        for (uint i = 0; i < 20; i += 3)
        {
            Assert.Equal(3, ring.Write([i, i + 100, i + 1, i + 101, i + 2, i + 102]));
            Assert.Equal(3, ring.Read(read));
            Assert.Equal([i, i + 100, i + 1, i + 101, i + 2, i + 102], read);
        }
        Assert.Equal(5, ring.Write(new uint[14]));
        Assert.Equal(5, ring.Available);
    }

    [Fact]
    public void Drops_are_counted_exactly_from_the_sequence()
    {
        var intake = new StreamIntake(Rate);
        var late = TimeSpan.FromSeconds(1);
        Assert.True(intake.Accept(1000, 100, TimeSpan.Zero));
        Assert.True(intake.Accept(1100, 100, late));
        Assert.Equal(0, intake.Dropped);
        Assert.True(intake.Accept(1237, 100, late));
        Assert.Equal(37, intake.Dropped);
    }

    [Fact]
    public void Old_sound_goes_by_but_a_new_servers_beep_is_kept()
    {
        var running = new StreamIntake(Rate);
        Assert.False(running.Accept(500_000, 1024, TimeSpan.Zero));
        Assert.False(running.Accept(501_024, 1024, TimeSpan.FromMilliseconds(100)));
        Assert.True(running.Accept(502_048, 1024, TimeSpan.FromMilliseconds(320)));
        Assert.Equal(0, running.Dropped);
        Assert.True(new StreamIntake(Rate).Accept(0, 1024, TimeSpan.Zero));
    }

    [Fact]
    public void The_health_line_shows_for_five_seconds_after_a_fault()
    {
        var watch = new GlitchWatch();
        Assert.False(watch.Observe(new AudioHealth(0, 0, 120), TimeSpan.Zero));
        Assert.True(watch.Observe(new AudioHealth(1, 0, 180), TimeSpan.FromSeconds(1)));
        Assert.True(watch.Observe(new AudioHealth(1, 0, 180), TimeSpan.FromSeconds(5.9)));
        Assert.False(watch.Observe(new AudioHealth(1, 0, 180), TimeSpan.FromSeconds(6)));
        Assert.True(watch.Observe(new AudioHealth(1, 7, 180), TimeSpan.FromSeconds(9)));
    }

    [Fact]
    public void Steering_is_gentle_and_towards_the_target()
    {
        var steering = new RateSteering();
        Assert.Equal(1, steering.Next(null));
        Assert.Equal(1, steering.Next(0));
        for (var i = 0; i < 1000; i++)
        {
            steering.Next(5);
        }
        Assert.Equal(1 + RateSteering.Limit, steering.Next(5), 9);
        Assert.Equal(1 - RateSteering.Limit, new RateSteering().Next(-1), 9);
        Assert.InRange(new RateSteering().Next(0.1), 1.0001, 1.0002);
    }

    [Theory]
    [InlineData(0, "Off")]
    [InlineData(0.5, "-20 dB")]
    [InlineData(1, "0 dB")]
    [InlineData(1.3, "+12 dB")]
    public void A_position_reads_in_decibels(double position, string text) => Assert.Equal(text, Loudness.Text(position));

    [Fact]
    public void A_device_that_is_not_ours_is_left_to_Windows_to_convert_for()
    {
        Assert.True(OutputFormat.Read(OutputFormat.StereoFloat(48000)).Takes(48000));
        Assert.False(OutputFormat.Read(OutputFormat.StereoFloat(44100)).Takes(48000));
        // WAVEFORMATEXTENSIBLE, 48 kHz, 32 bits: float for one subformat, integer for the next.
        var extensible = new byte[40];
        OutputFormat.StereoFloat(48000).CopyTo(extensible, 0);
        (extensible[0], extensible[1]) = (0xFE, 0xFF);
        new Guid("00000003-0000-0010-8000-00aa00389b71").ToByteArray().CopyTo(extensible, 24);
        Assert.True(OutputFormat.Read(extensible).Takes(48000));
        extensible[24] = 1;
        Assert.False(OutputFormat.Read(extensible).Takes(48000));
        extensible[2] = 6;
        Assert.Equal(6, OutputFormat.Read(extensible).Channels);
    }
}
