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
using System.Threading.Channels;

namespace Beebium.Client.Audio;

/// <summary>This computer's sound inputs, by WASAPI.</summary>
[SupportedOSPlatform("windows")]
public sealed class WasapiInputs(Action<string> log) : IAudioInputs
{
    public IReadOnlyList<AudioInput> List()
    {
        IMMDeviceEnumerator? enumerator = null;
        try
        {
            enumerator = Wasapi.CreateEnumerator();
            return Wasapi.ActiveInputs(enumerator);
        }
        catch (Exception e)
        {
            log($"sound inputs not listed: 0x{e.HResult:X8} {e.Message}");
            return [];
        }
        finally
        {
            Wasapi.Release(enumerator);
        }
    }

    public Task<IAudioCapture> Open(AudioInput input) => WasapiCapture.Open(input, log);
}

/// <summary>
/// Captures one input as it comes: WASAPI, shared mode, event driven, on a
/// thread of its own, at the device's own rate. The stream is raw where the
/// device has such a thing: no gain control, noise suppression or echo
/// cancellation, which would spoil a tape's signal.
/// </summary>
[SupportedOSPlatform("windows")]
internal sealed class WasapiCapture : IAudioCapture
{
    private const int AccessDenied = unchecked((int)0x80070005);
    // How long a device that has been pulled out may take to be marked so.
    private static readonly TimeSpan RemovalIsSettled = TimeSpan.FromMilliseconds(500);
    private static readonly TimeSpan LookEvery = TimeSpan.FromSeconds(1);
    // Some seconds of packets: enough for any hitch, and no more than that is kept for a server that has stalled.
    private const int PacketsKept = 500;

    private readonly AudioInput _input;
    private readonly Action<string> _log;
    private readonly AutoResetEvent _wake = new(false);
    private readonly Channel<float[]> _samples = Channel.CreateBounded<float[]>(
        new BoundedChannelOptions(PacketsKept) { FullMode = BoundedChannelFullMode.DropWrite, SingleWriter = true });
    private readonly TaskCompletionSource<IAudioCapture> _opened = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private readonly TaskCompletionSource<InputLoss> _lost = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private readonly Thread _thread;
    private volatile bool _isStopping;

    private WasapiCapture(AudioInput input, Action<string> log)
    {
        (_input, _log) = (input, log);
        _thread = new Thread(Run) { IsBackground = true, Name = "sound input", Priority = ThreadPriority.Highest };
        _thread.Start();
    }

    public static Task<IAudioCapture> Open(AudioInput input, Action<string> log) => new WasapiCapture(input, log)._opened.Task;

    public InputFormat Format { get; private set; }
    public ChannelReader<float[]> Samples => _samples.Reader;
    public Task<InputLoss> Lost => _lost.Task;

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
        try
        {
            Wasapi.JoinMultithreadedApartment();
            Wasapi.UseProAudioScheduling();
            enumerator = Wasapi.CreateEnumerator();
            Capture(enumerator);
        }
        catch (Exception e)
        {
            var sentence = e.HResult == AccessDenied
                ? $"Windows does not let Beebium use {_input.Name}. Allow desktop apps to use the microphone in Settings, Privacy & security, Microphone."
                : $"Beebium could not open {_input.Name}.";
            if (!_opened.TrySetException(new AudioInputException(sentence, e)))
            {
                _log($"sound input lost: 0x{e.HResult:X8} {e.Message}");
                _lost.TrySetResult(new InputLoss(FormatNow(enumerator!)));
            }
        }
        finally
        {
            _samples.Writer.TryComplete();
            Wasapi.Release(enumerator);
        }
    }

    private unsafe void Capture(IMMDeviceEnumerator enumerator)
    {
        IAudioCaptureClient? capture = null;
        var client = Wasapi.ActivateInput(enumerator, _input.Id);
        try
        {
            var isRaw = Wasapi.TryUseRawStream(client);
            var mix = Wasapi.MixFormat(client);
            Format = Taken(mix);
            // The device's own format is copied as it is, but for the channels beyond
            // two; one that is not float is made so by Windows, at the same rate.
            var channels = mix.IsFloat && mix.BitsPerSample == 32 ? mix.Channels : Format.Channels;
            var isConverted = channels != mix.Channels || !mix.IsFloat || mix.BitsPerSample != 32;
            var flags = Wasapi.EventCallback | Wasapi.NoPersist | (isConverted ? Wasapi.AutoConvertPcm | Wasapi.SrcDefaultQuality : 0);
            if (isConverted)
            {
                fixed (byte* format = OutputFormat.Float(Format.SampleRate, channels))
                {
                    client.Initialize(Wasapi.Shared, flags, 0, 0, (nint)format, 0);
                }
            }
            else
            {
                client.GetMixFormat(out var format);
                try
                {
                    client.Initialize(Wasapi.Shared, flags, 0, 0, format, 0);
                }
                finally
                {
                    Marshal.FreeCoTaskMem(format);
                }
            }
            client.SetEventHandle(_wake.SafeWaitHandle.DangerousGetHandle());
            capture = Wasapi.Service<IAudioCaptureClient>(client);
            client.Start();
            _log($"sound input: {mix}, {(isRaw ? "raw" : "no raw stream to be had")}");
            _opened.TrySetResult(this);
            while (!_isStopping)
            {
                // A lost device does not always wake its event: looking at it is what throws.
                _wake.WaitOne(LookEvery);
                for (capture.GetNextPacketSize(out var waiting); waiting > 0 && !_isStopping; capture.GetNextPacketSize(out waiting))
                {
                    capture.GetBuffer(out var data, out var frames, out var state, out _, out _);
                    var isSilent = (state & Wasapi.BufferSilent) != 0;
                    _samples.Writer.TryWrite(isSilent
                        ? new float[frames * Format.Channels]
                        : InputFormat.FirstChannels(new ReadOnlySpan<float>((void*)data, (int)frames * channels), channels, Format.Channels));
                    capture.ReleaseBuffer(frames);
                }
            }
            client.Stop();
        }
        finally
        {
            Wasapi.Release(capture);
            Wasapi.Release(client);
        }
    }

    /// <summary>What the device gives now, or null if it is no longer there.</summary>
    private InputFormat? FormatNow(IMMDeviceEnumerator enumerator)
    {
        try
        {
            for (var since = System.Diagnostics.Stopwatch.StartNew(); since.Elapsed < RemovalIsSettled; Thread.Sleep(50))
            {
                if (!Wasapi.IsActive(enumerator, _input.Id))
                {
                    return null;
                }
            }
            var client = Wasapi.ActivateInput(enumerator, _input.Id);
            try
            {
                return Taken(Wasapi.MixFormat(client));
            }
            finally
            {
                Wasapi.Release(client);
            }
        }
        catch (COMException)
        {
            return null;
        }
    }

    private static InputFormat Taken(OutputFormat mix) => new(mix.SampleRate, Math.Min(mix.Channels, 2));
}
