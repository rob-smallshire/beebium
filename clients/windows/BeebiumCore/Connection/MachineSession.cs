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
using Beebium.Client.Application;
using Beebium.Client.Keyboard;
using Beebium.Client.Servers;
using Grpc.Core;
using Grpc.Net.Client;

namespace Beebium.Client.Connection;

/// <summary>A connection, for the parts of a window that have calls and streams of their own.</summary>
/// <param name="Ended">Cancelled when the connection is given up.</param>
public sealed record SessionLink(GrpcChannel Channel, CancellationToken Ended);

/// <summary>
/// One window's connection to one server: the channel, the handshake and the
/// streams. Used from the UI thread, whose synchronisation context brings
/// every event back to it; frames alone arrive on another thread, through
/// the mailbox.
/// </summary>
/// <param name="hostFingerprint">This host's, to tell whether the server shares it.</param>
/// <param name="protocolFingerprint">The wire contract this client was built from.</param>
/// <param name="log">Takes a line for the log, on any thread.</param>
public sealed class MachineSession(string hostFingerprint, string protocolFingerprint, Action<string> log)
{
    private static readonly TimeSpan HandshakeTimeout = TimeSpan.FromSeconds(5);
    private static readonly TimeSpan LivenessTick = TimeSpan.FromMilliseconds(250);

    private readonly FramePool _framePool = new();
    private CancellationTokenSource? _connection;
    private GrpcChannel? _channel;
    private KeySender? _keys;
    private LivenessTracker _liveness = new();

    /// <summary>Handshake done; the identity and key table are known.</summary>
    public event Action? Connected;
    public event Action<ConnectionFailure>? ConnectionFailed;
    public event Action? LivenessChanged;
    /// <summary>The machine was named, described or renamed.</summary>
    public event Action? IdentityChanged;
    /// <summary>The guest's readiness for input, from every status event.</summary>
    public event Action<bool>? GuestReadyReported;

    /// <summary>Whether a machine not yet saved would lose what it has written, from every status event.</summary>
    public event Action<bool>? UnsavedChangesReported;

    public FrameMailbox Frames { get; } = new();

    /// <summary>The connection while there is one: set before <see cref="Connected"/> is raised.</summary>
    public SessionLink? Link { get; private set; }

    public Endpoint? Endpoint { get; private set; }
    public bool IsConnected { get; private set; }
    public Liveness Liveness => _liveness.State;
    /// <summary>What the server said of itself on connecting.</summary>
    public SystemInfo Info { get; private set; } = new();
    /// <summary>What to say of the server's version (client specification 4.2a), while connected to one of another than this app's.</summary>
    public string VersionNotice => IsConnected ? ServerVersion.Notice(Info.ServerVersion, AppVersion.Number) : "";
    public MachineIdentity Identity { get; private set; } = new();
    public BbcKeyTable KeyTable { get; private set; } = BbcKeyTable.Empty;

    /// <summary>
    /// Whether the server is on this host, so that paths may be exchanged
    /// with it (client specification 3.2). False unless known, and whenever
    /// disconnected.
    /// </summary>
    public bool IsServerLocal { get; private set; }

    /// <summary>What to call the machine: its own name, else its address.</summary>
    public string DisplayName => Identity.Name.Length > 0 ? Identity.Name : Endpoint?.ToString() ?? "the machine";

    /// <summary>Connects, ending any connection there was. The outcome is an event.</summary>
    public async Task Connect(Endpoint endpoint)
    {
        Disconnect();
        Endpoint = endpoint;
        _liveness = new LivenessTracker();
        var connection = _connection = new CancellationTokenSource();
        var channel = _channel = GrpcChannel.ForAddress($"http://{endpoint}", new GrpcChannelOptions
        {
            MaxReceiveMessageSize = null,  // frames
        });
        try
        {
            await Handshake(channel, connection.Token);
        }
        catch (RpcException e)
        {
            if (!connection.IsCancellationRequested)
            {
                Fail(ConnectionFailure.From(e, endpoint));
            }
        }
    }

    /// <summary>Connects again to the same place.</summary>
    public Task Reconnect() => Endpoint is { } endpoint ? Connect(endpoint) : Task.CompletedTask;

    /// <summary>
    /// Ends the connection at once as far as the caller can tell. Keys
    /// already sent are still delivered, behind its back, before the channel
    /// goes. Liveness keeps its last value until the next connection.
    /// </summary>
    public void Disconnect()
    {
        IsConnected = false;
        IsServerLocal = false;
        Link = null;
        KeyTable = BbcKeyTable.Empty;
        _connection?.Cancel();
        var (channel, keys) = (_channel, _keys);
        (_connection, _channel, _keys) = (null, null, null);
        if (channel is not null)
        {
            _ = Task.Run(async () =>
            {
                await (keys?.Finish() ?? Task.CompletedTask).ConfigureAwait(false);
                channel.Dispose();
            });
        }
    }

    public void Send(IReadOnlyList<WireEvent> events) => _keys?.Send(events);

