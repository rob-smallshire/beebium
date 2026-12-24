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

namespace Beebium.Client.Audio;

/// <summary>A sound input of this computer's, by the name Windows gives it.</summary>
public sealed record AudioInput(string Id, string Name);

/// <summary>What an input gives: 32-bit float at the device's own rate, one channel or two.</summary>
public readonly record struct InputFormat(int SampleRate, int Channels)
{
    public override string ToString() => $"{SampleRate} Hz, {(Channels == 1 ? "mono" : "stereo")}";

    /// <summary>A device's frames with only their first channels.</summary>
    public static float[] FirstChannels(ReadOnlySpan<float> frames, int channels, int kept)
    {
        if (kept == channels)
        {
            return frames.ToArray();
        }
        var taken = new float[frames.Length / channels * kept];
        for (var i = 0; i < taken.Length; i++)
        {
            taken[i] = frames[i / kept * channels + i % kept];
        }
        return taken;
    }
}

/// <summary>An input was lost while it was captured.</summary>
/// <param name="Now">What it gives since it changed; null when it has been disconnected.</param>
public sealed record InputLoss(InputFormat? Now);

/// <summary>An input could not be opened; the message is a sentence.</summary>
public sealed class AudioInputException(string sentence, Exception inner) : Exception(sentence, inner);

/// <summary>An input being captured, until it is disposed.</summary>
public interface IAudioCapture : IDisposable
{
    InputFormat Format { get; }
    /// <summary>Whole frames as they come. It completes when the capture is disposed.</summary>
    ChannelReader<float[]> Samples { get; }
    Task<InputLoss> Lost { get; }
}

public interface IAudioInputs
{
    /// <summary>Those connected now, of every kind.</summary>
    IReadOnlyList<AudioInput> List();
    /// <exception cref="AudioInputException">It could not be opened.</exception>
    Task<IAudioCapture> Open(AudioInput input);
}
