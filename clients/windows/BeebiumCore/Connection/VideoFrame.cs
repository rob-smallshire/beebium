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

using System.Buffers;
using System.Collections.Concurrent;
using Google.Protobuf;
using Grpc.Core;

namespace Beebium.Client.Connection;

/// <summary>Frame buffers of the size in use, handed round rather than allocated 50 times a second.</summary>
public sealed class FramePool
{
    private readonly ConcurrentBag<byte[]> _free = [];

    /// <summary>A buffer of exactly <paramref name="length"/> bytes; the frame's size changes only with the mode.</summary>
    public byte[] Rent(int length)
    {
        while (_free.TryTake(out var buffer))
        {
            if (buffer.Length == length)
            {
                return buffer;
            }
        }
        return new byte[length];
    }

    public void Return(byte[] buffer) => _free.Add(buffer);
}

/// <summary>
/// One video frame. Its pixels, BGRA32 rows from the top, are the pool's:
/// whoever holds the frame disposes it once they are copied.
/// </summary>
public sealed class VideoFrame(Frame header, byte[] pixels, FramePool pool) : IDisposable
{
    private byte[]? _pixels = pixels;

    /// <summary>The wire message without its pixels.</summary>
    public Frame Header { get; } = header;

    public byte[] Pixels => _pixels ?? throw new ObjectDisposedException(nameof(VideoFrame));

    public void Dispose()
    {
        if (Interlocked.Exchange(ref _pixels, null) is { } buffer)
        {
            pool.Return(buffer);
        }
    }

    /// <summary>A frame that came within another message; null as for <see cref="Decode"/>.</summary>
    public static VideoFrame? From(Frame frame)
    {
        var header = frame.Clone();
        header.Pixels = ByteString.Empty;
        return frame.Pixels.Length > 0 && frame.Pixels.Length == (long)frame.Width * frame.Height * 4
            ? new VideoFrame(header, frame.Pixels.ToByteArray(), new FramePool()) : null;
    }

    /// <summary>
    /// A frame from its wire bytes, the pixels copied straight into a pooled
    /// buffer and the rest parsed by the generated code. Null for a frame
    /// with no area or the wrong number of pixels, which is never drawn.
    /// </summary>
    public static VideoFrame? Decode(ReadOnlySequence<byte> wire, FramePool pool)
    {
        var pixels = ReadOnlySequence<byte>.Empty;
        var header = new ArrayBufferWriter<byte>();
        var reader = new SequenceReader<byte>(wire);
        while (!reader.End)
        {
            var field = reader.Position;
            var tag = ReadVarint(ref reader);
            var length = WireFormat.GetTagWireType((uint)tag) switch
            {
                WireFormat.WireType.Varint => ReadVarint(ref reader) * 0,
                WireFormat.WireType.Fixed64 => 8UL,
                WireFormat.WireType.Fixed32 => 4UL,
                WireFormat.WireType.LengthDelimited => ReadVarint(ref reader),
                _ => throw new InvalidDataException("A video frame has a field of an unknown kind."),
            };
            if (length > (ulong)reader.Remaining)
            {
                throw new InvalidDataException("A video frame is cut short.");
            }
            if (WireFormat.GetTagFieldNumber((uint)tag) == Frame.PixelsFieldNumber)
            {
                pixels = reader.UnreadSequence.Slice(0, (long)length);
                reader.Advance((long)length);
                continue;
            }
            reader.Advance((long)length);
            foreach (var part in wire.Slice(field, reader.Position))
            {
                header.Write(part.Span);
            }
        }
        var frame = Frame.Parser.ParseFrom(header.WrittenSpan);
        var expected = (long)frame.Width * frame.Height * 4;
        if (expected == 0 || pixels.Length != expected)
        {
            return null;
        }
        var buffer = pool.Rent((int)expected);
        pixels.CopyTo(buffer);
        return new VideoFrame(frame, buffer, pool);
    }

    private static ulong ReadVarint(ref SequenceReader<byte> reader)
    {
        ulong value = 0;
        for (var shift = 0; shift < 64; shift += 7)
        {
            if (!reader.TryRead(out var part))
            {
                break;
            }
            value |= (ulong)(part & 0x7F) << shift;
            if (part < 0x80)
            {
                return value;
            }
        }
        throw new InvalidDataException("A video frame has a malformed number.");
    }
}

/// <summary>What one message of the frame stream held: gRPC needs an object for each.</summary>
internal sealed record ReceivedFrame(VideoFrame? Frame);

internal static class VideoFrameStream
{
    /// <summary>VideoService.SubscribeFrames, its frames decoded into pooled buffers.</summary>
    public static AsyncServerStreamingCall<ReceivedFrame> Subscribe(CallInvoker invoker, FramePool pool, CancellationToken cancel)
    {
        var descriptor = VideoService.Descriptor.FindMethodByName("SubscribeFrames");
        var method = new Method<SubscribeFramesRequest, ReceivedFrame>(MethodType.ServerStreaming,
            descriptor.Service.FullName, descriptor.Name,
            Marshallers.Create(request => request.ToByteArray(), SubscribeFramesRequest.Parser.ParseFrom),
            Marshallers.Create((ReceivedFrame _, SerializationContext _) => throw new NotSupportedException(),
                context => new ReceivedFrame(VideoFrame.Decode(context.PayloadAsReadOnlySequence(), pool))));
        return invoker.AsyncServerStreamingCall(method, null, new CallOptions(cancellationToken: cancel), new SubscribeFramesRequest());
    }
}

/// <summary>
/// The one slot between the frame stream and the drawing thread. Latest
/// wins: a frame superseded before it was drawn is worth nothing, so a slow
/// renderer drops frames rather than falling behind.
/// </summary>
public sealed class FrameMailbox
{
    private readonly Lock _gate = new();
    private VideoFrame? _waiting, _behindStill;
    private bool _isStill;

    /// <summary>Raised on the publishing thread when a frame is waiting.</summary>
    public event Action? FrameArrived;

    /// <summary>The shape of the frame shown, or about to be; null before the first.</summary>
    public Frame? Showing { get; private set; }

    public void Publish(VideoFrame frame)
    {
        lock (_gate)
        {
            if (_isStill)
            {
                // Kept for when the still goes: a stopped machine sends no more.
                _behindStill?.Dispose();
                _behindStill = frame;
                return;
            }
        }
        Show(frame);
    }

    /// <summary>Shows no new frame until <see cref="Resume"/>.</summary>
    public void Freeze()
    {
        lock (_gate)
        {
            _isStill = true;
        }
    }

    /// <summary>Shows a frame in place of the one frozen.</summary>
    public void ShowStill(VideoFrame still) => Show(still);

    public void Resume()
    {
        VideoFrame? latest;
        lock (_gate)
        {
            (_isStill, latest, _behindStill) = (false, _behindStill, null);
        }
        if (latest is not null)
        {
            Show(latest);
        }
    }

    private void Show(VideoFrame frame)
    {
        Showing = frame.Header;
        Interlocked.Exchange(ref _waiting, frame)?.Dispose();
        FrameArrived?.Invoke();
    }

    /// <summary>The waiting frame, now the caller's to dispose, or null.</summary>
    public VideoFrame? Take() => Interlocked.Exchange(ref _waiting, null);
}
