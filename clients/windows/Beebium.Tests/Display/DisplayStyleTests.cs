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

using Beebium.Client.Application;
using Beebium.Client.Display;
using Beebium.Client.Indicators;

namespace Beebium.Tests.Display;

public sealed class DisplayStyleTests
{
    private static readonly VideoSettings Debug = new() { StyleId = "debug", EdgeMarginPercent = 5, Pixels = PixelShape.Crisp };

    private static Frame Bordered() => new()
    {
        Width = 320, Height = 256, DisplayWidth = 640, DisplayHeight = 256, FieldOrder = FieldOrder.Progressive,
        LeftBorder = 64, RightBorder = 32, TopBorder = 40, BottomBorder = 24,
    };

    [Fact]
    public void Standard_is_the_picture_in_its_edge_margin()
    {
        var plan = DisplayStyle.Standard.Plan(Bordered(), 3000, 1000, VideoSettings.Default with { EdgeMarginColour = "#010203" });
        Assert.Equal((20, 960), (plan.Picture.Y, plan.Picture.Height));
        var (area, colour) = Assert.Single(plan.Surround);
        Assert.Equal((0, 1000, new Rgb(1, 2, 3)), (area.Y, area.Height, colour));
    }

    [Fact]
    public void Debug_fits_the_machines_borders_too_each_in_its_own_colour()
    {
        // 736 by 320 lines, doubled to 640, at one pixel to one with room at the sides.
        var plan = Debug.Style().Plan(Bordered(), 936, 640, Debug);
        Assert.Equal(new PixelRect(164, 80, 640, 512), plan.Picture);
        Assert.Equal(
        [
            (new PixelRect(100, 0, 736, 80), new Rgb(0, 0, 128)),
            (new PixelRect(100, 592, 736, 48), new Rgb(128, 128, 0)),
            (new PixelRect(100, 80, 64, 512), new Rgb(128, 0, 0)),
            (new PixelRect(804, 80, 32, 512), new Rgb(0, 128, 0)),
        ], plan.Surround);
    }

    [Fact]
    public void Debug_without_borders_is_Standard_without_a_margin()
    {
        var frame = Bordered();
        frame.LeftBorder = frame.RightBorder = frame.TopBorder = frame.BottomBorder = 0;
        Assert.Equal(DisplayStyle.Standard.Plan(frame, 1501, 901, Debug with { EdgeMarginPercent = 0 }).Picture, Debug.Style().Plan(frame, 1501, 901, Debug).Picture);
    }

    [Fact]
    public void The_mouse_is_over_the_picture_where_the_style_puts_it()
    {
        var mapping = new PictureMapping(Bordered(), 936, 640, Debug);
        Assert.Null(mapping.FrameAt(163, 300));
        Assert.Equal(new FramePoint(0, 0), mapping.FrameAt(164, 80));
        Assert.Equal(new PixelRect(164, 80, 16, 16), mapping.OnDrawable(new() { Width = 8, Height = 8 }));
    }

    [Theory]
    [InlineData("crt-of-a-later-version")]
    [InlineData("")]
    [InlineData(null)]
    public void A_style_this_client_has_not_is_Standard(string? id) =>
        Assert.Same(DisplayStyle.Standard, new VideoSettings { StyleId = id! }.Style());

    [Fact]
    public void A_style_is_remembered_and_settings_from_before_there_were_any_are_Standard()
    {
        var filepath = Path.GetTempFileName();
        try
        {
            new ClientSettings { Video = Debug }.Save(filepath);
            Assert.Equal(Debug, ClientSettings.Load(filepath, Assert.Fail).Video);
            File.WriteAllText(filepath, """{ "video": { "pixels": "crisp" } }""");
            var video = ClientSettings.Load(filepath, Assert.Fail).Video;
            Assert.Equal((DisplayStyle.Standard, PixelShape.Crisp), (video.Style(), video.Pixels));
        }
        finally
        {
            File.Delete(filepath);
        }
    }
}
