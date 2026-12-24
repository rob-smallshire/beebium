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

namespace Beebium.Client.Audio;

/// <summary>
/// Turns frames from the ring into stereo, with the arithmetic of the macOS
/// and Linux clients: each unipolar channel normalised, its DC removed by a
/// 10 Hz Butterworth high-pass and scaled; each bipolar field as it stands;
/// then the master and a soft limiter. It mixes as sound leaves the ring, so
/// a slider is heard at once, and gains glide, so that it does not click.
/// </summary>
/// <remarks>
/// The playing thread's alone, and it allocates nothing once made. The
/// filter runs in doubles: at 10 Hz in 32-bit floats its rounding error is
/// -49 dB.
/// </remarks>
public sealed class AudioRenderer
{
    private const double HighpassHz = 10, GlideMs = 5;
    private const float HalfFullScale = 8192;           // Sn76489::FULL_SCALE / 2
    // A quarter, for one of four channels, over 1.18, the high-pass's
    // overshoot on the chip's lowest tone (the macOS client's derivation).
    private const float ChannelGain = 0.2125f;
    // Set by the peaks of real pieces, not the digital full scale (ditto).
    private const float StereoGain = 2f / 32768;
    private const float CentrePan = 0.70710678f;        // constant power
    private const int BlockFrames = 1024;

    private struct Filter
    {
        public double X1, X2, Y1, Y2;
    }

    private readonly AudioLayout _layout;
    private readonly FrameRing _ring;
    private readonly Mixer _mixer;
    private readonly PreRoll _preRoll;
    private readonly Filter[] _filters;
    private readonly float[] _gains;
    private readonly uint[] _frames;
    private readonly double _b0, _b1, _a1, _a2;
    private readonly float _glide;
    private long _underruns;

    public AudioRenderer(AudioLayout layout, FrameRing ring, Mixer mixer)
    {
        (_layout, _ring, _mixer) = (layout, ring, mixer);
        _preRoll = new PreRoll(layout.SampleRate);
        _filters = new Filter[layout.Channels.Count];
        _gains = mixer.Gains.ToArray();
        _frames = new uint[BlockFrames * ring.Fields];
        _glide = (float)(1 - Math.Exp(-1000 / (GlideMs * layout.SampleRate)));
        // The Audio EQ Cookbook's high-pass at Q = 1/sqrt 2; b2 is b0.
        var omega = 2 * Math.PI * HighpassHz / layout.SampleRate;
        var (sine, cosine) = (Math.Sin(omega), Math.Cos(omega));
        var alpha = sine / Math.Sqrt(2);
        var a0 = 1 + alpha;
        (_b0, _b1, _a1, _a2) = ((1 + cosine) / 2 / a0, -(1 + cosine) / a0, -2 * cosine / a0, (1 - alpha) / a0);
    }

    public int SampleRate => _layout.SampleRate;
    public int LatencyMs => _preRoll.TargetMs;
    public long Underruns => Volatile.Read(ref _underruns);

    /// <summary>
    /// How far the ring is from its target, as a fraction of it: what the
    /// output steers its rate by. Null while there is nothing to hold.
    /// </summary>
    public double? FillError => _preRoll.IsPriming ? null : ((double)_ring.Available / _preRoll.TargetFrames) - 1;

    /// <summary>Identity to 0.8, then a smooth shoulder that never reaches 1.</summary>
    public static float SoftLimit(float x)
    {
        const float Knee = 0.8f;
        var magnitude = MathF.Abs(x);
        return magnitude <= Knee ? x
            : MathF.CopySign(Knee + ((1 - Knee) * (1 - MathF.Exp(-(magnitude - Knee) / (1 - Knee)))), x);
    }

    /// <summary>For a device just opened: what was held meanwhile is old.</summary>
    public void Restart()
    {
        _ring.Clear();
        _preRoll.Prime();
    }

    /// <summary>Fills all of <paramref name="stereo"/>, interleaved, with silence where there is no sound.</summary>
    public void Render(Span<float> stereo)
    {
        while (stereo.Length > 0)
        {
            var length = Math.Min(stereo.Length, 2 * BlockFrames);
            RenderBlock(stereo[..length]);
            stereo = stereo[length..];
        }
    }

    private void RenderBlock(Span<float> stereo)
    {
        var wanted = stereo.Length / 2;
        var got = 0;
        if (_preRoll.MayPlay(_ring.Available))
        {
            got = _ring.Read(_frames.AsSpan(0, wanted * _ring.Fields));
            if (got < wanted)
            {
                Interlocked.Increment(ref _underruns);
                _preRoll.OnUnderrun();
            }
        }
        var targets = _mixer.Gains;
        var channels = _layout.Channels.Count;
        for (var i = 0; i < got; i++)
        {
            var frame = _frames.AsSpan(i * _ring.Fields, _ring.Fields);
            for (var g = 0; g < _gains.Length; g++)
            {
                _gains[g] += (targets[g] - _gains[g]) * _glide;
            }
            var mono = 0f;
            for (var c = 0; c < channels; c++)
            {
                var channel = _layout.Channels[c];
                ref var f = ref _filters[c];
                var x = (double)(short)(frame[channel.Field] >> channel.Shift) / HalfFullScale;
                var y = (_b0 * (x + f.X2)) + (_b1 * f.X1) - (_a1 * f.Y1) - (_a2 * f.Y2);
                (f.X2, f.X1, f.Y2, f.Y1) = (f.X1, x, f.Y1, y);
                mono += (float)y * _gains[c];
            }
            var left = mono * ChannelGain * CentrePan;
            var right = left;
            for (var s = 0; s < _layout.StereoFields.Count; s++)
            {
                var field = frame[_layout.StereoFields[s].Field];
                left += (short)field * StereoGain * _gains[channels + s];
                right += (short)(field >> 16) * StereoGain * _gains[channels + s];
            }
            stereo[2 * i] = SoftLimit(left * _gains[^1]);
            stereo[(2 * i) + 1] = SoftLimit(right * _gains[^1]);
        }
        stereo[(2 * got)..].Clear();
    }
}
