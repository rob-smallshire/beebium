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

namespace Beebium.Client.Indicators;

/// <summary>One of the machine's LEDs, as the server registers it.</summary>
/// <param name="Key">The BBC key that lights it, by name, or empty.</param>
public sealed record Led(string Name, string Label, Rgb Colour, string Key = "");

/// <summary>
/// The LEDs of a window's machine (client specification 10): whichever the
/// server lists, in its order, each a brightness. None is known beforehand.
/// </summary>
public sealed class SessionIndicators
{
    // The other clients' hold-off: longer than the MOS's 1 ms motor blips,
    // short enough to follow a disc's activity.
    private const uint HoldOffMs = 50;

    private readonly Dictionary<string, byte> _values = [];
    private readonly Action<string> _log;

    public SessionIndicators(MachineSession session, Action<string> log)
    {
        _log = log;
        session.Connected += () => _ = Start(session.Link!);
    }

    /// <summary>The set of LEDs is known, or known afresh.</summary>
    public event Action? Listed;
    public event Action<string, byte>? ValueChanged;

    public IReadOnlyList<Led> Leds { get; private set; } = [];

    /// <summary>An LED's brightness, 0 to 255; 0 for one there is not.</summary>
    public byte Value(string name) => _values.GetValueOrDefault(name);

    private async Task Start(SessionLink link)
    {
        var service = new IndicatorService.IndicatorServiceClient(link.Channel);
        if ((await link.Ask(o => service.ListIndicatorsAsync(new ListIndicatorsRequest(), o), _log)).Value is not { } listing)
        {
            return;
        }
        _values.Clear();
        Leds = listing.Indicators.Select(i => new Led(
            i.Name,
            i.Metadata.TryGetValue("label", out var label) ? label : i.Name,
            LedColour.Parse(i.Metadata.TryGetValue("color", out var colour) ? colour : ""),
            i.Metadata.TryGetValue("related_key", out var key) ? key : "")).ToList();
        Listed?.Invoke();
        await link.Follow(service.Subscribe(new SubscribeIndicatorsRequest { MinIntervalMs = HoldOffMs }, cancellationToken: link.Ended), update =>
        {
            foreach (var (name, value) in update.Values)
            {
                var brightness = (byte)Math.Min(value, byte.MaxValue);
                if (Value(name) != brightness)
                {
                    _values[name] = brightness;
                    ValueChanged?.Invoke(name, brightness);
                }
            }
            return Task.CompletedTask;
        }, _log);
    }
}
