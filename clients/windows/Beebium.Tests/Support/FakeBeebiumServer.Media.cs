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
using System.Threading.Channels;
using Google.Protobuf;
using Grpc.Core;
using Microsoft.AspNetCore.Builder;

namespace Beebium.Tests.Support;

/// <summary>The sound, storage and indicator services.</summary>
internal sealed partial class FakeBeebiumServer
{
    private readonly Channel<AudioChunk> _audio = Channel.CreateUnbounded<AudioChunk>();

    public AudioFormat Audio { get; set; } = new();

    public void Push(AudioChunk chunk) => _audio.Writer.TryWrite(chunk);

    // Storage. A call's response is whatever the test has left for it.
    private readonly Channel<DiscEvent> _discEvents = Channel.CreateUnbounded<DiscEvent>();
    private readonly Channel<DeckStatus> _deck = Channel.CreateUnbounded<DeckStatus>();
    private readonly Channel<IndicatorUpdate> _indicators = Channel.CreateUnbounded<IndicatorUpdate>();

    public GetDriveStatusResponse Drives { get; set; } = new();
    public InsertDiscResponse InsertDisc { get; set; } = new() { Success = true };
    public EjectDiscResponse EjectDisc { get; set; } = new() { Accepted = true };
    public InsertTapeResponse InsertTape { get; set; } = new() { Success = true };
    public CassetteResponse DeckAnswer { get; set; } = new() { Success = true };
    public ConcurrentQueue<AudioInputChunk> LiveChunks { get; } = new();
    public StreamAudioSummary? LiveRefusal { get; set; }
    /// <summary>How the live stream ended, once it has.</summary>
    public volatile string LiveEnd = "";
    public TapeSignalMap SignalMap { get; set; } = new();
    public ListLibraryResponse Library { get; } = new();
    public ListIndicatorsResponse Indicators { get; } = new();
    public ListExtensionsResponse Extensions { get; } = new();

    /// <summary>The storage requests received, in order, by message name and content.</summary>
    public ConcurrentQueue<string> Requests { get; } = new();

    public void Push(DiscEvent e) => _discEvents.Writer.TryWrite(e);
    public void Push(DeckStatus status) => _deck.Writer.TryWrite(status);
    public void Push(IndicatorUpdate update) => _indicators.Writer.TryWrite(update);

    /// <summary>The same as <see cref="Requests"/>, as they came.</summary>
    public ConcurrentQueue<IMessage> Asked { get; } = [];

    private Task<T> Answer<T>(IMessage request, T response)
    {
        Requests.Enqueue($"{request.Descriptor.Name} {request}");
        Asked.Enqueue(request);
        return Task.FromResult(response);
    }

    private static void MapMedia(WebApplication app)
    {
        app.MapGrpcService<FakeAudio>();
        app.MapGrpcService<FakeDiscs>();
        app.MapGrpcService<FakeCassette>();
        app.MapGrpcService<FakeLibrary>();
        app.MapGrpcService<FakeIndicators>();
        app.MapGrpcService<FakePeripherals>();
    }

    private sealed class FakeAudio(FakeBeebiumServer server) : AudioService.AudioServiceBase
    {
        public override Task<AudioFormat> GetAudioFormat(GetAudioFormatRequest request, ServerCallContext context) =>
            Task.FromResult(server.Audio);
        public override Task SubscribeAudio(SubscribeAudioRequest request, IServerStreamWriter<AudioChunk> responseStream, ServerCallContext context) =>
            Relay(server._audio.Reader, responseStream, context);
    }

