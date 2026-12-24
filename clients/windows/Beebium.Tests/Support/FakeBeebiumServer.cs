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

using System.Collections.Concurrent;
using System.Net;
using System.Threading.Channels;
using Beebium.Client.Connection;
using Google.Protobuf;
using Grpc.Core;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Hosting.Server;
using Microsoft.AspNetCore.Hosting.Server.Features;
using Microsoft.AspNetCore.Server.Kestrel.Core;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;

namespace Beebium.Tests.Support;

/// <summary>
/// An in-process stand-in for a Beebium server: the services a machine
/// window uses, over real gRPC on a loopback port, with status and frame
/// streams the test writes message by message.
/// </summary>
internal sealed partial class FakeBeebiumServer : IAsyncDisposable
{
    private readonly WebApplication _app;

    public const string Fingerprint = "the-protocol";
    public const string HostFingerprint = "this-host";

    public SystemInfo Info { get; } = new()
    {
        ProtocolFingerprint = Fingerprint,
        HostFingerprint = HostFingerprint,
        ExecutablePath = "/opt/beebium/bin/beebium-server",
        Identity = new MachineIdentity { Uuid = "u-1", Name = "Model B #1", ModelName = "BBC Model B" },
    };

    /// <summary>The keyboard calls received, in order: "down 65", "up 65", "break down", "break up".</summary>
    public ConcurrentQueue<string> Keys { get; } = new();
    public bool GuestCapsLockIsOn { get; set; }
    public TimeSpan KeyCallTakes { get; set; }
    public int StatusSubscribers;

    private Channel<ServerStatusEvent> _status = Channel.CreateUnbounded<ServerStatusEvent>();
    private readonly Channel<Frame> _frames = Channel.CreateUnbounded<Frame>();

    public Endpoint Endpoint { get; }

    private FakeBeebiumServer(int port)
    {
        var builder = WebApplication.CreateSlimBuilder();
        builder.Logging.ClearProviders();
        builder.WebHost.ConfigureKestrel(k => k.Listen(IPAddress.Loopback, port, o => o.Protocols = HttpProtocols.Http2));
        builder.Services.AddGrpc();
        builder.Services.AddSingleton(this);
        _app = builder.Build();
        _app.MapGrpcService<FakeSystem>();
        _app.MapGrpcService<FakeVideo>();
        _app.MapGrpcService<FakeKeyboard>();
        _app.MapGrpcService<FakeDebugger>();
        _app.MapGrpcService<FakeEconet>();
        MapMedia(_app);
        MapShell(_app);
        _app.Start();
        var address = _app.Services.GetRequiredService<IServer>().Features.Get<IServerAddressesFeature>()!.Addresses.Single();
        Endpoint = new Endpoint("127.0.0.1", new Uri(address).Port);
    }

    /// <summary>Starts on a free port, or on one a stopped server left.</summary>
    public static FakeBeebiumServer Start(int port = 0) => new(port);

    public void Push(ServerStatusEvent status) => _status.Writer.TryWrite(status);
    public void Push(ServerStatusType status) => Push(new ServerStatusEvent { Status = status });
    public void Push(Frame frame) => _frames.Writer.TryWrite(frame);

    /// <summary>Ends the status stream, as a server's end does.</summary>
    public void EndStatus()
    {
        var ended = _status;
        _status = Channel.CreateUnbounded<ServerStatusEvent>();
        ended.Writer.Complete();
    }

    public async ValueTask DisposeAsync()
    {
        using var now = new CancellationTokenSource();
        await now.CancelAsync();
        await _app.StopAsync(now.Token);
        await _app.DisposeAsync();
    }

    private static async Task Relay<T>(ChannelReader<T> from, IServerStreamWriter<T> to, ServerCallContext context)
    {
        try
        {
            await foreach (var message in from.ReadAllAsync(context.CancellationToken))
            {
                await to.WriteAsync(message);
            }
        }
        catch (OperationCanceledException)
        {
        }
    }

    private sealed partial class FakeSystem(FakeBeebiumServer server) : SystemService.SystemServiceBase
    {
        public override Task<SystemInfo> GetSystemInfo(GetSystemInfoRequest request, ServerCallContext context) =>
            Task.FromResult(server.Info);