    private async Task Handshake(GrpcChannel channel, CancellationToken cancel)
    {
        CallOptions Options() => new(deadline: DateTime.UtcNow + HandshakeTimeout, cancellationToken: cancel);

        var info = await new SystemService.SystemServiceClient(channel).GetSystemInfoAsync(new GetSystemInfoRequest(), Options());
        cancel.ThrowIfCancelledAsRpc();
        log($"connected to {Endpoint}: {info.Identity} server protocol {info.ProtocolFingerprint}");
        if (ConnectionFailure.FromProtocol(info, protocolFingerprint) is { } mismatch)
        {
            Fail(mismatch);
            return;
        }
        var video = await new VideoService.VideoServiceClient(channel).GetConfigAsync(new GetConfigRequest(), Options());
        var keyboard = new KeyboardService.KeyboardServiceClient(channel);
        var catalogue = await keyboard.GetAllKeyMappingsAsync(new GetAllKeyMappingsRequest(), Options());
        cancel.ThrowIfCancelledAsRpc();
        log($"video {video.Width}x{video.Height} at {video.FramerateHz} Hz, {catalogue.Mappings.Count} keys");

        Info = info;
        Identity = info.Identity ?? new MachineIdentity();
        KeyTable = BbcKeyTable.FromProto(catalogue);
        IsServerLocal = HostIdentity.IsSameHost(info.HostFingerprint, hostFingerprint);
        IsConnected = true;
        Link = new SessionLink(channel, cancel);
        _keys = new KeySender(keyboard, log);
        log(IsServerLocal ? "the server is on this host" : "the server is on another host");
        Connected?.Invoke();

        // The status stream is the connection's liveness; the frames are not.
        _ = WatchStatus(channel, cancel);
        _ = TickLiveness(cancel);
        _ = Task.Run(() => ReceiveFrames(channel, cancel), cancel);
    }

    private void Fail(ConnectionFailure failure)
    {
        log($"connection to {Endpoint} failed: {failure}");
        Disconnect();
        ConnectionFailed?.Invoke(failure);
    }

    private async Task WatchStatus(GrpcChannel channel, CancellationToken cancel)
    {
        var liveness = _liveness;
        var end = "completed";
        try
        {
            using var call = new SystemService.SystemServiceClient(channel).WatchServerStatus(new WatchServerStatusRequest(), cancellationToken: cancel);
            while (await call.ResponseStream.MoveNext(cancel))
            {
                if (cancel.IsCancellationRequested)
                {
                    return;
                }
                OnStatus(call.ResponseStream.Current);
            }
        }
        catch (RpcException e)
        {
            end = e.Status.ToString();
        }
        catch (OperationCanceledException)
        {
        }
        if (cancel.IsCancellationRequested)
        {
            return;  // ended by us: nothing was lost
        }
        log($"status stream ended: {end}");
        Update(liveness.OnStreamEnd);
    }

    private void OnStatus(ServerStatusEvent status)
    {
        Update(() => _liveness.OnEvent(Now, status.Status == ServerStatusType.ServerStatusShuttingDown));
        // READY has it as the stream begins: a change since GetSystemInfo is told nowhere else.
        if (status.Status is ServerStatusType.ServerStatusReady or ServerStatusType.ServerStatusIdentityChanged && status.Identity is { } identity)
        {
            TakeIdentity(identity);
        }
        GuestReadyReported?.Invoke(status.GuestReady);
        UnsavedChangesReported?.Invoke(status.TemplateMediaWritten);
    }

    /// <summary>The machine's identity now, from an event or the answer to a call that changed it.</summary>
    internal void TakeIdentity(MachineIdentity identity)
    {
        Identity = identity;
        IdentityChanged?.Invoke();
    }

    private async Task TickLiveness(CancellationToken cancel)
    {
        while (!cancel.IsCancellationRequested)
        {
            Update(() => _liveness.OnTick(Now));
            await Task.Delay(LivenessTick, CancellationToken.None);
        }
    }

    private void Update(Action change)
    {
        var before = _liveness.State;
        change();
        if (_liveness.State != before)
        {
            log($"liveness: {before} to {_liveness.State}");
            LivenessChanged?.Invoke();
        }
    }

    private static TimeSpan Now => Stopwatch.GetElapsedTime(0);

    private async Task ReceiveFrames(GrpcChannel channel, CancellationToken cancel)
    {
        try
        {
            using var call = VideoFrameStream.Subscribe(channel.CreateCallInvoker(), _framePool, cancel);
            while (await call.ResponseStream.MoveNext(cancel).ConfigureAwait(false))
            {
                if (call.ResponseStream.Current.Frame is { } frame)
                {
                    Frames.Publish(frame);
                }
                else
                {
                    log("a malformed video frame was skipped");
                }
            }
        }
        catch (RpcException e) when (!cancel.IsCancellationRequested)
        {
            log($"video stream ended: {e.Status}");
        }
        catch (Exception e) when (cancel.IsCancellationRequested && e is RpcException or OperationCanceledException)
        {
        }
    }
}

internal static class CancellationExtensions
{
    /// <summary>An abandoned handshake ends the way one of its calls would.</summary>
    public static void ThrowIfCancelledAsRpc(this CancellationToken cancel)
    {
        if (cancel.IsCancellationRequested)
        {
            throw new RpcException(new Status(StatusCode.Cancelled, "abandoned"));
        }
    }
}
