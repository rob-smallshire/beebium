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

/// <summary>One Windows key message.</summary>
public readonly record struct HostKeyEvent(uint ScanCode, bool IsExtended, uint VirtualKey = 0, bool IsRepeat = false)
{
    public string? Code => ScanCodes.CodeFor(ScanCode, IsExtended);
    public uint NativeCode => ScanCodes.NativeCode(ScanCode, IsExtended);
    /// <summary>The key's physical identity in the held set (R1).</summary>
    public string Id => Code ?? $"scan:{NativeCode:X}";
}

/// <summary>The host's keyboard layout and locks.</summary>
public interface IHostKeyboard
{
    /// <summary>
    /// The character the layout gives a key, ignoring Ctrl (R9): empty for
    /// none. Return and Tab have theirs, by which the catalogue lists them.
    /// </summary>
    string CharacterFor(HostKeyEvent key, bool shift, bool altGr);

    bool IsCapsLockOn { get; }
}

/// <summary>
/// The keyboard path of one machine window: Windows key messages in, wire
/// events out through the attached sender, all on the UI thread (client
/// specification 7.1 to 7.4; frontend-modifier-keys.md).
/// </summary>
/// <remarks>
/// AltGr: a layout that has it delivers the key as a left Ctrl that was never
/// pressed and then the extended Alt, posted together. So a left Ctrl press
/// waits until the messages already posted have been seen: if the extended
/// Alt is next the Ctrl was false and is dropped, else it goes on its way.
/// Under AltGr a key is the character the layout gives it; one with no
/// character (F12) is as if Alt were held.
/// </remarks>
/// <param name="host">The layout and locks.</param>
/// <param name="runAfterPostedInput">Runs an action once the input messages already posted have been handled.</param>
public sealed class KeyboardInput(IHostKeyboard host, Action<Action> runAfterPostedInput)
{
    // Long enough for the MOS to scan the key.
    private static readonly TimeSpan TapHold = TimeSpan.FromMilliseconds(50);
    private const HostModifiers NotTheMachines = HostModifiers.Alt | HostModifiers.Meta;

    private readonly HeldKeys _held = new();
    private readonly Dictionary<string, HostModifiers> _hostModifiersDown = new(StringComparer.Ordinal);
    // SHIFT or CTRL pressed with Alt or Win held: held back until a key the
    // machine takes comes with it, and dropped if none does (R11).
    private readonly Dictionary<string, ResolvedKey> _withheldModifiers = new(StringComparer.Ordinal);
    private HostKeyEvent? _undecidedCtrl;
    private bool _altGrIsDown;
    private BbcKeyTable _table = BbcKeyTable.Empty;
    private Action<IReadOnlyList<WireEvent>>? _send;
    private bool _guestIsReady;

    public MappingFile Mapping { get; private set; } = BuiltInMappings.Logical;

    public bool IsAttached => _send is not null;

    /// <summary>No key pressed is the machine's: the window selects text by the keyboard and the mouse.</summary>
    public bool IsWithheld { get; set; }

    /// <summary>No modifier pressed is the machine's, being a selection's; the other keys are.</summary>
    public bool AreModifiersWithheld { get; set; }

    /// <summary>
    /// Connected: resolve against this server's catalogue, and send there.
    /// The status stream says when the guest is ready.
    /// </summary>
    public void Attach(BbcKeyTable table, Action<IReadOnlyList<WireEvent>> send)
    {
        ReleaseAll();
        _table = table;
        _send = send;
    }

    /// <summary>Disconnected: release what is held, then send nothing more.</summary>
    public void Detach()
    {
        ReleaseAll();
        _send = null;
        _table = BbcKeyTable.Empty;
        _guestIsReady = false;
    }

    /// <summary>Resolve with this mapping from now on; what is down is released first.</summary>
    public void SetMapping(MappingFile mapping)
    {
        ReleaseMachineKeys();
        Mapping = mapping;
        SyncCapsLock();
    }

    /// <summary>
    /// The guest's readiness for input. Becoming ready is a sync point;
    /// between a reset and that, no sync touches the guest's latch, since
    /// the MOS takes a key held then for the filing system choice (7.3).
    /// </summary>
    public void SetGuestReady(bool isReady)
    {
        var becameReady = isReady && !_guestIsReady;
        _guestIsReady = isReady;
        if (becameReady)
        {
            SyncCapsLock();
        }
    }

    /// <summary>Aligns the guest's Caps Lock with the host's, if the mapping asks and the guest is ready.</summary>
    public void SyncCapsLock()
    {
        if (_guestIsReady && Mapping.SynchronizeCapsLock)
        {
            _send?.Invoke([new WireEvent(WireAction.CapsLockSync, 0, host.IsCapsLockOn)]);
        }
    }

    /// <summary>A key went down. True if it was the machine's.</summary>
    public bool KeyPress(HostKeyEvent key)
    {
        if (key.IsRepeat)
        {
            // The MOS repeats keys itself (R7); a held shortcut is not repeated either.
            return IsAttached && (_held.IsHeld(key.Id) || _undecidedCtrl is not null);
        }
        if (_undecidedCtrl is not null && key.Code == "AltRight")
        {
            _undecidedCtrl = null;
            _altGrIsDown = true;
            return IsAttached;
        }
        DecideCtrl();
        if (key.Code == "ControlLeft")
        {
            _undecidedCtrl = key;
            runAfterPostedInput(DecideCtrl);
            return IsAttached;
        }
        return Press(key);
    }

