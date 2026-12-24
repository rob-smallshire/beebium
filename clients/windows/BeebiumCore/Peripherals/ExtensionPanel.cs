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

namespace Beebium.Client.Peripherals;

/// <summary>
/// The panel an extension of a running machine supplies (client specification
/// 12.1): the server's view of it, followed while it is shown, and what the
/// user does to it, whose effect comes as the next view.
/// </summary>
public sealed class ExtensionPanel
{
    private readonly MachineSession _session;
    private readonly Action<string> _log;
    private readonly ShownWatch _watch;

    public ExtensionPanel(MachineSession session, string id, Action<string> log)
    {
        (_session, Id, _log) = (session, id, log);
        _watch = new ShownWatch(session, Follow);
    }

    public event Action? Changed;

    /// <summary>The extension's id: the server's, and of no meaning here.</summary>
    public string Id { get; }

    public bool IsShown { get => _watch.IsShown; set => _watch.IsShown = value; }

    /// <summary>The last view; null before the first, and once the extension has gone.</summary>
    public View? View { get; private set; }

    /// <summary>Whether the server was lost, so that the view may no longer be so.</summary>
    public bool IsStale { get; private set; }

    /// <summary>Why the server would not do the last thing asked, or empty.</summary>
    public string Refusal { get; private set; } = "";

    public async Task Dispatch(DispatchRequest request)
    {
        if (_session.Link is not { } link)
        {
            return;
        }
        var reply = await link.Ask(o => new ExtensionUiService.ExtensionUiServiceClient(link.Channel).DispatchAsync(request, o), _log);
        Refusal = reply.Value is null ? $"The machine did not answer: {reply.Failure}" : reply.Value.Accepted ? "" : reply.Value.Error;
        if (Refusal.Length > 0)
        {
            _log($"{request.ControlId} of extension {Id} refused: {Refusal}");
        }
        Changed?.Invoke();
    }

    private async Task Follow(SessionLink link)
    {
        var service = new ExtensionUiService.ExtensionUiServiceClient(link.Channel);
        var end = await link.Follow(service.SubscribeView(new() { ExtensionId = Id }, cancellationToken: link.Ended), view =>
        {
            (View, IsStale) = (view, false);
            Changed?.Invoke();
            return Task.CompletedTask;
        }, _log);
        if (link.Ended.IsCancellationRequested)
        {
            return;
        }
        if (end is StatusCode.OK or StatusCode.NotFound or StatusCode.Cancelled)
        {
            // The extension has gone, which is no fault to tell of.
            View = null;
        }
        else
        {
            IsStale = true;
        }
        Changed?.Invoke();
    }
}
