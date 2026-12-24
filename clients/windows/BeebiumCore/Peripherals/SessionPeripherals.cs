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

namespace Beebium.Client.Peripherals;

/// <summary>A machine's peripherals, fixed for the life of its server, and its serial port, followed while shown.</summary>
public sealed class SessionPeripherals
{
    private readonly Action<string> _log;
    private readonly ShownWatch _watch;

    public SessionPeripherals(MachineSession session, Action<string> log)
    {
        _log = log;
        _watch = new ShownWatch(session, FollowSerial);
        session.Connected += () => _ = List(session.Link!);
    }

    public event Action? Changed;
    public event Action? SerialChanged;

    /// <summary>Whether the serial port is worth following.</summary>
    public bool IsShown { get => _watch.IsShown; set => _watch.IsShown = value; }

    public bool IsLoaded { get; private set; }
    /// <summary>Why the peripherals could not be listed, or empty.</summary>
    public string Failure { get; private set; } = "";
    public IReadOnlyList<PeripheralGroup> Groups { get; private set; } = [];
    /// <summary>The storage they provide, hard discs above all.</summary>
    public IReadOnlyList<StorageDevice> Devices { get; private set; } = [];
    /// <summary>What the serial port is doing; empty for a machine without one.</summary>
    public string Serial { get; private set; } = "";

    private async Task List(SessionLink link)
    {
        var service = new PeripheralExtensionService.PeripheralExtensionServiceClient(link.Channel);
        var reply = await link.Ask(o => service.ListExtensionsAsync(new(), o), _log);
        if (link.Ended.IsCancellationRequested)
        {
            return;
        }
        var listing = reply.Value ?? new();
        (IsLoaded, Failure) = (true, reply.Value is null ? reply.Failure : "");
        (Groups, Devices) = (PeripheralTree.From(listing), listing.Extensions.SelectMany(e => e.StorageDevices).ToList());
        Changed?.Invoke();
    }

    private Task FollowSerial(SessionLink link) =>
        link.Follow(new SerialService.SerialServiceClient(link.Channel).WatchSerialStatus(new() { MinIntervalMs = 250 }, cancellationToken: link.Ended), status =>
        {
            if (SerialLine.For(status) is var line && line != Serial)
            {
                Serial = line;
                SerialChanged?.Invoke();
            }
            return Task.CompletedTask;
        }, _log);
}
