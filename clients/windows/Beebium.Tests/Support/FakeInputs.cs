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

using System.Threading.Channels;
using Beebium.Client.Audio;

namespace Beebium.Tests.Support;

/// <summary>One sound input, which gives what the test puts in it.</summary>
internal sealed class FakeInputs : IAudioInputs
{
    public static readonly AudioInput LineIn = new("id", "Line In");

    public FakeCapture? Capture { get; private set; }
    public AudioInputException? Refusal { get; set; }

    public IReadOnlyList<AudioInput> List() => [LineIn];

    public Task<IAudioCapture> Open(AudioInput input) =>
        Refusal is { } refusal ? Task.FromException<IAudioCapture>(refusal) : Task.FromResult<IAudioCapture>(Capture = new FakeCapture());

    internal sealed class FakeCapture : IAudioCapture
    {
        private readonly Channel<float[]> _samples = Channel.CreateUnbounded<float[]>();
        private readonly TaskCompletionSource<InputLoss> _lost = new();

        public InputFormat Format => new(44100, 2);
        public ChannelReader<float[]> Samples => _samples.Reader;
        public Task<InputLoss> Lost => _lost.Task;
        public bool IsDisposed { get; private set; }

        public void Give(params float[] frames) => _samples.Writer.TryWrite(frames);
        public void Lose(InputLoss loss) => _lost.TrySetResult(loss);
        public void Dispose()
        {
            IsDisposed = true;
            _samples.Writer.TryComplete();
        }
    }
}
