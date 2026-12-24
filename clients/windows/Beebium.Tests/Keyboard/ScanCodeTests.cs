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

using Beebium.Client.Keyboard;

namespace Beebium.Tests.Keyboard;

public sealed class ScanCodeTests
{
    [Theory]
    [InlineData(0x1E, false, "KeyA")]
    [InlineData(0x32, false, "KeyM")]
    [InlineData(0x0A, false, "Digit9")]
    [InlineData(0x0B, false, "Digit0")]
    [InlineData(0x44, false, "F10")]
    [InlineData(0x57, false, "F11")]
    [InlineData(0x58, false, "F12")]
    [InlineData(0x1D, false, "ControlLeft")]
    [InlineData(0x1D, true, "ControlRight")]
    [InlineData(0x38, true, "AltRight")]
    [InlineData(0x1C, true, "NumpadEnter")]
    [InlineData(0x48, true, "ArrowUp")]
    [InlineData(0x48, false, "Numpad8")]
    [InlineData(0x36, true, "ShiftRight")]   // as some messages have it
    [InlineData(0x45, false, "Pause")]
    [InlineData(0x46, true, "Pause")]        // Ctrl+Pause arrives as Ctrl+Break
    [InlineData(0x45, true, "NumLock")]
    [InlineData(0x56, false, "IntlBackslash")]
    public void A_scan_code_and_its_extended_flag_name_the_position(uint scanCode, bool extended, string code) =>
        Assert.Equal(code, ScanCodes.CodeFor(scanCode, extended));

    [Fact]
    public void An_unknown_key_has_no_code() => Assert.Null(ScanCodes.CodeFor(0x7F, true));

    [Fact]
    public void Every_position_the_built_ins_name_is_in_the_table_but_two_no_PC_keyboard_has()
    {
        var named = BuiltInMappings.All.SelectMany(m => m.Keys).Select(k => k.Code).OfType<string>();
        Assert.Equal(["NumpadBackspace", "NumpadHash"], named.Except(ScanCodes.All.Values).Order(StringComparer.Ordinal));
    }
}
