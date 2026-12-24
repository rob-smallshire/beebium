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
using Beebium.Client.Keyboard;
using Grpc.Core;

namespace Beebium.Client.Connection;

/// <summary>
/// Sends key events one call at a time in the order given, off the UI
/// thread: a key's up must not overtake its down (client specification 7.1,
/// 7.2). Caps Lock syncs ride the same queue, so a tap never interleaves
/// with a key being typed (7.3).
/// </summary>
internal sealed class KeySender
{
    // Long enough for the MOS to scan the key: it toggles on key-down only.
    private static readonly TimeSpan CapsLockTapHold = TimeSpan.FromMilliseconds(50);
    private static readonly TimeSpan CallTimeout = TimeSpan.FromSeconds(2);

    private readonly KeyboardService.KeyboardServiceClient _client;
    private readonly Action<string> _log;
    private readonly Channel<WireEvent> _queue = Channel.CreateUnbounded<WireEvent>(new() { SingleReader = true });
    private readonly Task _worker;
    private volatile bool _isFinishing;

    public KeySender(KeyboardService.KeyboardServiceClient client, Action<string> log)
    {
        _client = client;
        _log = log;
        _worker = Task.Run(Run);
    }

    public void Send(IReadOnlyList<WireEvent> events)
    {
        foreach (var wireEvent in events)
        {
            _queue.Writer.TryWrite(wireEvent);
        }
    }

    /// <summary>Send what is queued, then stop: a release made just before closing still reaches the machine.</summary>
    public Task Finish()
    {
        _isFinishing = true;
        _queue.Writer.TryComplete();
        return _worker;
    }

    private async Task Run()
    {
        var hasFailed = false;
        await foreach (var wireEvent in _queue.Reader.ReadAllAsync().ConfigureAwait(false))
        {
            if (hasFailed && _isFinishing)
            {
                return;  // the server is gone: do not wait for each call to time out
            }
            try
            {
                await Deliver(wireEvent).ConfigureAwait(false);
                hasFailed = false;
            }
            catch (RpcException e)
            {
                // Not retried: a key event late is worse than lost.
                _log($"key event {wireEvent.Action} {wireEvent.IkNumber:X2} not delivered: {e.Status}");
                hasFailed = true;
            }
        }
    }

    private async Task Deliver(WireEvent wireEvent)
    {
        var key = new KeyRequest { IkNumber = wireEvent.IkNumber };
        switch (wireEvent.Action)
        {
            case WireAction.KeyDown:
                await _client.KeyDownAsync(key, deadline: Deadline()).ConfigureAwait(false);
                break;
            case WireAction.KeyUp:
                await _client.KeyUpAsync(key, deadline: Deadline()).ConfigureAwait(false);
                break;
            case WireAction.BreakDown:
                await _client.BreakDownAsync(new BreakDownRequest(), deadline: Deadline()).ConfigureAwait(false);
                break;
            case WireAction.BreakUp:
                await _client.BreakUpAsync(new BreakUpRequest(), deadline: Deadline()).ConfigureAwait(false);
                break;
            case WireAction.CapsLockSync:
                await SyncCapsLock(wireEvent.CapsLockOn).ConfigureAwait(false);
                break;
        }
    }

    private async Task SyncCapsLock(bool hostIsOn)
    {
        var guest = await _client.GetLockStateAsync(new GetLockStateRequest(), deadline: Deadline()).ConfigureAwait(false);
        if (guest.CapsLockOn == hostIsOn)
        {
            return;
        }
        _log($"Caps Lock: machine {(guest.CapsLockOn ? "on" : "off")}, host {(hostIsOn ? "on" : "off")}: tapping");
        var key = new KeyRequest { IkNumber = BbcKeyTable.CapsLockIk };
        await _client.KeyDownAsync(key, deadline: Deadline()).ConfigureAwait(false);
        await Task.Delay(CapsLockTapHold).ConfigureAwait(false);
        await _client.KeyUpAsync(key, deadline: Deadline()).ConfigureAwait(false);
    }

    private static DateTime Deadline() => DateTime.UtcNow + CallTimeout;
}
