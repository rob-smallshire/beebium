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

namespace Beebium.Client.Memory;

/// <summary>The ROMs and sideways RAM of a window's machine, followed while they are shown.</summary>
public sealed class SessionSideways
{
    private readonly MachineSession _session;
    private readonly Action<string> _log;
    private readonly ShownWatch _watch;
    private GetSlotStatusResponse? _slots;

    public SessionSideways(MachineSession session, Action<string> log)
    {
        (_session, _log) = (session, log);
        session.Connected += () =>
        {
            // The server may be another, and its machine with it.
            (OsRom, _slots) = (null, null);
            Changed?.Invoke();
        };
        // After that, so that what it reads is not then forgotten.
        _watch = new ShownWatch(session, Follow);
    }

    public event Action? Changed;

    public bool IsShown { get => _watch.IsShown; set => _watch.IsShown = value; }
    public bool IsLoaded => _slots is not null;

    /// <summary>The MOS, fixed for the run; null until known, or if the server cannot say.</summary>
    public SocketRow? OsRom { get; private set; }

    /// <summary>The sockets, the one tried first at the head.</summary>
    public IReadOnlyList<SocketRow> Sockets =>
        _slots?.Sockets.Select(s => SocketRow.For(s, _slots.ProtectionGroups)).OrderByDescending(r => r.Priority).ToList() ?? [];

    /// <summary>
    /// Moves a protection switch, then reads what came of it: one may act on
    /// many slots, and no event tells of it.
    /// </summary>
    /// <returns>Why it did not move, or null.</returns>
    public async Task<string?> Protect(SidewaysProtectionGroup group, SidewaysProtectionKind kind, bool isEngaged)
    {
        if (_session.Link is not { } link)
        {
            return "The machine is not connected.";
        }
        var reply = await link.Ask(o => Service(link).SetSlotProtectionAsync(new() { GroupId = group.Id, Kind = kind, Engaged = isEngaged }, o), _log);
        await Read(link);
        return reply.Value is null ? $"The machine did not answer: {reply.Failure}" : reply.Value.Success ? null : reply.Value.Error;
    }

    private static SidewaysService.SidewaysServiceClient Service(SessionLink link) => new(link.Channel);

    private async Task Follow(SessionLink link)
    {
        // Followed first, so that nothing changes unseen between the two.
        var events = link.Follow(Service(link).SubscribeEvents(new() { MonitorHeaderChanges = true }, cancellationToken: link.Ended), async change =>
        {
            if (change.EventCase == SidewaysEvent.EventOneofCase.SlotConfigured)
            {
                await Read(link);
            }
            else if (change.SlotHeaderChanged is { } header && _slots?.Sockets.FirstOrDefault(s => s.AliasedSlots.Contains(header.Slot)) is { } socket)
            {
                socket.RomHeader = header.RomHeader;
                Changed?.Invoke();
            }
        }, _log);
        if (OsRom is null && (await link.Ask(o => Service(link).GetOsRomAsync(new(), o), _log)).Value is { } rom)
        {
            OsRom = SocketRow.For(rom);
        }
        await Read(link);
        await events;
    }

    private async Task Read(SessionLink link)
    {
        if ((await link.Ask(o => Service(link).GetSlotStatusAsync(new(), o), _log)).Value is { } slots)
        {
            _slots = slots;
            Changed?.Invoke();
        }
    }
}
