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

using System.Text.Json.Nodes;
using Beebium.Client.Presets;

namespace Beebium.Tests.Presets;

/// <summary>The keyboard links and the Econet station, each one value seen several ways.</summary>
public class StartupTests
{
    private static readonly LinksLayout Layout = LinksLayout.From(Schemas.ModelB)!;

    private static StartupLinks Links(string json) => StartupLinks.Read(Layout, JsonNode.Parse(json));

    [Theory]
    [InlineData("{}", 0xFF)]
    [InlineData("null", 0xFF)]
    [InlineData("""{"screen_mode": 3, "auto_boot": true}""", 0xF3)]
    [InlineData("""{"links": 135}""", 135)]
    public void The_links_are_a_byte(string json, int value) => Assert.Equal(value, Links(json).Value);

    [Fact]
    public void A_link_is_made_when_its_bit_is_clear()
    {
        var links = Links("{}").WithLink(7, isMade: true);
        Assert.Equal(0x7F, links.Value);
        Assert.True(links.IsLinkMade(7));
        Assert.Equal(0x70, links.WithScreenMode(0).WithAutoBoot(true).Value);
        Assert.Equal((0, true), (links.WithScreenMode(0).ScreenMode, links.WithAutoBoot(true).IsAutoBoot));
    }

    [Fact]
    public void They_are_written_as_mode_and_boot_until_another_link_is_made()
    {
        var links = Links("{}").WithScreenMode(3).WithAutoBoot(true);
        Schemas.AssertJson("""{"screen_mode": 3, "auto_boot": true}""", links.ToJson());
        Schemas.AssertJson("""{"links": 179}""", links.WithLink(6, isMade: true).ToJson());
    }

    [Theory]
    [InlineData("87", true, 0x87)]
    [InlineData("&f3", true, 0xF3)]
    [InlineData("1FF", true, null)]
    [InlineData("zz", true, null)]
    [InlineData("135", false, 135)]
    [InlineData("256", false, null)]
    [InlineData("", false, null)]
    public void A_typed_byte_is_taken_when_it_is_one(string text, bool isHex, int? value) =>
        Assert.Equal(value, isHex ? StartupLinks.ParseHex(text) : StartupLinks.ParseDecimal(text));

    [Theory]
    [InlineData("254", StationMode.Number, 254, 1, 253)]
    [InlineData("\"auto\"", StationMode.Automatic, 1, 1, 253)]
    [InlineData("\"auto:10-20\"", StationMode.Range, 1, 10, 20)]
    public void A_station_is_a_number_or_chosen(string json, StationMode mode, int number, int low, int high)
    {
        var station = EconetStation.Read(JsonNode.Parse(json), StationLimits.From(Schemas.ModelB));
        Assert.Equal(new EconetStation(mode, number, low, high), station);
        Schemas.AssertJson(json, station.ToJson());
    }

    [Theory]
    [InlineData("300", 254)]
    [InlineData("0", 1)]
    [InlineData(" 7 ", 7)]
    [InlineData("seven", 99)]
    public void A_typed_station_is_kept_in_range(string text, int expected) =>
        Assert.Equal(expected, StationLimits.From(Schemas.ModelB).Read(text, was: 99));
}
