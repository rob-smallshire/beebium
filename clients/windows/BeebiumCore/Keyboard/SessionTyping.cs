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

using Beebium.Client.Connection;
using Grpc.Core;

namespace Beebium.Client.Keyboard;

/// <summary>
/// Pastes text by having the server type it on the machine's keyboard
/// (client specification 7.5). The end is the server's to report: how long
/// it takes depends on the machine, which may be stopped.
/// </summary>
public sealed class SessionTyping(MachineSession session, Action<string> log)
{
    private const string Lost = "The connection to the machine was lost, so some of the text may not have been typed.";

    public event Action? Changed;

    public bool IsPasting { get; private set; }

    /// <returns>Null once it is typed, or cancelled; else what went wrong.</returns>
    public async Task<string?> Paste(string text)
    {
        if (IsPasting || text.Length == 0 || session.Link is not { } link)
        {
            return null;
        }
        SetPasting(true);
        try
        {
            var service = new KeyboardService.KeyboardServiceClient(link.Channel);
            var reply = await link.Ask(o => service.TypeQuicklyAsync(new() { Text = text, Translate = true }, o), log);
            if (reply.Value is not { Accepted: true } accepted)
            {
                return link.Ended.IsCancellationRequested ? Lost : reply.Value is null ? $"The machine did not answer: {reply.Failure}" : reply.Value.Error;
            }
            return accepted.PendingCharacters == 0 ? null : await Typed(link, service);
        }
        finally
        {
            SetPasting(false);
        }
    }

    /// <summary>Forgets what is not yet typed.</summary>
    public async Task Cancel()
    {
        if (IsPasting && session.Link is { } link)
        {
            await link.Ask(o => new KeyboardService.KeyboardServiceClient(link.Channel).ClearTypingAsync(new(), o), log);
        }
    }

    private async Task<string?> Typed(SessionLink link, KeyboardService.KeyboardServiceClient service)
    {
        // Followed only once the text is queued, so an idle status is of this text.
        using var done = CancellationTokenSource.CreateLinkedTokenSource(link.Ended);
        TypingStatus? last = null;
        await (link with { Ended = done.Token }).Follow(service.WatchTypingStatus(new(), cancellationToken: done.Token), status =>
        {
            last = status;
            if (status.Idle)
            {
                done.Cancel();
            }
            return Task.CompletedTask;
        }, log);
        return last switch
        {
            { Idle: true, DiscardedByReset: 1 } => "The machine was reset, so the last character was not typed.",
            { Idle: true, DiscardedByReset: > 1 and var lost } => $"The machine was reset, so the last {lost} characters were not typed.",
            { Idle: true } => null,
            _ => Lost,
        };
    }

    private void SetPasting(bool isPasting)
    {
        IsPasting = isPasting;
        Changed?.Invoke();
    }
}
