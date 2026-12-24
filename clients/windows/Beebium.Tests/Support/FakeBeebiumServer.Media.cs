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
using Grpc.Core;
using Microsoft.AspNetCore.Builder;

namespace Beebium.Tests.Support;

/// <summary>The sound, storage and indicator services.</summary>
internal sealed partial class FakeBeebiumServer
{
    private readonly Channel<AudioChunk> _audio = Channel.CreateUnbounded<AudioChunk>();

    public AudioFormat Audio { get; set; } = new();

    public void Push(AudioChunk chunk) => _audio.Writer.TryWrite(chunk);

    private static void MapMedia(WebApplication app)
    {
        app.MapGrpcService<FakeAudio>();
    }

    private sealed class FakeAudio(FakeBeebiumServer server) : AudioService.AudioServiceBase
    {
        public override Task<AudioFormat> GetAudioFormat(GetAudioFormatRequest request, ServerCallContext context) =>
            Task.FromResult(server.Audio);
        public override Task SubscribeAudio(SubscribeAudioRequest request, IServerStreamWriter<AudioChunk> responseStream, ServerCallContext context) =>
            Relay(server._audio.Reader, responseStream, context);
    }
}
