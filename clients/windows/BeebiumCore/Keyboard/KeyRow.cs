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

/// <summary>One labelled key of a mapping: the host's key, what it is for, and the BBC key it presses.</summary>
public sealed record KeyRow(string HostKey, string Action, string BbcKey, bool BbcShift = false, bool BbcCtrl = false)
{
    /// <summary>The keys a mapping says something of, in its order; those the machine lacks are left out.</summary>
    public static IReadOnlyList<KeyRow> For(MappingFile mapping, BbcKeyTable table) => mapping.Keys
        .Where(e => !string.IsNullOrEmpty(e.Action) && KeyResolver.MachineHasKey(table, e))
        .Select(e => new KeyRow(NameOf(e), e.Action!, e.BbcKey, e.BbcShift, e.BbcCtrl)).ToList();

    /// <summary>A host key as Windows writes a chord.</summary>
    private static string NameOf(MappingEntry entry) => string.Join('+', new[]
    {
        entry.With.HasFlag(HostModifiers.Meta) ? "Win" : null,
        entry.With.HasFlag(HostModifiers.Control) ? "Ctrl" : null,
        entry.With.HasFlag(HostModifiers.Alt) ? "Alt" : null,
        entry.With.HasFlag(HostModifiers.Shift) ? "Shift" : null,
        entry.Code is { } code ? NameOf(code) : $"key {entry.ScanCode}",
    }.OfType<string>());

    private static string NameOf(string code) => code switch
    {
        "Escape" => "Esc",
        "CapsLock" => "Caps Lock",
        "ScrollLock" => "Scroll Lock",
        "NumLock" => "Num Lock",
        "PrintScreen" => "Print Screen",
        "ContextMenu" => "Menu",
        "ShiftLeft" => "Left Shift",
        "ShiftRight" => "Right Shift",
        "ControlLeft" => "Left Ctrl",
        "ControlRight" => "Right Ctrl",
        "AltLeft" => "Left Alt",
        "AltRight" => "Right Alt",
        "MetaLeft" => "Left Win",
        "MetaRight" => "Right Win",
        "Backquote" => "`",
        "Minus" => "-",
        "Equal" => "=",
        "BracketLeft" => "[",
        "BracketRight" => "]",
        "Backslash" => "\\",
        "IntlBackslash" => "\\ (by Left Shift)",
        "Semicolon" => ";",
        "Quote" => "'",
        "Comma" => ",",
        "Period" => ".",
        "Slash" => "/",
        "ArrowUp" => "Up",
        "ArrowDown" => "Down",
        "ArrowLeft" => "Left",
        "ArrowRight" => "Right",
        "PageUp" => "Page Up",
        "PageDown" => "Page Down",
        _ when code.StartsWith("Key", StringComparison.Ordinal) => code[3..],
        _ when code.StartsWith("Digit", StringComparison.Ordinal) => code[5..],
        _ when code.StartsWith("Numpad", StringComparison.Ordinal) => $"Keypad {code[6..]}",
        _ => code,
    };
}
