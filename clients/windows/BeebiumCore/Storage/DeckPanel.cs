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

namespace Beebium.Client.Storage;

/// <summary>The deck's keys, in the tape's own order, and Eject, which stands apart.</summary>
public enum DeckKey
{
    ToBeginning,
    Rewind,
    Stop,
    Play,
    Record,
    FastForward,
    ToAppendPoint,
    Eject,
}

/// <summary>What a key's colour says: how the tape is moving, if it is.</summary>
public enum TapeMotion
{
    None,
    Playing,
    Recording,
    Winding,
}

/// <param name="IsDown">Latched: this is the transport selected.</param>
/// <param name="Motion">None unless the key is down and the tape is moving.</param>
/// <param name="Hint">What it does, or why it cannot.</param>
public readonly record struct DeckKeyState(bool IsEnabled, bool IsDown, TapeMotion Motion, string Hint);

/// <summary>
/// How the deck reads (client specification 9.0): the keys latch as a
/// mechanical deck's do, down for the transport selected and coloured only
/// while tape moves. A key is greyed only for what the deck cannot do.
/// </summary>
public static class DeckPanel
{
    private const string LiveHint = "A live input plays as it comes, so it cannot be wound, sought or recorded on.";
    private const byte Signal = 128;

    public static DeckKeyState KeyState(DeckKey key, DeckStatus deck)
    {
        var isLive = IsLive(deck);
        var refusal = key switch
        {
            DeckKey.ToAppendPoint => deck.AppendRefusal,
            DeckKey.ToBeginning or DeckKey.Rewind or DeckKey.FastForward when isLive => LiveHint,
            DeckKey.Record when !(deck.Tape?.Recordable ?? false) =>
                deck.Tape?.RecordRefusal is { Length: > 0 } sentence ? sentence : isLive ? LiveHint : "Beebium cannot record on this tape.",
            _ => "",
        };
        var isDown = key switch
        {
            DeckKey.Play => deck.Transport is TapeTransport.Playing or TapeTransport.Recording,
            DeckKey.Record => deck.Transport == TapeTransport.Recording,
            DeckKey.Rewind => deck.Transport == TapeTransport.Rewinding,
            DeckKey.FastForward => deck.Transport == TapeTransport.FastForwarding,
            _ => false,
        };
        return new DeckKeyState(refusal.Length == 0, isDown, isDown ? Motion(deck) : TapeMotion.None, 
            refusal.Length > 0 ? refusal : isLive && key == DeckKey.Eject ? "End the live input" : Name(key));
    }

    public static string Name(DeckKey key) => key switch
    {
        DeckKey.ToBeginning => "Back to the beginning",
        DeckKey.Rewind => "Rewind",
        DeckKey.Stop => "Stop",
        DeckKey.Play => "Play",
        DeckKey.Record => "Record",
        DeckKey.FastForward => "Fast forward",
        DeckKey.ToAppendPoint => "To the end of the recordings",
        _ => "Eject tape",
    };

    // A wind moves the tape whatever the relay does; the rest wait for it.
    private static TapeMotion Motion(DeckStatus deck) => deck.Transport switch
    {
        TapeTransport.Rewinding or TapeTransport.FastForwarding => TapeMotion.Winding,
        TapeTransport.Playing when deck.MotorOn => TapeMotion.Playing,
        TapeTransport.Recording when deck.MotorOn => TapeMotion.Recording,
        _ => TapeMotion.None,
    };

    public static bool IsLive(DeckStatus deck) => deck.Tape?.Format == "LIVE";

    /// <summary>The transport in words. A tape waiting for the machine to start it says so: it is no fault.</summary>
    public static string StateText(DeckStatus deck)
    {
        var transport = deck.Transport switch
        {
            TapeTransport.Playing => "Playing",
            TapeTransport.Recording => "Recording",
            TapeTransport.Rewinding => "Rewinding",
            TapeTransport.FastForwarding => "Fast forwarding",
            _ => "Stopped",
        };
        return deck.Transport is TapeTransport.Playing or TapeTransport.Recording && !deck.MotorOn ? $"{transport}, motor off" : transport;
    }

    /// <summary>The format, a sampled tape's rate and channel, its own title and the machine it is for.</summary>
    public static string Description(TapeMetadata tape) => string.Join(" - ", new[]
    {
        tape.Format,
        tape.SampleRate > 0 ? string.Create(CultureInfo.InvariantCulture, $"{tape.SampleRate / 1000.0:0.###} kHz") : "",
        tape.Channel.Length > 0 ? $"{tape.Channel} channel" : "",
        tape.Title,
        tape.TargetMachine,
    }.Where(t => t.Length > 0));

    /// <summary>Minutes and whole seconds, the minutes running on past 59: "0:00", "90:00".</summary>
    public static string Counter(double seconds)
    {
        var whole = (long)Math.Max(0, Math.Floor(seconds));
        return string.Create(CultureInfo.InvariantCulture, $"{whole / 60}:{whole % 60:00}");
    }

    /// <summary>
    /// Where a bar <paramref name="width"/> pixels long is to be coloured: the
    /// pixels any of whose seconds is at least half signal, as runs.
    /// </summary>
    public static IReadOnlyList<(int Start, int Length)> SignalRuns(ReadOnlySpan<byte> levels, double duration, int width)
    {
        var runs = new List<(int Start, int Length)>();
        if (duration <= 0 || levels.IsEmpty)
        {
            return runs;
        }
        for (var x = 0; x < width; x++)
        {
            var first = Math.Min((int)(x * duration / width), levels.Length);
            var end = Math.Clamp((int)Math.Ceiling((x + 1) * duration / width), first, levels.Length);
            if (levels[first..end].IndexOfAnyInRange(Signal, byte.MaxValue) < 0)
            {
                continue;
            }
            if (runs.Count > 0 && runs[^1].Start + runs[^1].Length == x)
            {
                runs[^1] = (runs[^1].Start, runs[^1].Length + 1);
            }
            else
            {
                runs.Add((x, 1));
            }
        }
        return runs;
    }
}