        public override async Task WatchServerStatus(WatchServerStatusRequest request, IServerStreamWriter<ServerStatusEvent> responseStream, ServerCallContext context)
        {
            var events = server._status.Reader;
            Interlocked.Increment(ref server.StatusSubscribers);
            Interlocked.Increment(ref server._liveStreams);
            await Relay(events, responseStream, context);
            Interlocked.Decrement(ref server._liveStreams);
        }
    }

    private sealed class FakeVideo(FakeBeebiumServer server) : VideoService.VideoServiceBase
    {
        public override Task<VideoConfig> GetConfig(GetConfigRequest request, ServerCallContext context) =>
            Task.FromResult(new VideoConfig { Width = 640, Height = 256, FramerateHz = 50 });

        public override Task SubscribeFrames(SubscribeFramesRequest request, IServerStreamWriter<Frame> responseStream, ServerCallContext context) =>
            Relay(server._frames.Reader, responseStream, context);

        public override Task<ScreenHold> HoldScreen(HoldScreenRequest request, ServerCallContext context) => server.Answer(request, server.Held);

        public override Task<ReleaseScreenResponse> ReleaseScreen(ReleaseScreenRequest request, ServerCallContext context) => server.Answer(request, new ReleaseScreenResponse());

        public override Task<ScreenText> GetScreenText(GetScreenTextRequest request, ServerCallContext context) => server.ScreenText is { } text
            ? server.Answer(request, text) : throw new RpcException(new Status(StatusCode.NotFound, "no such hold"));
    }

    private sealed class FakeKeyboard(FakeBeebiumServer server) : KeyboardService.KeyboardServiceBase
    {
        private async Task<T> Record<T>(string call, T response)
        {
            await Task.Delay(server.KeyCallTakes);
            server.Keys.Enqueue(call);
            return response;
        }

        public override Task<KeyResponse> KeyDown(KeyRequest request, ServerCallContext context) =>
            Record($"down {request.IkNumber}", new KeyResponse { Accepted = true });
        public override Task<KeyResponse> KeyUp(KeyRequest request, ServerCallContext context) =>
            Record($"up {request.IkNumber}", new KeyResponse { Accepted = true });
        public override Task<BreakDownResponse> BreakDown(BreakDownRequest request, ServerCallContext context) =>
            Record("break down", new BreakDownResponse());
        public override Task<BreakUpResponse> BreakUp(BreakUpRequest request, ServerCallContext context) =>
            Record("break up", new BreakUpResponse());
        public override Task<TypeQuicklyResponse> TypeQuickly(TypeQuicklyRequest request, ServerCallContext context) => server.Answer(request,
            request.Text.Contains('\u2603') ? new TypeQuicklyResponse { Error = "The BBC has no snowman." } : new TypeQuicklyResponse { Accepted = true, PendingCharacters = (uint)request.Text.Length });
        public override Task<ClearTypingResponse> ClearTyping(ClearTypingRequest request, ServerCallContext context)
        {
            server.Typing.Writer.TryWrite(new() { Idle = true });
            return server.Answer(request, new ClearTypingResponse());
        }
        public override Task WatchTypingStatus(WatchTypingStatusRequest request, IServerStreamWriter<TypingStatus> responseStream, ServerCallContext context) =>
            Relay(server.Typing.Reader, responseStream, context);
        public override Task<LockKeyState> GetLockState(GetLockStateRequest request, ServerCallContext context) =>
            Task.FromResult(new LockKeyState { CapsLockOn = server.GuestCapsLockIsOn });
        public override Task<AllKeyMappingsResponse> GetAllKeyMappings(GetAllKeyMappingsRequest request, ServerCallContext context) =>
            Task.FromResult(new AllKeyMappingsResponse
            {
                Mappings = { new KeyMappingEntry { Character = "a", IkNumber = 65, Name = "a" } },
            });
    }

    /// <summary>A frame of one colour, valid unless <paramref name="missingBytes"/>.</summary>
    public static Frame MakeFrame(ulong number, uint width = 4, uint height = 2, int missingBytes = 0) => new()
    {
        FrameNumber = number,
        Width = width,
        Height = height,
        DisplayWidth = width,
        DisplayHeight = height,
        FieldOrder = FieldOrder.EvenFirst,
        Regions = { new DisplayRegion { StartLine = 0, EndLine = height, PixelWidth = width } },
        Pixels = ByteString.CopyFrom(Enumerable.Repeat((byte)number, (int)(width * height * 4) - missingBytes).ToArray()),
    };
}
