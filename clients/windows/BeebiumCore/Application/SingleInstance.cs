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
using System.IO.Pipes;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace Beebium.Client.Application;

/// <summary>
/// The one client that runs for a user's files. A client started while it
/// runs, as Windows starts one for each document or link opened, hands over
/// what it was asked for and ends, so two never write the same settings.
/// </summary>
public sealed class SingleInstance : IDisposable
{
    private const int LongestRequest = 64 * 1024;
    private static readonly TimeSpan ReadPatience = TimeSpan.FromSeconds(5);
    private readonly string _name;
    private readonly Mutex _place;
    private readonly CancellationTokenSource _ended = new();

    private SingleInstance(string name, Mutex place)
    {
        _name = name;
        _place = place;
    }

    /// <summary>The name for clients that share a per-user root, within one Windows session.</summary>
    public static string NameFor(string rootDirpath)
    {
        using var process = Process.GetCurrentProcess();
        var identity = $"{process.SessionId}:{Environment.UserName}:{rootDirpath.ToUpperInvariant()}";
        return "beebium-" + Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(identity)))[..16];
    }

    /// <summary>The place of the running client, or null if one has it.</summary>
    public static SingleInstance? Claim(string name)
    {
        var place = new Mutex(false, name, out var isFirst);
        if (isFirst)
        {
            return new SingleInstance(name, place);
        }
        place.Dispose();
        return null;
    }

    /// <summary>Hears what later clients were asked for, on a thread of the pool's.</summary>
    public void Listen(Action<string?> requested, Action<string> log) => _ = Task.Run(async () =>
    {
        while (!_ended.IsCancellationRequested)
        {
            try
            {
                using var pipe = new NamedPipeServerStream(_name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
                await pipe.WaitForConnectionAsync(_ended.Token);
                using var patience = CancellationTokenSource.CreateLinkedTokenSource(_ended.Token);
                patience.CancelAfter(ReadPatience);
                var length = new byte[sizeof(int)];
                await pipe.ReadExactlyAsync(length, patience.Token);
                if (BitConverter.ToInt32(length) is not (> 0 and <= LongestRequest) and var bad)
                {
                    throw new InvalidDataException($"a request of {bad} bytes");
                }
                var request = new byte[BitConverter.ToInt32(length)];
                await pipe.ReadExactlyAsync(request, patience.Token);
                requested(JsonSerializer.Deserialize<string?>(request));
                await pipe.WriteAsync(new byte[] { 1 }, patience.Token);
            }
            catch (OperationCanceledException) when (_ended.IsCancellationRequested)
            {
            }
            catch (Exception e) when (e is IOException or JsonException or InvalidDataException or OperationCanceledException or UnauthorizedAccessException)
            {
                log($"another client's request was not read: {e.Message}");
                await Task.Delay(100);
            }
        }
    });

    /// <summary>Hands a request to the running client.</summary>
    /// <param name="connected">Called with the pipe once it has answered the call, before it hears the request.</param>
    /// <returns>Whether it was heard in time.</returns>
    public static async Task<bool> Send(string name, string? request, TimeSpan patience, Action<NamedPipeClientStream>? connected = null)
    {
        using var limit = new CancellationTokenSource(patience);
        try
        {
            using var pipe = new NamedPipeClientStream(".", name, PipeDirection.InOut, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
            await pipe.ConnectAsync(limit.Token);
            connected?.Invoke(pipe);
            var bytes = JsonSerializer.SerializeToUtf8Bytes(request);
            await pipe.WriteAsync((byte[])[.. BitConverter.GetBytes(bytes.Length), .. bytes], limit.Token);
            await pipe.ReadExactlyAsync(new byte[1], limit.Token);
            return true;
        }
        catch (Exception e) when (e is OperationCanceledException or IOException or UnauthorizedAccessException or TimeoutException)
        {
            return false;
        }
    }

    public void Dispose()
    {
        _ended.Cancel();
        _place.Dispose();
    }
}
