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
using System.Runtime.InteropServices.Marshalling;
using System.Runtime.Versioning;

namespace Beebium.Client.Audio;

/// <summary>
/// Plays a renderer on the default sound device: WASAPI, shared mode, event
/// driven, on a thread of its own. Follows the default device as it changes,
/// and waits for one when there is none.
/// </summary>
[SupportedOSPlatform("windows")]
public sealed class WasapiOutput : IAudioOutput
{
    private static readonly TimeSpan RetryEvery = TimeSpan.FromSeconds(1);
    // A device that asks for nothing for this long has gone without saying so.
    private static readonly TimeSpan DeviceIsDead = TimeSpan.FromSeconds(2);
    private const int AdjustEveryWakes = 50;

    private readonly AudioRenderer _renderer;
    private readonly Action<string> _log;
    private readonly AutoResetEvent _wake = new(false);
    private readonly Thread _thread;
    private volatile bool _isStopping, _isDeviceStale, _isPlaying;

    public WasapiOutput(AudioRenderer renderer, Action<string> log)
    {
        (_renderer, _log) = (renderer, log);
        _thread = new Thread(Run) { IsBackground = true, Name = "sound output", Priority = ThreadPriority.Highest };
        _thread.Start();
    }

    public bool IsPlaying => _isPlaying;

    public void Dispose()
    {
        _isStopping = true;
        _wake.Set();
        _thread.Join();
        _wake.Dispose();
    }

    private void Run()
    {
        IMMDeviceEnumerator? enumerator = null;
        DefaultDeviceWatch? watch = null;
        var lastFailure = "";
        try
        {
            Wasapi.JoinMultithreadedApartment();
            Wasapi.UseProAudioScheduling();
            enumerator = Wasapi.CreateEnumerator();
            enumerator.RegisterEndpointNotificationCallback(watch = new DefaultDeviceWatch(OnDefaultDeviceChanged));
            while (!_isStopping)
            {
                try
                {
                    _isDeviceStale = false;
                    Play(enumerator);
                    lastFailure = "";
                }
                catch (Exception e)
                {
                    // None fitted, unplugged, or taken by another program.
                    if (e.Message != lastFailure)
                    {
                        _log($"no sound device: 0x{e.HResult:X8} {e.Message}");
                        lastFailure = e.Message;
                    }
                    _wake.WaitOne(RetryEvery);
                }
                finally
                {
                    _isPlaying = false;
                }
            }
        }
        catch (Exception e)
        {
            _log($"sound output failed: {e}");
        }
        finally
        {
            if (enumerator is not null && watch is not null)
            {
                enumerator.UnregisterEndpointNotificationCallback(watch);
            }
            Wasapi.Release(enumerator);
        }
    }

    /// <summary>Plays on the device that is now the default until it is not, or this is disposed.</summary>
    private unsafe void Play(IMMDeviceEnumerator enumerator)
    {
        IAudioRenderClient? render = null;
        IAudioClockAdjustment? adjustment = null;
        var client = Wasapi.ActivateDefault(enumerator);
        try
        {
            var mix = MixFormat(client);
            var isDirect = mix.Takes(_renderer.SampleRate);
            var isSteered = RateSteering.IsEnabled && isDirect;
            var flags = Wasapi.EventCallback | Wasapi.NoPersist
                | (isSteered ? Wasapi.RateAdjust : 0)
                | (isDirect ? 0 : Wasapi.AutoConvertPcm | Wasapi.SrcDefaultQuality);
            fixed (byte* format = OutputFormat.StereoFloat(_renderer.SampleRate))
            {
                client.Initialize(Wasapi.Shared, flags, 0, 0, (nint)format, 0);
            }
            client.GetBufferSize(out var bufferFrames);
            client.SetEventHandle(_wake.SafeWaitHandle.DangerousGetHandle());
            render = Wasapi.Service<IAudioRenderClient>(client);
            adjustment = isSteered ? Wasapi.Service<IAudioClockAdjustment>(client) : null;
            _log($"sound device: {mix}, {(isDirect ? "played directly" : "converted by Windows")}, buffer {bufferFrames} frames");

            render.GetBuffer(bufferFrames, out _);
            render.ReleaseBuffer(bufferFrames, Wasapi.BufferSilent);
            _renderer.Restart();
            _isPlaying = true;
            client.Start();
            var steering = new RateSteering();
            for (var wakes = 0L; !_isStopping && !_isDeviceStale; wakes++)
            {
                if (!_wake.WaitOne(DeviceIsDead))
                {
                    _log("the sound device stopped asking for sound");
                    return;
                }
                client.GetCurrentPadding(out var padding);
                var frames = bufferFrames - padding;
                if (frames > 0)
                {
                    render.GetBuffer(frames, out var data);
                    _renderer.Render(new Span<float>((void*)data, (int)frames * 2));
                    render.ReleaseBuffer(frames, 0);
                }
                var rate = steering.Next(_renderer.FillError);
                if (wakes % AdjustEveryWakes == 0)
                {
                    adjustment?.SetSampleRate((float)(_renderer.SampleRate * rate));
                }
            }
            client.Stop();
        }
        finally
        {
            Wasapi.Release(adjustment);
            Wasapi.Release(render);
            Wasapi.Release(client);
        }
    }

    private static unsafe OutputFormat MixFormat(IAudioClient client)
    {
        client.GetMixFormat(out var format);
        try
        {
            // The plain structure ends with the size of what follows it.
            var extra = *(ushort*)(format + OutputFormat.PlainSize - sizeof(ushort));
            return OutputFormat.Read(new ReadOnlySpan<byte>((void*)format, OutputFormat.PlainSize + extra));
        }
        finally
        {
            Marshal.FreeCoTaskMem(format);
        }
    }

    private void OnDefaultDeviceChanged()
    {
        _isDeviceStale = true;
        _wake.Set();
    }
}

/// <summary>Hears of the default device's changes, on a thread of Windows's own.</summary>
[GeneratedComClass]
internal sealed partial class DefaultDeviceWatch(Action changed) : IMMNotificationClient
{
    public void OnDeviceStateChanged(nint deviceId, uint state)
    {
    }

    public void OnDeviceAdded(nint deviceId)
    {
    }

    public void OnDeviceRemoved(nint deviceId)
    {
    }

    public void OnDefaultDeviceChanged(int flow, int role, nint deviceId)
    {
        if (flow == Wasapi.Render && role == Wasapi.Console)
        {
            changed();
        }
    }

    public void OnPropertyValueChanged(nint deviceId, PropertyKey key)
    {
    }
}
