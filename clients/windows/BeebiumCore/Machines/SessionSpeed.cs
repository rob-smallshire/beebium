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

namespace Beebium.Client.Machines;

/// <summary>How fast a window's machine is asked to run, and does (client specification 5.6).</summary>
public sealed class SessionSpeed
{
    // How often the server says how fast the machine runs.
    private const uint IntervalMs = 500;
    private readonly MachineSession _session;
    private readonly Action<string> _log;
    private readonly ShownWatch _watch;
    private readonly AttainableSpeed _attainable = new();
    private bool _econetNeedsRealTime;

    public SessionSpeed(MachineSession session, Action<string> log)
    {
        (_session, _log) = (session, log);
        _watch = new ShownWatch(session, Follow);
    }

    public event Action? Changed;

    /// <summary>The speed is followed while it is shown.</summary>
    public bool IsShown { get => _watch.IsShown; set => _watch.IsShown = value; }

    /// <summary>The speed asked for, 1 being real time. While unlimited, the one to go back to.</summary>
    public double Multiplier { get; private set; } = 1;
    public bool IsUnlimited { get; private set; }
    /// <summary>Null until the server has measured it.</summary>
    public double? Achieved { get; private set; }

    public SpeedScale Scale => SpeedScale.For(_attainable.Value);

    /// <summary>Whether the machine's Econet connection, to real hardware, is idle for want of real time.</summary>
    public bool IsEconetCutOff => _econetNeedsRealTime && (IsUnlimited || Multiplier != 1);

    public Task Set(double multiplier) => Ask(multiplier);

    public Task SetUnlimited(bool isUnlimited) => Ask(isUnlimited ? 0 : Multiplier);

    public static string Name(double multiplier) => multiplier < 1 && 1 / multiplier % 1 == 0
        ? $"1/{1 / multiplier}"
        : multiplier.ToString(multiplier >= 10 ? "0" : multiplier >= 2 ? "0.#" : "0.##", CultureInfo.CurrentCulture) + "\u00D7";

    private async Task Ask(double multiplier)
    {
        if (_session.Link is not { } link)
        {
            return;
        }
        var service = new SystemService.SystemServiceClient(link.Channel);
        if ((await link.Ask(o => service.SetSpeedMultiplierAsync(new() { SpeedMultiplier = multiplier }, o), _log)).Value is { } set)
        {
            Take(set.SpeedMultiplier);
            Changed?.Invoke();
        }
    }

    // The server's 0 is no limit.
    private void Take(double multiplier)
    {
        IsUnlimited = multiplier == 0;
        Multiplier = IsUnlimited ? Multiplier : multiplier;
    }

    private async Task Follow(SessionLink link)
    {
        var econet = new EconetService.EconetServiceClient(link.Channel);
        // A machine without Econet has nothing to say of it.
        _econetNeedsRealTime = (await link.Ask(o => econet.GetEconetStatusAsync(new(), o), _log)).Value?.RequiresRealTime ?? false;
        var service = new SystemService.SystemServiceClient(link.Channel);
        await link.Follow(service.WatchPacingStats(new() { IntervalMs = IntervalMs }, cancellationToken: link.Ended), stats =>
        {
            Take(stats.SpeedMultiplier);
            Achieved = stats.AchievedSpeedMultiplier;
            _attainable.Add(Math.Max(stats.EstimatedMaxSpeedMultiplier, stats.AchievedSpeedMultiplier));
            Changed?.Invoke();
            return Task.CompletedTask;
        }, _log);
    }
}
