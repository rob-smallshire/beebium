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

namespace Beebium.Client.Keyboard;

public enum WireAction
{
    KeyDown,
    KeyUp,
    BreakDown,
    BreakUp,
    /// <summary>Align the guest's Caps Lock to the host's, tapping it only if they differ.</summary>
    CapsLockSync,
}

/// <summary>What reaches the server, in order.</summary>
public readonly record struct WireEvent(WireAction Action, uint IkNumber = 0, bool CapsLockOn = false);

/// <summary>
/// The held-key set and the BBC SHIFT and CTRL derived from it
/// (frontend-modifier-keys.md R1 to R10; client specification 7.2). Pure: it
/// turns host presses and releases into the wire events to send.
/// </summary>
/// <remarks>
/// Each press's modifier facts are decided when it is pressed and frozen.
/// SHIFT and CTRL are never passed through: each is derived over the whole
/// set, forbid over need over the user's own modifier, and only transitions
/// are sent. On a press the modifiers go before the key; on a release, after.
/// </remarks>
public sealed class HeldKeys
{
    private readonly record struct Held(ResolvedKey Key, bool NeedsShift, bool ForbidsShift, bool NeedsCtrl);

    private readonly Dictionary<string, Held> _held = new(StringComparer.Ordinal);
    private bool _shiftSent;
    private bool _ctrlSent;

    public bool IsEmpty => _held.Count == 0;
    public bool IsHeld(string id) => _held.ContainsKey(id);

    /// <summary>A press; one of a key already held sends nothing (R2, R7).</summary>
    public IReadOnlyList<WireEvent> Press(string id, ResolvedKey key)
    {
        var events = new List<WireEvent>();
        if (!_held.TryAdd(id, FactsFor(key)))
        {
            return events;
        }
        Reconcile(events);
        if (key.Role == KeyRole.Matrix)
        {
            events.Add(new WireEvent(WireAction.KeyDown, key.IkNumber));
        }
        else if (key.Role == KeyRole.Break)
        {
            events.Add(new WireEvent(WireAction.BreakDown));
        }
        return events;
    }

    /// <summary>A release; one of a key not held sends nothing (R8).</summary>
    public IReadOnlyList<WireEvent> Release(string id)
    {
        var events = new List<WireEvent>();
        if (_held.Remove(id, out var held))
        {
            AddUp(events, held.Key);
            Reconcile(events);
        }
        return events;
    }

    /// <summary>Everything up, as on focus loss or a host takeover (R4, R5).</summary>
    public IReadOnlyList<WireEvent> ReleaseAll()
    {
        var events = new List<WireEvent>();
        foreach (var held in _held.Values)
        {
            AddUp(events, held.Key);
        }
        _held.Clear();
        Reconcile(events);
        return events;
    }

    private bool IsPhysicallyDown(KeyRole role) => _held.Values.Any(h => h.Key.Role == role);

    private Held FactsFor(ResolvedKey key)
    {
        if (key.Role is KeyRole.Shift or KeyRole.Ctrl)
        {
            return new Held(key, false, false, false);
        }
        if (!key.FromCharacter)
        {
            return new Held(key, key.NeedsShift, false, key.NeedsCtrl);
        }
        // The character decides SHIFT: ride the user's when it already gives
        // the right face, add one when missing, suppress it when wrong (R9).
        var shiftIsDown = IsPhysicallyDown(KeyRole.Shift);
        return new Held(key, key.NeedsShift && !shiftIsDown, !key.NeedsShift && shiftIsDown, false);
    }

    private static void AddUp(List<WireEvent> events, ResolvedKey key)
    {
        if (key.Role == KeyRole.Matrix)
        {
            events.Add(new WireEvent(WireAction.KeyUp, key.IkNumber));
        }
        else if (key.Role == KeyRole.Break)
        {
            events.Add(new WireEvent(WireAction.BreakUp));
        }
    }

    private void Reconcile(List<WireEvent> events)
    {
        var held = _held.Values;
        var shift = !held.Any(h => h.ForbidsShift) && (held.Any(h => h.NeedsShift) || IsPhysicallyDown(KeyRole.Shift));
        var ctrl = held.Any(h => h.NeedsCtrl) || IsPhysicallyDown(KeyRole.Ctrl);
        if (shift != _shiftSent)
        {
            events.Add(new WireEvent(shift ? WireAction.KeyDown : WireAction.KeyUp, BbcKeyTable.ShiftIk));
            _shiftSent = shift;
        }
        if (ctrl != _ctrlSent)
        {
            events.Add(new WireEvent(ctrl ? WireAction.KeyDown : WireAction.KeyUp, BbcKeyTable.CtrlIk));
            _ctrlSent = ctrl;
        }
    }
}
