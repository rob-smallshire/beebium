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

using System.Diagnostics;
using System.Runtime.InteropServices;
using Beebium.Client.Connection;
using Grpc.Core;

namespace Beebium.Client.Audio;

/// <summary>Somewhere a renderer plays; disposed when the connection ends.</summary>
public interface IAudioOutput : IDisposable
{
    /// <summary>False while there is no device to play on.</summary>
    bool IsPlaying { get; }
}

/// <summary>
/// A machine window's sound: asks the server for its format once a
/// connection, then fills a ring from the stream for the output to empty.
/// Used from the UI thread; the stream is read on another, so that a busy
/// window does not starve the sound.
/// </summary>
public sealed class SessionAudio
{
    private const uint ChunkFrames = 512;  // about 11 ms

    private sealed class Playing(AudioRenderer renderer, StreamIntake intake, IAudioOutput output)
    {
        private long _refused, _dropped;
        public AudioRenderer Renderer => renderer;
        public StreamIntake Intake => intake;
        public IAudioOutput Output => output;
        public void NoteRefused(int frames) => _refused += frames;
        public void Publish() => Volatile.Write(ref _dropped, _refused + intake.Dropped);
        public AudioHealth Health => new(renderer.Underruns, Volatile.Read(ref _dropped), renderer.LatencyMs);
    }

    private readonly Func<AudioRenderer, IAudioOutput> _open;
    private readonly Action<string> _log;
    private Playing? _playing;

    public SessionAudio(MachineSession session, Mixer mixer, Func<AudioRenderer, IAudioOutput> open, Action<string> log)
    {
        (Mixer, _open, _log) = (mixer, open, log);
        session.Connected += () => _ = Start(session.Link!);
    }

    /// <summary>The server has said what its sound is made of.</summary>
    public event Action? LayoutChanged;

    public Mixer Mixer { get; }
    public AudioLayout? Layout { get; private set; }
    /// <summary>This connection's, from zero.</summary>
    public AudioHealth Health => _playing?.Health ?? default;
    public bool HasOutput => _playing?.Output.IsPlaying ?? false;

    private async Task Start(SessionLink link)
    {
        _playing = null;
        AudioFormat format;
        try
        {
            format = await new AudioService.AudioServiceClient(link.Channel)
                .GetAudioFormatAsync(new GetAudioFormatRequest(), cancellationToken: link.Ended);
        }
        catch (RpcException e)
        {
            if (!link.Ended.IsCancellationRequested)
            {
                _log($"no sound: {e.Status}");
            }
            return;
        }
        if (link.Ended.IsCancellationRequested || format.SourceCount == 0)
        {
            return;
        }
        var layout = Layout = AudioLayout.From(format);
        _log($"sound: {layout.SampleRate} Hz, {string.Join(", ", layout.Groups.Select(g => g.Name))}");
        Mixer.SetLayout(layout);
        var ring = new FrameRing(layout.SampleRate * PreRoll.CapacityMs / 1000, layout.FieldCount);
        var renderer = new AudioRenderer(layout, ring, Mixer);
        var playing = _playing = new Playing(renderer, new StreamIntake(layout.SampleRate), _open(renderer));
        LayoutChanged?.Invoke();
        await Task.Run(() => Receive(link, layout, ring, playing));
    }

    private async Task Receive(SessionLink link, AudioLayout layout, FrameRing ring, Playing playing)
    {
        try
        {
            using var call = new AudioService.AudioServiceClient(link.Channel)
                .SubscribeAudio(new SubscribeAudioRequest { ChunkSize = ChunkFrames }, cancellationToken: link.Ended);
            while (await call.ResponseStream.MoveNext(link.Ended).ConfigureAwait(false))
            {
                var chunk = call.ResponseStream.Current;
                // Without a device the ring stands full, and that is not a fault to count.
                if (playing.Intake.Accept(chunk.Sequence, chunk.SampleCount, Stopwatch.GetElapsedTime(0)) && playing.Output.IsPlaying)
                {
                    var words = MemoryMarshal.Cast<byte, uint>(chunk.Samples.Span);
                    playing.NoteRefused((words.Length / layout.FieldCount) - ring.Write(words));
                }
                playing.Publish();
            }
            _log("audio stream ended");
        }
        catch (RpcException e)
        {
            if (!link.Ended.IsCancellationRequested)
            {
                _log($"audio stream ended: {e.Status}");
            }
        }
        catch (OperationCanceledException)
        {
        }
        finally
        {
            playing.Output.Dispose();
        }
    }
}
