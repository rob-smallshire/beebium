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
using Beebium.Client.Indicators;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Indicators;

public sealed class IndicatorTests
{
    [Fact]
    public void The_LEDs_are_those_the_server_lists_in_its_order() => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Indicators.Indicators.Add(new IndicatorInfo { Name = "zebra", Metadata = { ["label"] = "ZEBRA", ["color"] = "#102030" } });
        server.Indicators.Indicators.Add(new IndicatorInfo { Name = "aardvark" });
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var indicators = new SessionIndicators(session, _ => { });
        var changes = new List<string>();
        indicators.ValueChanged += (name, value) => changes.Add($"{name} {value}");
        await session.Connect(server.Endpoint);
        await Until(() => indicators.Leds.Count > 0, "the list");
        Assert.Equal([new Led("zebra", "ZEBRA", new Rgb(0x10, 0x20, 0x30)), new Led("aardvark", "aardvark", Rgb.Grey)], indicators.Leds);

        server.Push(new IndicatorUpdate { Values = { ["zebra"] = 90, ["aardvark"] = 0 } });
        server.Push(new IndicatorUpdate { Values = { ["zebra"] = 90, ["aardvark"] = 900 } });
        await Until(() => indicators.Value("aardvark") > 0, "the values");
        Assert.Equal(["zebra 90", "aardvark 255"], changes);
        Assert.Equal(0, indicators.Value("another"));
        session.Disconnect();
    });

    [Theory]
    [InlineData("#ff8000", 255, 128, 0)]
    [InlineData("rgb(1, 2, 3)", 1, 2, 3)]
    [InlineData("hsl(120, 100%, 50%)", 0, 255, 0)]
    [InlineData("hsl(0, 0%, 100%)", 255, 255, 255)]
    [InlineData("puce", 128, 128, 128)]
    [InlineData("#ff", 128, 128, 128)]
    [InlineData("rgb(1)", 128, 128, 128)]
    [InlineData("", 128, 128, 128)]
    public void Colours_are_read_in_each_form(string text, byte r, byte g, byte b) => Assert.Equal(new Rgb(r, g, b), LedColour.Parse(text));

    [Fact]
    public void A_wavelength_has_its_hue_and_its_outline_is_darker()
    {
        var (red, green, blue) = (LedColour.Parse("625nm"), LedColour.Parse("568nm"), LedColour.Parse("470nm"));
        Assert.True(red.R > 200 && red.R > 1.5 * red.G && red.R > 2 * red.B, $"{red}");
        Assert.True(green.G > green.R && green.G > 2 * green.B, $"{green}");
        Assert.True(blue.B > 200 && blue.B > blue.R, $"{blue}");
        Assert.True(LedColour.Outline(red).R < red.R);
    }
}
