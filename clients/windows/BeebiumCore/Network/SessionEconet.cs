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

using System.Globalization;
using Beebium.Client.Connection;

namespace Beebium.Client.Network;

/// <summary>A window's machine on the Econet, followed while it is shown (client specification 12.4).</summary>
public sealed class SessionEconet
{
    private readonly MachineSession _session;
    private readonly Action<string> _log;
    private readonly ShownWatch _watch;

    public SessionEconet(MachineSession session, Action<string> log)
    {
        (_session, _log) = (session, log);
        session.Connected += () =>
        {
            (Status, IsLost, Transports, TransportsFailure) = (null, false, [], "");
            Changed?.Invoke();
        };
        _watch = new ShownWatch(session, Follow);
    }

    public event Action? Changed;

    public bool IsShown { get => _watch.IsShown; set => _watch.IsShown = value; }

    /// <summary>The last the server said; null until it has.</summary>
    public GetEconetStatusResponse? Status { get; private set; }

    /// <summary>Whether the server has stopped saying, so that what is known may no longer be so.</summary>
    public bool IsLost { get; private set; }

    /// <summary>The ways out to a network, each with an id that is the server's own affair.</summary>
    public IReadOnlyList<EconetTransport> Transports { get; private set; } = [];
    public string TransportsFailure { get; private set; } = "";

    public bool IsFitted => Status?.Enabled == true;

    public string Connection => Status is null || IsLost ? "Unknown" : Status.Connected ? "Connected" : "Disconnected";

    /// <summary>The number the machine goes by.</summary>
    public uint Station => Status is null ? 0 : Status.StationInForce == 0 ? Status.StationId : Status.StationInForce;

    /// <summary>The number it takes at its next Break, when that is another.</summary>
    public uint? PendingStation => Status is { StationInForce: > 0 } status && status.StationId != status.StationInForce ? status.StationId : null;

    /// <summary>Another station with this one's number, or empty: known only while the server says.</summary>
    public string Collision => Status is null || IsLost || Status.AunStationCollisionCount == 0 ? ""
        : $"Two stations have the same number: {Status.AunLastStationCollision}"
            + (Status.AunStationCollisionCount > 1 ? $" (and {Status.AunStationCollisionCount - 1} more)" : "");

    /// <summary>Whether the network is real hardware, cut off because the machine is not running in real time.</summary>
    public bool IsPausedBySpeed => Status is { GatedBySpeed: true } && !IsLost;

    /// <summary>A number typed for the station, or why it cannot be one.</summary>
    public (uint? Station, string Problem) Read(string text)
    {
        var (min, max) = (Status?.StationMin ?? 0, Status?.StationMax ?? 0);
        return uint.TryParse(text.Trim(), NumberStyles.None, CultureInfo.InvariantCulture, out var station) && station >= min && station <= max
            ? (station, "") : (null, $"A station's number is from {min} to {max}.");
    }

    /// <returns>Why the number was not set, or null. That it was set comes as a status.</returns>
    public async Task<string?> SetStation(uint station)
    {
        if (_session.Link is not { } link)
        {
            return "The machine is not connected.";
        }
        var reply = await link.Ask(o => Service(link).SetStationIdAsync(new() { StationId = station }, o), _log);
        return reply.Value is null ? $"The machine did not answer: {reply.Failure}" : reply.Value.Success ? null : reply.Value.Error;
    }

    private static EconetService.EconetServiceClient Service(SessionLink link) => new(link.Channel);

    private async Task Follow(SessionLink link)
    {
        _ = ListTransports(link);
        await link.Follow(Service(link).WatchEconetStatus(new(), cancellationToken: link.Ended), status =>
        {
            (Status, IsLost) = (status, false);
            Changed?.Invoke();
            return Task.CompletedTask;
        }, _log);
        if (!link.Ended.IsCancellationRequested)
        {
            IsLost = true;
            Changed?.Invoke();
        }
    }

    private async Task ListTransports(SessionLink link)
    {
        var reply = await link.Ask(o => new EconetTransportService.EconetTransportServiceClient(link.Channel).ListTransportsAsync(new(), o), _log);
        if (!link.Ended.IsCancellationRequested)
        {
            (Transports, TransportsFailure) = (reply.Value?.Transports.ToList() ?? [], reply.Value is null ? reply.Failure : "");
            Changed?.Invoke();
        }
    }
}