    private sealed class FakeDiscs(FakeBeebiumServer server) : DiscService.DiscServiceBase
    {
        public override Task<GetDriveStatusResponse> GetDriveStatus(GetDriveStatusRequest request, ServerCallContext context) =>
            Task.FromResult(server.Drives);
        public override Task SubscribeDiscEvents(SubscribeDiscEventsRequest request, IServerStreamWriter<DiscEvent> responseStream, ServerCallContext context) =>
            Relay(server._discEvents.Reader, responseStream, context);
        public override Task<InsertDiscResponse> InsertDisc(InsertDiscRequest request, ServerCallContext context) =>
            server.Answer(request, server.InsertDisc);
        public override Task<EjectDiscResponse> EjectDisc(EjectDiscRequest request, ServerCallContext context) =>
            server.Answer(request, server.EjectDisc);
        public override Task<CancelEjectResponse> CancelEject(CancelEjectRequest request, ServerCallContext context) =>
            server.Answer(request, new CancelEjectResponse { Cancelled = true });
        public override Task<ListBlankDiscsResponse> ListBlankDiscs(ListBlankDiscsRequest request, ServerCallContext context) =>
            Task.FromResult(new ListBlankDiscsResponse { Discs = { new BlankDisc { Label = "DFS 200K", Filename = "DFS 200K.ssd", Kind = "floppy" } } });
        public override Task<CreateDiscResponse> CreateDisc(CreateDiscRequest request, ServerCallContext context) =>
            server.Answer(request, new CreateDiscResponse { Success = true, CreatedPath = request.DestinationPath });
        public override Task<SaveDiscCopyResponse> SaveDiscCopy(SaveDiscCopyRequest request, ServerCallContext context) =>
            server.Answer(request, new SaveDiscCopyResponse { Success = true, CreatedPath = request.DestinationPath });
        public override Task<RestoreOriginalDiscResponse> RestoreOriginalDisc(RestoreOriginalDiscRequest request, ServerCallContext context) =>
            server.Answer(request, new RestoreOriginalDiscResponse { Success = true });
    }

    private sealed class FakeCassette(FakeBeebiumServer server) : CassetteService.CassetteServiceBase
    {
        public override Task SubscribeDeckStatus(SubscribeDeckStatusRequest request, IServerStreamWriter<DeckStatus> responseStream, ServerCallContext context) =>
            Relay(server._deck.Reader, responseStream, context);
        public override Task<InsertTapeResponse> InsertTape(InsertTapeRequest request, ServerCallContext context) =>
            server.Answer(request, server.InsertTape);
        public override Task<ListBlankTapesResponse> ListBlankTapes(ListBlankTapesRequest request, ServerCallContext context) =>
            Task.FromResult(new ListBlankTapesResponse { Tapes = { new BlankTape { Label = "C30", Filename = "C30.uef" } } });
        public override Task<TapeSignalMap> GetTapeSignalMap(GetTapeSignalMapRequest request, ServerCallContext context) =>
            server.Answer(request, server.SignalMap);
        public override async Task<StreamAudioSummary> StreamAudio(IAsyncStreamReader<AudioInputChunk> requestStream, ServerCallContext context)
        {
            try
            {
                while (await requestStream.MoveNext())
                {
                    server.LiveChunks.Enqueue(requestStream.Current);
                    if (server.LiveRefusal is { } refusal)
                    {
                        return refusal;
                    }
                }
                server.LiveEnd = "completed";
            }
            catch (Exception e) when (e is IOException or OperationCanceledException)
            {
                server.LiveEnd = "cancelled";
            }
            return new StreamAudioSummary();
        }
        public override Task<CassetteResponse> EjectTape(EjectTapeRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<CassetteResponse> Play(PlayRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<CassetteResponse> Stop(StopRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<CassetteResponse> Record(RecordRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<CassetteResponse> Rewind(RewindRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<CassetteResponse> FastForward(FastForwardRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<CassetteResponse> Seek(SeekRequest request, ServerCallContext context) => server.Answer(request, server.DeckAnswer);
        public override Task<SeekToAppendPointResponse> SeekToAppendPoint(SeekToAppendPointRequest request, ServerCallContext context) =>
            server.Answer(request, new SeekToAppendPointResponse { Success = true });
    }

    private sealed class FakeLibrary(FakeBeebiumServer server) : LibraryService.LibraryServiceBase
    {
        public override Task<ListLibraryResponse> ListLibrary(ListLibraryRequest request, ServerCallContext context) =>
            Task.FromResult(new ListLibraryResponse { Items = { server.Library.Items.Where(i => i.Kind == request.Kind) } });
    }

    private sealed class FakeIndicators(FakeBeebiumServer server) : IndicatorService.IndicatorServiceBase
    {
        public override Task<ListIndicatorsResponse> ListIndicators(ListIndicatorsRequest request, ServerCallContext context) =>
            Task.FromResult(server.Indicators);
        public override Task Subscribe(SubscribeIndicatorsRequest request, IServerStreamWriter<IndicatorUpdate> responseStream, ServerCallContext context) =>
            Relay(server._indicators.Reader, responseStream, context);
    }

    private sealed class FakePeripherals(FakeBeebiumServer server) : PeripheralExtensionService.PeripheralExtensionServiceBase
    {
        public override Task<ListExtensionsResponse> ListExtensions(ListExtensionsRequest request, ServerCallContext context) =>
            Task.FromResult(server.Extensions);
    }
}
