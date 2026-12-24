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

namespace Beebium.Client.Controllers;

/// <summary>Some of a controller's controls that go together, such as one of two sticks, and the gamepad that works them.</summary>
public sealed class ControlGroup(ControllerDescription controller, string name, IReadOnlyList<ControlInfo> controls, int? gamepad)
{
    private int? _gamepad = gamepad;

    public ControllerDescription Controller { get; } = controller;
    public string Name { get; } = name;
    public IReadOnlyList<ControlInfo> Controls { get; } = controls;

    /// <summary>By its number from 0; null for none.</summary>
    public int? Gamepad
    {
        get => _gamepad;
        set => (_gamepad, Problem) = (value, "");
    }

    /// <summary>Why the machine would not take a value, or empty.</summary>
    public string Problem { get; internal set; } = "";

    /// <summary>What the server has been told; empty until it has.</summary>
    public IReadOnlyList<ControlValue> Sent { get; internal set; } = [];
    internal bool IsSending { get; set; }
}

/// <summary>
/// The controllers attached to a machine, worked by the host's gamepads
/// (client specification 14). Whatever controls are published are worked,
/// the first group by the first gamepad unless told otherwise.
/// </summary>
public sealed class SessionControllers
{
    public const int Gamepads = 4;

    private readonly MachineSession _session;
    private readonly IGamepads _gamepads;
    private readonly Action<string> _log;

    public SessionControllers(MachineSession session, IGamepads gamepads, Action<string> log)
    {
        (_session, _gamepads, _log) = (session, gamepads, log);
        session.Connected += () => _ = List(session.Link!);
    }

    /// <summary>The controllers were listed, or a value of one refused.</summary>
    public event Action? Changed;

    public IReadOnlyList<ControlGroup> Groups { get; private set; } = [];

    /// <summary>Reads the gamepads and sends what has changed: to be called often while there are any groups.</summary>
    /// <param name="isActive">Whether the window is the user's; the sticks are let go while it is not.</param>
    public void Update(bool isActive)
    {
        if (_session.Link is not { } link)
        {
            return;
        }
        foreach (var group in Groups)
        {
            var reading = isActive && group.Gamepad is { } number ? _gamepads.Read(number) : null;
            // What nothing has worked is left as it was: another client's, perhaps.
            if (!group.IsSending && (reading is not null || group.Sent.Count > 0))
            {
                var values = GamepadMapping.Values(group.Controls, reading ?? default);
                var changed = values.Except(group.Sent).ToList();
                if (changed.Count > 0)
                {
                    _ = Send(link, group, values, changed);
                }
            }
        }
    }

    // One set at a time for each group, the next of it as it is by then: a stick moves faster than calls are answered.
    private async Task Send(SessionLink link, ControlGroup group, IReadOnlyList<ControlValue> values, IReadOnlyList<ControlValue> changed)
    {
        group.IsSending = true;
        var request = new SetControlsRequest { ControllerId = group.Controller.ControllerId, Values = { changed } };
        var reply = await link.Ask(o => new ControllerService.ControllerServiceClient(link.Channel).SetControlsAsync(request, o), _log);
        group.IsSending = false;
        if (reply.Value is not null)
        {
            group.Sent = values;
        }
        else if (!link.Ended.IsCancellationRequested)
        {
            // None of it was applied; it would be refused again at once, so the user may try again.
            (group.Gamepad, group.Sent) = (null, []);
            group.Problem = reply.Failure;
            Changed?.Invoke();
        }
    }

    private async Task List(SessionLink link)
    {
        Groups = [];
        var reply = await link.Ask(o => new ControllerService.ControllerServiceClient(link.Channel).ListControllersAsync(new(), o), _log);
        if (link.Ended.IsCancellationRequested || reply.Value is null)
        {
            return;
        }
        Groups = reply.Value.Controllers.SelectMany(c => c.Controls.GroupBy(i => i.Group).Select(g => (Controller: c, Group: g)))
            .Select((g, n) => new ControlGroup(g.Controller, g.Group.Key.Length > 0 ? g.Group.Key : g.Controller.DisplayName, g.Group.ToList(), n < Gamepads ? n : null)).ToList();
        Changed?.Invoke();
    }
}
