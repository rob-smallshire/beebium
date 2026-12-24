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

/// <summary>
/// The W3C UI Events <c>code</c> of a key from its Windows scan code and
/// extended flag, the physical identity the mapping files key on
/// (docs/keyboard-mapping-files.md 3.1).
/// </summary>
/// <remarks>
/// The rows are the Windows column of Chromium's
/// ui/events/keycodes/dom/dom_code_data.inc at commit
/// 863ae6f44a6d93d0aaa3674b0554f4a9298d5fd1, for the codes a keyboard
/// produces, with two that Windows' messages add: the right Shift with the
/// extended flag set, and Ctrl+Pause, which arrives as Ctrl+Break.
/// </remarks>
public static class ScanCodes
{
    /// <summary>The bit a windows platform entry's scanCode carries for an extended key (3.4).</summary>
    public const uint ExtendedBit = 0x100;

    private static readonly Dictionary<uint, string> Codes = Build();

    /// <summary>The code, or null for a key that has none.</summary>
    public static string? CodeFor(uint scanCode, bool extended) =>
        Codes.GetValueOrDefault(NativeCode(scanCode, extended));

    /// <summary>The scan code with the extended flag in bit 8, as the mapping files write it.</summary>
    public static uint NativeCode(uint scanCode, bool extended) =>
        (scanCode & 0xFF) | (extended ? ExtendedBit : 0);

    /// <summary>Every native code in the table with its W3C code.</summary>
    public static IReadOnlyDictionary<uint, string> All => Codes;

    private static Dictionary<uint, string> Build()
    {
        var codes = new Dictionary<uint, string>
        {
            [0x01] = "Escape", [0x0B] = "Digit0", [0x0C] = "Minus", [0x0D] = "Equal",
            [0x0E] = "Backspace", [0x0F] = "Tab", [0x1A] = "BracketLeft", [0x1B] = "BracketRight",
            [0x1C] = "Enter", [0x1D] = "ControlLeft", [0x27] = "Semicolon", [0x28] = "Quote",
            [0x29] = "Backquote", [0x2A] = "ShiftLeft", [0x2B] = "Backslash", [0x33] = "Comma",
            [0x34] = "Period", [0x35] = "Slash", [0x36] = "ShiftRight", [0x37] = "NumpadMultiply",
            [0x38] = "AltLeft", [0x39] = "Space", [0x3A] = "CapsLock",
            // The key messages have Pause plain and Num Lock extended.
            [0x45] = "Pause", [0x46] = "ScrollLock",
            [0x47] = "Numpad7", [0x48] = "Numpad8", [0x49] = "Numpad9", [0x4A] = "NumpadSubtract",
            [0x4B] = "Numpad4", [0x4C] = "Numpad5", [0x4D] = "Numpad6", [0x4E] = "NumpadAdd",
            [0x4F] = "Numpad1", [0x50] = "Numpad2", [0x51] = "Numpad3", [0x52] = "Numpad0",
            [0x53] = "NumpadDecimal", [0x56] = "IntlBackslash", [0x57] = "F11", [0x58] = "F12",
            [0x59] = "NumpadEqual", [0x70] = "KanaMode", [0x73] = "IntlRo", [0x76] = "F24",
            [0x79] = "Convert", [0x7B] = "NonConvert", [0x7D] = "IntlYen", [0x7E] = "NumpadComma",
            [0x11C] = "NumpadEnter", [0x11D] = "ControlRight", [0x135] = "NumpadDivide",
            [0x136] = "ShiftRight", [0x137] = "PrintScreen", [0x138] = "AltRight",
            [0x145] = "NumLock", [0x146] = "Pause", [0x147] = "Home", [0x148] = "ArrowUp",
            [0x149] = "PageUp", [0x14B] = "ArrowLeft", [0x14D] = "ArrowRight", [0x14F] = "End",
            [0x150] = "ArrowDown", [0x151] = "PageDown", [0x152] = "Insert", [0x153] = "Delete",
            [0x15B] = "MetaLeft", [0x15C] = "MetaRight", [0x15D] = "ContextMenu",
        };
        for (uint i = 0; i < 9; i++)
        {
            codes[0x02 + i] = $"Digit{i + 1}";
        }
        for (uint i = 0; i < 10; i++)
        {
            codes[0x3B + i] = $"F{i + 1}";
        }
        for (uint i = 0; i < 11; i++)
        {
            codes[0x64 + i] = $"F{i + 13}";
        }
        foreach (var (first, letters) in new[] { (0x10u, "QWERTYUIOP"), (0x1Eu, "ASDFGHJKL"), (0x2Cu, "ZXCVBNM") })
        {
            for (var i = 0; i < letters.Length; i++)
            {
                codes[first + (uint)i] = $"Key{letters[i]}";
            }
        }
        return codes;
    }
}
