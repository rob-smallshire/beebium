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
using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Google.Protobuf;
using Grpc.Core;

namespace Beebium.Client.Storage;

/// <summary>
/// A sound input of this computer's played as the tape in the machine's deck
/// (client specification 9.0, Live input). It is captured here and streamed,
/// so it needs no file and any server will do.
/// </summary>
public sealed class LiveInput(MachineSession session, SessionDeck deck, IAudioInputs inputs, TimeProvider time, Action<string> log)
{
    private static readonly TimeSpan StarveIsJudgedEvery = TimeSpan.FromSeconds(1);

    private readonly Lock _meterLock = new();  // the samples come on another thread
    private LevelMeter _meter = new();
    private IAudioCapture? _capture;
    private bool _isStarting;

    /// <summary>The input has stopped being heard, by itself or refused by the server.</summary>
    public event Action<RowMessage>? Lost;
    /// <summary>It is heard, but not well.</summary>
    public event Action<RowMessage>? Starved;
    public event Action? Changed;

    /// <summary>The inputs there are now.</summary>
    public IReadOnlyList<AudioInput> Inputs => inputs.List();

    /// <summary>An input is being sent: its level is worth showing.</summary>
    public bool IsCapturing => _capture is not null;

    /// <summary>The bar and the held peak in decibels of full scale, and whether it is clipping.</summary>
    public (double Bar, double Peak, bool IsClipping) Level
    {
        get
        {
            lock (_meterLock)
            {
                return (_meter.Bar(Now), _meter.Peak(Now), _meter.IsClipping(Now));
            }
        }
    }

    private double Now => time.GetElapsedTime(0).TotalSeconds;

    /// <summary>Puts an input in the deck; it stays until it is ended, lost, or the connection ends.</summary>
    /// <returns>Why it could not be, or null.</returns>
    public async Task<RowMessage?> Start(AudioInput input)
    {
        if (session.Link is not { } link)
        {
            return new RowMessage("", $"Beebium could not reach the cassette deck to play {input.Name}.");
        }
        if (IsCapturing || _isStarting)
        {
            return null;
        }
        _isStarting = true;
        try
        {
            var capture = await inputs.Open(input);
            if (link.Ended.IsCancellationRequested)
            {
                capture.Dispose();
                return null;
            }
            (_capture, _meter) = (capture, new LevelMeter());
            log($"live input: {capture.Format}");
            _ = Run(link, input, capture);
            Changed?.Invoke();
            return null;
        }
        catch (AudioInputException e)
        {
            log($"live input not opened: 0x{e.InnerException?.HResult:X8} {e.InnerException?.Message}");
            return new RowMessage(e.Message, e.InnerException?.Message ?? "");
        }
        finally
        {
            _isStarting = false;
        }
    }

    /// <summary>Ends the stream; the deck lets the tape go once it has played what it holds.</summary>
    public void End() => Close();

    private async Task Run(SessionLink link, AudioInput input, IAudioCapture capture)
    {
        using var cancel = CancellationTokenSource.CreateLinkedTokenSource(link.Ended);
        RowMessage? failure = null;
        try
        {
            using var call = new CassetteService.CassetteServiceClient(link.Channel).StreamAudio(cancellationToken: cancel.Token);
            _ = Send(call.RequestStream, input, capture, cancel.Token);
            _ = WatchForStarving(capture, cancel.Token);
            if (await Task.WhenAny(call.ResponseAsync, capture.Lost) == capture.Lost)
            {
                // Before the capture is closed, which would end the stream in good order and play it out.
                await cancel.CancelAsync();
                failure = LossMessage(input, capture.Format, await capture.Lost);
            }
            var summary = await call.ResponseAsync;
            if (summary.Error.Length > 0)
            {
                failure ??= new RowMessage("", summary.Error, OffersEject: summary.Kind == CassetteErrorKind.DeckOccupied);
            }
        }
        catch (Exception e) when (e is RpcException or OperationCanceledException)
        {
            if (failure is null && !link.Ended.IsCancellationRequested)
            {
                log($"live input's stream ended: {e.Message}");
                failure = new RowMessage("The live input stopped reaching the cassette deck.", (e as RpcException)?.Status.Detail ?? "");
            }
        }
        await cancel.CancelAsync();
        if (_capture == capture)
        {
            Close();
        }
        if (failure is not null)
        {
            Lost?.Invoke(failure);
        }
    }

    private void Close()
    {
        var capture = _capture;
        _capture = null;
        capture?.Dispose();
        Changed?.Invoke();
    }

    private async Task Send(IClientStreamWriter<AudioInputChunk> stream, AudioInput input, IAudioCapture capture, CancellationToken cancel)
    {
        var format = capture.Format;
        try
        {
            await stream.WriteAsync(new AudioInputChunk
            {
                Format = new AudioInputFormat
                {
                    SampleRate = (uint)format.SampleRate,
                    SampleFormat = AudioSampleFormat.F32,
                    Channels = (uint)format.Channels,
                    Channel = format.Channels == 2 ? "left" : "",
                    DeviceName = input.Name,
                },
            }, cancel).ConfigureAwait(false);
            await foreach (var frames in capture.Samples.ReadAllAsync(cancel).ConfigureAwait(false))
            {
                lock (_meterLock)
                {
                    _meter.Take(frames, format.Channels, Now);
                }
                await stream.WriteAsync(new AudioInputChunk { Samples = ByteString.CopyFrom(MemoryMarshal.AsBytes(frames.AsSpan())) }, cancel).ConfigureAwait(false);
            }
            await stream.CompleteAsync().ConfigureAwait(false);
        }
        catch (Exception e) when (e is RpcException or OperationCanceledException or InvalidOperationException)
        {
            // The call has ended; its answer says why.
        }
    }

    private async Task WatchForStarving(IAudioCapture capture, CancellationToken cancel)
    {
        var detector = new LiveStarveDetector();
        while (!cancel.IsCancellationRequested && _capture == capture)
        {
            var status = deck.Status;
            var condition = DeckPanel.IsLive(status) ? detector.Feed(status.LiveOverruns, status.LiveUnderruns) : LiveStarve.None;
            if (condition != LiveStarve.None)
            {
                Starved?.Invoke(LiveStarveDetector.Message(condition, status.LiveOverruns, status.LiveUnderruns, capture.Format.SampleRate));
            }
            await Task.Delay(StarveIsJudgedEvery, time, cancel).ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing | ConfigureAwaitOptions.ContinueOnCapturedContext);
        }
    }

    private static RowMessage LossMessage(AudioInput input, InputFormat had, InputLoss loss) => loss.Now is { } now
        ? new("The input device changed while the live tape was playing; choose it again from Input Device.",
            $"{input.Name} gave {had}, and now gives {now}.")
        : new("The input device was disconnected while the live tape was playing.", input.Name);
}
