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

using System.Runtime.Versioning;
using Beebium.Client.Keyboard;

namespace Beebium.Tests.Keyboard;

/// <summary>A fact about Windows itself, skipped elsewhere.</summary>
[AttributeUsage(AttributeTargets.Method)]
public sealed class WindowsFactAttribute : FactAttribute
{
    public WindowsFactAttribute()
    {
        if (!OperatingSystem.IsWindows())
        {
            Skip = "Needs Windows.";
        }
    }
}

[SupportedOSPlatform("windows")]
public sealed class WindowsKeyboardTests
{
    private const uint VkTab = 0x09, VkReturn = 0x0D, VkF1 = 0x70;

    [WindowsFact]
    public void Return_and_Tab_have_the_characters_the_catalogue_knows_them_by()
    {
        var keyboard = new WindowsKeyboard();
        Assert.Equal("\r", keyboard.CharacterFor(new HostKeyEvent(0x1C, false, VkReturn), shift: false, altGr: false));
        Assert.Equal("\t", keyboard.CharacterFor(new HostKeyEvent(0x0F, false, VkTab), shift: false, altGr: false));
    }

    [WindowsFact]
    public void A_function_key_has_no_character() =>
        Assert.Equal("", new WindowsKeyboard().CharacterFor(new HostKeyEvent(0x3B, false, VkF1), shift: false, altGr: false));
}
