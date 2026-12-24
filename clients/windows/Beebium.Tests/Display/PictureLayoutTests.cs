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

using Beebium.Client.Display;
using Beebium.Client.Indicators;

namespace Beebium.Tests.Display;

public sealed class PictureLayoutTests
{
    private static Frame Bitmap(uint width = 640) =>
        new() { Width = width, Height = 256, DisplayWidth = 640, DisplayHeight = 256, FieldOrder = FieldOrder.Progressive };

    private static Frame Teletext() =>
        new() { Width = 480, Height = 500, DisplayWidth = 640, DisplayHeight = 500, FieldOrder = FieldOrder.EvenFirst };

    [Fact]
    public void The_window_decides_the_size_and_the_server_the_shape()
    {
        var fit = PictureLayout.Fit(Bitmap(), 2000, 900);       // wide: boxed at the sides
        Assert.Equal(900, fit.Height, 3);
        Assert.Equal(900 * 640 * 0.96 / 512, fit.Width, 3);
        Assert.Equal((2000 - fit.Width) / 2, fit.X, 0.51);

        fit = PictureLayout.Fit(Bitmap(), 400, 900);            // tall: boxed above and below
        Assert.Equal(400, fit.Width, 3);
        Assert.Equal((900 - fit.Height) / 2, fit.Y, 0.51);
    }

    [Fact]
    public void The_picture_and_its_margin_reach_the_windows_edges_at_every_size()
    {
        for (var side = 300; side < 1800; side++)
        {
            var wide = PictureLayout.Fit(Bitmap(), 3000, side);
            Assert.Equal((0, side), (wide.Y, wide.Height));
            var tall = PictureLayout.Fit(Bitmap(), side, 3000);
            Assert.Equal((0, side), (tall.X, tall.Width));
        }
    }

    [Fact]
    public void Changing_mode_keeps_the_pictures_size()
    {
        var (bitmap, teletext) = (PictureLayout.Fit(Bitmap(160), 1200, 700), PictureLayout.Fit(Teletext(), 1200, 700));
        Assert.Equal(bitmap.Height, teletext.Height, 3);
        Assert.InRange(teletext.Width / bitmap.Width, 0.95, 1.05);
    }

    [Fact]
    public void A_split_screen_has_each_band_fill_the_width()
    {
        var frame = Bitmap();
        frame.Regions.Add(new DisplayRegion { StartLine = 0, EndLine = 192, PixelWidth = 320 });
        frame.Regions.Add(new DisplayRegion { StartLine = 192, EndLine = 256, PixelWidth = 640 });
        var bands = PictureLayout.Bands(frame, new PixelRect(10, 20, 600, 512));
        Assert.Equal(
        [
            new PictureBand(new PixelRect(0, 0, 320, 192), new PixelRect(10, 20, 600, 384)),
            new PictureBand(new PixelRect(0, 192, 640, 64), new PixelRect(10, 404, 600, 128)),
        ], bands);
    }

    [Fact]
    public void One_region_or_none_is_the_whole_frame()
    {
        var picture = new PixelRect(0, 0, 600, 512);
        Assert.Equal(new PixelRect(0, 0, 640, 256), Assert.Single(PictureLayout.Bands(Bitmap(), picture)).Source);
    }

    [Fact]
    public void Eight_bands_are_drawn_and_no_line_outside_the_frame()
    {
        var frame = Bitmap();
        for (uint i = 0; i < 9; i++)
        {
            frame.Regions.Add(new DisplayRegion { StartLine = i * 10, EndLine = (i * 10) + 10, PixelWidth = 640 });
        }
        frame.Regions[0].EndLine = 300;
        Assert.Equal(7, PictureLayout.Bands(frame, new PixelRect(0, 0, 600, 512)).Count);
    }

    [Fact]
    public void Nothing_fits_in_no_window() => Assert.Equal(default, PictureLayout.Fit(Bitmap(), 0, 100));

    [Fact]
    public void A_margin_is_the_same_share_of_each_edge()
    {
        var (area, picture) = (PictureLayout.Fit(Bitmap(), 3000, 1000), PictureLayout.Fit(Bitmap(), 3000, 1000, margin: 0.02));
        Assert.Equal((20, 960), (picture.Y, picture.Height));
        Assert.Equal(area.Width * 0.02, picture.X - area.X, 1.0);
        Assert.Equal(area.Width * 0.96, picture.Width, 1.0);
    }

    [Fact]
    public void Bands_meet_on_whole_pixels()
    {
        var frame = Bitmap();
        frame.Regions.Add(new DisplayRegion { StartLine = 0, EndLine = 101, PixelWidth = 320 });
        frame.Regions.Add(new DisplayRegion { StartLine = 101, EndLine = 256, PixelWidth = 640 });
        var picture = PictureLayout.Fit(frame, 3000, 701);
        var bands = PictureLayout.Bands(frame, picture);
        Assert.Equal(Math.Round(bands[1].Target.Y), bands[1].Target.Y);
        Assert.Equal(bands[1].Target.Y, bands[0].Target.Y + bands[0].Target.Height);
        Assert.Equal(picture.Y + picture.Height, bands[1].Target.Y + bands[1].Target.Height);
    }

    [Fact]
    public void Square_pixels_are_about_4_per_cent_wider() =>
        Assert.Equal(1 / 0.96, PictureLayout.Fit(Bitmap(), 3000, 512, pixelAspect: 1).Width / PictureLayout.Fit(Bitmap(), 3000, 512).Width, 0.005);

    [Theory]
    [InlineData("#102030", 0x10, 0x20, 0x30)]
    [InlineData("102030", 15, 15, 15)]
    [InlineData("#12", 15, 15, 15)]
    [InlineData("#gggggg", 15, 15, 15)]
    [InlineData(null, 15, 15, 15)]
    public void A_colour_that_is_none_is_the_default(string? text, byte r, byte g, byte b) =>
        Assert.Equal(new Rgb(r, g, b), new VideoSettings { BoxingColour = text! }.Boxing());

    [Fact]
    public void A_margin_out_of_range_is_brought_into_it() =>
        Assert.Equal((0, 0.1), (new VideoSettings { EdgeMarginPercent = -4 }.Margin(), new VideoSettings { EdgeMarginPercent = 90 }.Margin()));
}
