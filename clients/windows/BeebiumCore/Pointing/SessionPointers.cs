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
using Beebium.Client.Connection;
using Beebium.Client.Display;
using Grpc.Core;

namespace Beebium.Client.Pointing;

/// <summary>
/// The host's mouse as the machine's pointing devices (client specification
/// 15). The server alone relates the two pointers: this says where the
/// host's is, in the frame's pixels, and with what buttons down.
/// </summary>
public sealed class SessionPointers
{
    private readonly Func<HostPointerState> _state;
    private readonly Action<string> _log;
    private readonly List<Device> _devices = [];
    private HostButtons _sentButtons;
    private bool _isOver, _hasSentLeft, _isWindowsGesture;
    private bool _isLive = true;

    private sealed class Device(PointerDescription description)
    {
        public readonly PointerDescription Description = description;
        public readonly Channel<PointerEvent> Events = Channel.CreateUnbounded<PointerEvent>(new() { SingleReader = true });
        public PointerStatus Status = new();
        public ulong Sequence;
    }

    /// <param name="state">When the cursor is to show: asked afresh each time, being one setting for every window.</param>
    public SessionPointers(MachineSession session, Func<HostPointerState> state, Action<string> log)
    {
        (_state, _log) = (state, log);
        session.Connected += () =>
        {
            _devices.Clear();
            (_sentButtons, _isOver, _hasSentLeft, _isWindowsGesture) = (HostButtons.None, false, false, false);
            Update();
            _ = List(session.Link!);
        };
    }

    /// <summary>The devices were listed, or one was lost.</summary>
    public event Action? Changed;
    /// <summary><see cref="HidesCursor"/> changed.</summary>
    public event Action? CursorChanged;

    public IEnumerable<PointerDescription> Devices => _devices.Select(d => d.Description);

    /// <summary>Whether the host's cursor is to be hidden, the machine's own being there instead.</summary>
    public bool HidesCursor { get; private set; }

    /// <summary>Whether the server answers. While it does not the mouse is kept from it and the cursor shows.</summary>
    public bool IsLive
    {
        set
        {
            _isLive = value;
            if (!value)
            {
                Withhold();
            }
        }
    }

    /// <summary>The mouse moved, or a button of it did.</summary>
    /// <param name="at">Null off the picture.</param>
    /// <param name="isWindows">The window's own, a selection's: so is all until every button is up.</param>
    public void Point(FramePoint? at, HostButtons buttons, bool isWindows)
    {
        if (_devices.Count == 0 || !_isLive)
        {
            return;
        }
        isWindows |= _isWindowsGesture;
        _isWindowsGesture = isWindows && buttons != HostButtons.None;
        if (isWindows)
        {
            Withhold();
            return;
        }
        _isOver = at is not null;
        // Once it has left, only a button is news.
        if (_isOver || !_hasSentLeft || buttons != _sentButtons)
        {
            Send(at, buttons);
        }
        Update();
    }

    /// <summary>The setting may have changed.</summary>
    public void Update()
    {
        var hides = _isOver && _devices.Any(d => HostPointer.IsHidden(_state(), d.Status));
        if (hides != HidesCursor)
        {
            HidesCursor = hides;
            CursorChanged?.Invoke();
        }
    }

    // A button the machine has down is not left down.
    private void Withhold()
    {
        if (_sentButtons != HostButtons.None)
        {
            Send(null, HostButtons.None);
        }
        _isOver = false;
        Update();
    }

    private void Send(FramePoint? at, HostButtons buttons)
    {
        (_sentButtons, _hasSentLeft) = (buttons, at is null);
        foreach (var device in _devices)
        {
            var e = new PointerEvent { PointerId = device.Description.PointerId, Sequence = ++device.Sequence };
            if (at is { } point)
            {
                e.Position = new() { X = (float)point.X, Y = (float)point.Y };
            }
            else
            {
                e.LeftDisplay = true;
            }
            e.Buttons.AddRange(device.Description.Buttons.Select((b, i) => new ButtonState { Id = b.Id, Pressed = ((int)buttons & (1 << i)) != 0 }));
            device.Events.Writer.TryWrite(e);
        }
    }

    private async Task List(SessionLink link)
    {
        var service = new PointerService.PointerServiceClient(link.Channel);
        var reply = await link.Ask(o => service.ListPointersAsync(new(), o), _log);
        if (link.Ended.IsCancellationRequested || reply.Value is null)
        {
            return;
        }
        foreach (var pointer in reply.Value.Pointers)
        {
            var device = new Device(pointer);
            _devices.Add(device);
            _ = Stream(service, device, link);
            _ = Watch(service, device, link);
        }
        Changed?.Invoke();
    }

    private async Task Stream(PointerService.PointerServiceClient service, Device device, SessionLink link)
    {
        // The server lets go of every button however this ends.
        try
        {
            using var call = service.StreamPointer(cancellationToken: link.Ended);
            await foreach (var e in device.Events.Reader.ReadAllAsync(link.Ended))
            {
                await call.RequestStream.WriteAsync(e, link.Ended);
            }
        }
        catch (Exception e) when (e is RpcException or OperationCanceledException or InvalidOperationException)
        {
            Lose(device, link, e.Message);
        }
    }

    private async Task Watch(PointerService.PointerServiceClient service, Device device, SessionLink link)
    {
        var end = await link.Follow(service.WatchPointerStatus(new() { PointerId = device.Description.PointerId }, cancellationToken: link.Ended), status =>
        {
            device.Status = status;
            Update();
            return Task.CompletedTask;
        }, _log);
        Lose(device, link, $"its status ended: {end}");
    }

    private void Lose(Device device, SessionLink link, string why)
    {
        if (!link.Ended.IsCancellationRequested && _devices.Remove(device))
        {
            _log($"pointing device {device.Description.PointerId}: {why}");
            Changed?.Invoke();
            Update();
        }
    }
}
