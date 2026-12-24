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

using Grpc.Core;

namespace Beebium.Client.Connection;

/// <summary>What came of a call: the answer, or why there was none.</summary>
/// <param name="Value">Null when the machine could not be reached or the connection has ended.</param>
public readonly record struct Reply<T>(T? Value, string Failure, StatusCode Code = StatusCode.OK) where T : class;

/// <summary>Calls and streams that belong to a connection and end with it.</summary>
internal static class SessionCalls
{
    private static readonly TimeSpan Timeout = TimeSpan.FromSeconds(10);

    public static async Task<Reply<T>> Ask<T>(this SessionLink link, Func<CallOptions, AsyncUnaryCall<T>> call, Action<string> log, TimeSpan? timeout = null)
        where T : class
    {
        try
        {
            using var asked = call(new CallOptions(deadline: DateTime.UtcNow + (timeout ?? Timeout), cancellationToken: link.Ended));
            var value = await asked;
            return link.Ended.IsCancellationRequested ? new(null, "The connection ended.") : new(value, "");
        }
        catch (RpcException e)
        {
            if (!link.Ended.IsCancellationRequested)
            {
                log($"{typeof(T).Name} not received: {e.Status}");
            }
            return new(null, e.Status.Detail, e.StatusCode);
        }
    }

    /// <summary>Takes each message of a stream until it or the connection ends.</summary>
    /// <returns>How the stream ended: OK if the server had no more to say, Cancelled if the end was ours.</returns>
    public static async Task<StatusCode> Follow<T>(this SessionLink link, AsyncServerStreamingCall<T> call, Func<T, Task> take, Action<string> log)
    {
        using (call)
        {
            try
            {
                while (await call.ResponseStream.MoveNext(link.Ended) && !link.Ended.IsCancellationRequested)
                {
                    await take(call.ResponseStream.Current);
                }
            }
            catch (RpcException e)
            {
                if (!link.Ended.IsCancellationRequested)
                {
                    log($"{typeof(T).Name} stream ended: {e.Status}");
                    return e.StatusCode;
                }
            }
            catch (OperationCanceledException)
            {
            }
            return link.Ended.IsCancellationRequested ? StatusCode.Cancelled : StatusCode.OK;
        }
    }
}
