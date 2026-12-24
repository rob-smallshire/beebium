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

using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Beebium.Tests.Support;
using Google.Protobuf;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Audio;

public sealed class SessionAudioTests
{
    private sealed class FakeOutput(AudioRenderer renderer) : IAudioOutput
    {
        public AudioRenderer Renderer => renderer;
        public bool IsPlaying { get; set; } = true;
        public bool IsDisposed { get; private set; }
        public void Dispose() => IsDisposed = true;
    }

    private static AudioChunk Chunk(ulong sequence, int ms) => new()
    {
        Sequence = sequence,
        SampleCount = (uint)ms * 48,
        Samples = ByteString.CopyFrom(MemoryMarshal.AsBytes(
            Enumerable.Repeat(new uint[] { 0, 0, 0x10001000, 0 }, ms * 48).SelectMany(f => f).ToArray().AsSpan())),
    };

    [Fact]
    public void Sound_goes_from_the_stream_to_the_output_until_the_connection_ends() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Audio = AudioTests.Format(withMusic: true);
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        FakeOutput? output = null;
        var audio = new SessionAudio(session, new Mixer(), r => output = new FakeOutput(r), _ => { });
        await session.Connect(server.Endpoint);
        await Until(() => audio.Layout is not null, "the layout");
        Assert.Equal(["Internal Sound", "Music 5000"], audio.Layout!.Groups.Select(g => g.Name));
        Assert.True(audio.HasOutput);

        server.Push(Chunk(0, 120));
        server.Push(Chunk((120 * 48) + 5, 10));
        await Until(() => audio.Health.Dropped > 0, "the second chunk");
        Assert.Equal(new AudioHealth(0, 5, 120), audio.Health);
        var sound = new float[200];
        output!.Renderer.Render(sound);
        Assert.Equal(0.25, sound[^1], 3);

        server.Push(Chunk((130 * 48) + 5, 480));     // more than there is room for
        await Until(() => audio.Health.Dropped > 5, "the overflow");
        Assert.Equal(5 + (110 * 48) - 100, audio.Health.Dropped);

        session.Disconnect();
        await Until(() => output.IsDisposed, "the output to close");
    });

    [Fact]
    public void With_no_device_nothing_is_kept_and_nothing_counted_lost() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Audio = AudioTests.Format();
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        FakeOutput? output = null;
        var audio = new SessionAudio(session, new Mixer(), r => output = new FakeOutput(r) { IsPlaying = false }, _ => { });
        await session.Connect(server.Endpoint);
        server.Push(Chunk(0, 600));
        server.Push(Chunk((600 * 48) + 1, 600));
        await Until(() => audio.Health.Dropped > 0, "both chunks");
        Assert.Equal(1, audio.Health.Dropped);
        Assert.False(audio.HasOutput);
        session.Disconnect();
    });

    /// <summary>A fact for a Windows host with somewhere to play sound.</summary>
    private sealed class SoundDeviceFactAttribute : FactAttribute
    {
        public SoundDeviceFactAttribute()
        {
            if (!OperatingSystem.IsWindows() || waveOutGetNumDevs() == 0)
            {
                Skip = "Needs a Windows sound device.";
            }
        }

        [DllImport("winmm.dll")]
        private static extern uint waveOutGetNumDevs();
    }

    /// <summary>
    /// At a rate the device does not run at, so that Windows converts, and at
    /// the usual one: either way the ring is emptied at the pace asked for.
    /// </summary>
    [SoundDeviceFact]
    [SupportedOSPlatform("windows")]
    public void The_device_plays_at_the_rate_asked_for()
    {
        foreach (var rate in new[] { 48000, 32000 })
        {
            var format = AudioTests.Format();
            format.SampleRate = (uint)rate;
            var layout = AudioLayout.From(format);
            var mixer = new Mixer();
            mixer.SetLayout(layout);
            var ring = new FrameRing(rate * 2, layout.FieldCount);
            var log = new List<string>();
            using var output = new WasapiOutput(new AudioRenderer(layout, ring, mixer), log.Add);
            Assert.True(SpinWait.SpinUntil(() => output.IsPlaying, 5000), string.Join("; ", log));
            ring.Write(new uint[rate * 2 * layout.FieldCount]);
            Thread.Sleep(1000);
            Assert.InRange(((rate * 2) - ring.Available) / (double)rate, 0.8, 1.3);
        }
    }
}