    /// <summary>
    /// Presses a BBC key by its name and lets it go, for a click (client
    /// specification 7.4): one more key of the held set, so that SHIFT and
    /// CTRL are asserted only if they are not down already.
    /// </summary>
    /// <returns>False if there is no such key to press, or Caps Lock is the host's to decide.</returns>
    public async Task<bool> Tap(string bbcKey, bool withShift = false, bool withCtrl = false)
    {
        DecideCtrl();
        if (!IsAttached || (bbcKey == "Caps Lock" && Mapping.SynchronizeCapsLock)
            || KeyResolver.ForBbcKey(_table, bbcKey, withShift, withCtrl) is not { } key)
        {
            return false;
        }
        var id = $"click:{bbcKey}";
        Send(_held.Press(id, key));
        await Task.Delay(TapHold);
        // Nothing to send if all was let go meanwhile.
        Send(_held.Release(id));
        return true;
    }

    /// <summary>A key came up. True if it was the machine's.</summary>
    public bool KeyRelease(HostKeyEvent key)
    {
        DecideCtrl();
        if (key.Code == "AltRight")
        {
            _altGrIsDown = false;
        }
        _hostModifiersDown.Remove(key.Id);
        _withheldModifiers.Remove(key.Id);
        // By identity alone: what the key resolved to was decided at its press.
        return Send(_held.Release(key.Id));
    }

    /// <summary>
    /// Focus loss or a host takeover: everything up, now (R4, R5). Which host
    /// modifiers were down is forgotten; their releases go elsewhere.
    /// </summary>
    public void ReleaseAll()
    {
        _undecidedCtrl = null;
        _altGrIsDown = false;
        _hostModifiersDown.Clear();
        ReleaseMachineKeys();
    }

    /// <summary>
    /// An application shortcut is about to fire: SHIFT and CTRL that reached
    /// the machine on their way down come up. The host's modifiers are still
    /// down, and stay tracked: the chord may be pressed again.
    /// </summary>
    public void YieldToWindow() => ReleaseMachineKeys();

    private void DecideCtrl()
    {
        if (_undecidedCtrl is { } ctrl)
        {
            _undecidedCtrl = null;
            Press(ctrl);
        }
    }

    private bool Press(HostKeyEvent key)
    {
        var modifier = HostModifierCodes.ModifierFor(key.Code);
        var hostKey = HostKeyFor(key);
        // Tracked before anything is resolved, mapped or not: a later key's
        // `with` is decided by it.
        if (modifier != HostModifiers.None)
        {
            _hostModifiersDown[key.Id] = modifier;
        }
        if (_send is null || IsWithheld || (AreModifiersWithheld && modifier != HostModifiers.None))
        {
            return false;
        }
        var resolved = KeyResolver.Resolve(Mapping, _table, hostKey);
        if ((hostKey.Modifiers & NotTheMachines) != 0)
        {
            if (modifier != HostModifiers.None)
            {
                if (resolved is { Role: not KeyRole.SwitchedOff } withheld)
                {
                    _withheldModifiers[key.Id] = withheld;
                }
                return false;
            }
            if (!IsBoundWithAltOrWin(key))
            {
                return false;  // the window's, or the desktop's
            }
        }
        // A synchronised Caps Lock is a toggle with its own path, never a
        // held key (7.3).
        if (key.Code == "CapsLock" && Mapping.SynchronizeCapsLock)
        {
            SyncCapsLock();
            return true;
        }
        if (resolved is not { } bbcKey)
        {
            return false;
        }
        if (bbcKey.Role == KeyRole.SwitchedOff)
        {
            return true;
        }
        foreach (var (id, withheld) in _withheldModifiers)
        {
            Send(_held.Press(id, withheld));
        }
        _withheldModifiers.Clear();
        Send(_held.Press(key.Id, bbcKey));
        return true;
    }

    private HostKey HostKeyFor(HostKeyEvent key)
    {
        var modifiers = _hostModifiersDown.Values.Aggregate(HostModifiers.None, (all, one) => all | one);
        var text = host.CharacterFor(key, modifiers.HasFlag(HostModifiers.Shift), _altGrIsDown);
        if (_altGrIsDown && text.Length == 0 && HostModifierCodes.ModifierFor(key.Code) == HostModifiers.None)
        {
            modifiers |= HostModifiers.Alt;
        }
        return new HostKey(key.Code, key.NativeCode, modifiers, text);
    }

    private bool IsBoundWithAltOrWin(HostKeyEvent key) => Mapping.Keys.Any(entry =>
        entry.Code is not null && entry.Code == key.Code && (entry.With & NotTheMachines) != 0
        && KeyResolver.MachineHasKey(_table, entry));

    private void ReleaseMachineKeys()
    {
        _withheldModifiers.Clear();
        Send(_held.ReleaseAll());
    }

    private bool Send(IReadOnlyList<WireEvent> events)
    {
        if (events.Count == 0)
        {
            return false;
        }
        _send?.Invoke(events);
        return true;
    }
}
