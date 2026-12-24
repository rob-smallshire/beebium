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
using System.Collections.Concurrent;
using Grpc.Core;
using Microsoft.AspNetCore.Builder;

namespace Beebium.Tests.Support;

/// <summary>The services behind the sidebar's modes.</summary>
internal sealed partial class FakeBeebiumServer
{
    private readonly Channel<SidewaysEvent> _sideways = Channel.CreateUnbounded<SidewaysEvent>();

    /// <summary>The sidebar's streams open now, by service.</summary>
    public int SidewaysSubscribers;

    public GetSlotStatusResponse Slots { get; } = new();
    public GetOsRomResponse? OsRom { get; set; }

    public void Push(SidewaysEvent e) => _sideways.Writer.TryWrite(e);

    /// <summary>The views of the one extension there is, "ext-1".</summary>
    public Channel<View> Views { get; } = Channel.CreateUnbounded<View>();
    public int ViewSubscribers;
    /// <summary>How the views end once <see cref="Views"/> is complete.</summary>
    public Status ViewsEnd { get; set; } = Status.DefaultSuccess;
    public Channel<SerialStatus> Serial { get; } = Channel.CreateUnbounded<SerialStatus>();
    public Channel<TypingStatus> Typing { get; } = Channel.CreateUnbounded<TypingStatus>();
    public ScreenHold Held { get; set; } = new();
    /// <summary>What the screen reads as; null when the hold it is read from has gone.</summary>
    public ScreenText? ScreenText { get; set; } = new();
    public ListTransportsResponse Transports { get; } = new();
    public ListControllersResponse Controllers { get; } = new();
    public string? ControlsRefusal { get; set; }
    public ListPointersResponse Pointers { get; } = new();
    public Channel<PointerStatus> PointerStatuses { get; } = Channel.CreateUnbounded<PointerStatus>();
    /// <summary>Every pointer event, in order.</summary>
    public ConcurrentQueue<PointerEvent> PointerEvents { get; } = [];

    private static void MapShell(WebApplication app)
    {
        app.MapGrpcService<FakeSideways>();
        app.MapGrpcService<FakeExtensionUi>();
        app.MapGrpcService<FakeSerial>();
        app.MapGrpcService<FakeTransports>();
        app.MapGrpcService<FakePointers>();
        app.MapGrpcService<FakeControllers>();
    }

    private sealed class FakeControllers(FakeBeebiumServer server) : ControllerService.ControllerServiceBase
    {
        public override Task<ListControllersResponse> ListControllers(ListControllersRequest request, ServerCallContext context) => Task.FromResult(server.Controllers);

        public override Task<SetControlsResponse> SetControls(SetControlsRequest request, ServerCallContext context)
        {
            var answer = server.Answer(request, new SetControlsResponse());
            return server.ControlsRefusal is { } refusal ? throw new RpcException(new Status(StatusCode.InvalidArgument, refusal)) : answer;
        }
    }

    private sealed class FakePointers(FakeBeebiumServer server) : PointerService.PointerServiceBase
    {
        public override Task<ListPointersResponse> ListPointers(ListPointersRequest request, ServerCallContext context) => Task.FromResult(server.Pointers);

        public override async Task<StreamPointerResponse> StreamPointer(IAsyncStreamReader<PointerEvent> requestStream, ServerCallContext context)
        {
            await foreach (var e in requestStream.ReadAllAsync(context.CancellationToken))
            {
                server.PointerEvents.Enqueue(e);
            }
            return new();
        }

        public override Task WatchPointerStatus(WatchPointerStatusRequest request, IServerStreamWriter<PointerStatus> responseStream, ServerCallContext context) =>
            Relay(server.PointerStatuses.Reader, responseStream, context);
    }

    private sealed class FakeExtensionUi(FakeBeebiumServer server) : ExtensionUiService.ExtensionUiServiceBase
    {
        public override async Task SubscribeView(SubscribeViewRequest request, IServerStreamWriter<View> responseStream, ServerCallContext context)
        {
            if (request.ExtensionId != "ext-1")
            {
                throw new RpcException(new Status(StatusCode.NotFound, "no such extension"));
            }
            Interlocked.Increment(ref server.ViewSubscribers);
            await Relay(server.Views.Reader, responseStream, context);
            Interlocked.Decrement(ref server.ViewSubscribers);
            if (server.ViewsEnd.StatusCode != StatusCode.OK)
            {
                throw new RpcException(server.ViewsEnd);
            }
        }

        public override Task<DispatchResponse> Dispatch(DispatchRequest request, ServerCallContext context) =>
            server.Answer(request, request.ViewRevision == 7 ? new DispatchResponse { Accepted = true } : new DispatchResponse { Error = "The view has changed." });
    }

    private sealed class FakeSerial(FakeBeebiumServer server) : SerialService.SerialServiceBase
    {
        public override Task WatchSerialStatus(WatchSerialStatusRequest request, IServerStreamWriter<SerialStatus> responseStream, ServerCallContext context) =>
            Relay(server.Serial.Reader, responseStream, context);
    }

    private sealed class FakeTransports(FakeBeebiumServer server) : EconetTransportService.EconetTransportServiceBase
    {
        public override Task<ListTransportsResponse> ListTransports(ListTransportsRequest request, ServerCallContext context) => Task.FromResult(server.Transports);
    }

    private sealed class FakeSideways(FakeBeebiumServer server) : SidewaysService.SidewaysServiceBase
    {
        public override Task<GetSlotStatusResponse> GetSlotStatus(GetSlotStatusRequest request, ServerCallContext context) => Task.FromResult(server.Slots);

        public override Task<GetOsRomResponse> GetOsRom(GetOsRomRequest request, ServerCallContext context) =>
            server.OsRom is { } rom ? Task.FromResult(rom) : throw new RpcException(new Status(StatusCode.FailedPrecondition, "never told"));

        public override Task<SetSlotProtectionResponse> SetSlotProtection(SetSlotProtectionRequest request, ServerCallContext context)
        {
            var group = server.Slots.ProtectionGroups.FirstOrDefault(g => g.Id == request.GroupId);
            if (group is null)
            {
                return server.Answer(request, new SetSlotProtectionResponse { Error = "There is no such switch." });
            }
            _ = request.Kind == SidewaysProtectionKind.Hide ? group.Hidden = request.Engaged : group.WriteProtected = request.Engaged;
            return server.Answer(request, new SetSlotProtectionResponse { Success = true, Engaged = request.Engaged });
        }

        public override async Task SubscribeEvents(SubscribeEventsRequest request, IServerStreamWriter<SidewaysEvent> responseStream, ServerCallContext context)
        {
            Assert.True(request.MonitorHeaderChanges);
            Interlocked.Increment(ref server.SidewaysSubscribers);
            await Relay(server._sideways.Reader, responseStream, context);
            Interlocked.Decrement(ref server.SidewaysSubscribers);
        }
    }
}
