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
using Beebium.Client.Display;
using Beebium.Client.Selection;
using Beebium.Tests.Support;
using Google.Protobuf;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Selection;

public sealed class ScreenSelectionTests
{
    // Drawn at one pixel to one, but for the lines, which are doubled.
    private static readonly VideoSettings Video = new() { Pixels = PixelShape.Crisp, EdgeMarginPercent = 0 };

    private static Frame Picture(ulong number) => new()
    {
        FrameNumber = number, Width = 64, Height = 32, DisplayWidth = 64, DisplayHeight = 32, FieldOrder = FieldOrder.Progressive, Pixels = ByteString.CopyFrom(new byte[64 * 32 * 4]),
    };

    private static void With(Func<FakeBeebiumServer, MachineSession, ScreenSelection, Task> body) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        server.Held = new()
        {
            HoldId = 5, Frame = Picture(9),
            Geometry = new() { Bands = { new ScreenBandGeometry { Bottom = 32, CellWidth = 8, CellHeight = 8, ColumnPitch = 8, RowPitch = 8 } } },
        };
        server.ScreenText = new() { Supported = true, Text = "ABCDEFGH", Runs = { new ScreenTextRun { Text = "ABCDEFGH", CellWidth = 8, CellHeight = 8, Bounds = new() { Width = 64, Height = 8 } } } };
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        await session.Connect(server.Endpoint);
        server.Push(Picture(1));
        await Until(() => session.Frames.Showing is not null, "a frame");
        var selection = new ScreenSelection(session, () => true, _ => { });
        selection.SetView(64, 64, Video);
        await body(server, session, selection);
        session.Disconnect();
    });

    [Fact]
    public void A_selection_shows_the_still_it_reads_until_it_is_ended() => With(async (server, session, selection) =>
    {
        Assert.False(selection.Begin(200, 1, Interpretation.Rows));
        Assert.True(selection.Begin(9, 1, Interpretation.Rows));
        await Until(() => session.Frames.Showing!.FrameNumber == 9, "the still");
        selection.MoveTo(30, 1);
        server.Push(Picture(10));
        await Until(() => selection.Overlay()!.Text is [{ Width: 24 }], "the highlight");
        Assert.Equal(new PixelRect(8, 0, 24, 16), Assert.Single(selection.Overlay()!.Text));
        Assert.Equal(9u, session.Frames.Showing!.FrameNumber);

        // Asked for before the drag's last reading or after, a copy is of the selection.
        Assert.Equal(new ScreenCopy("BCD", null), await selection.Copy(Interpretation.Rows));
        Assert.True(selection.IsSelecting);

        selection.Cancel();
        await Until(() => session.Frames.Showing!.FrameNumber == 10, "the machine's own picture");
        await Until(() => server.Asked.OfType<ReleaseScreenRequest>().Any(r => r.HoldId == 5), "the release");
        Assert.Null(selection.Overlay());
        Assert.All(server.Asked.OfType<GetScreenTextRequest>(), r => Assert.Equal((5ul, ScreenTextCharacters.Displayed), (r.HoldId, r.Characters)));
    });

    [Fact]
    public void A_copy_asked_for_before_the_screen_is_held_waits_for_it() => With(async (_, _, selection) =>
    {
        selection.Begin(1, 1, Interpretation.Rows);
        selection.MoveTo(9, 1);
        Assert.Equal("AB", (await selection.Copy(Interpretation.Rows)).Text);
    });

    [Fact]
    public void A_selection_ended_before_the_screen_is_held_lets_it_go() => With(async (server, _, selection) =>
    {
        selection.Begin(1, 1, Interpretation.Rows);
        selection.Cancel();
        await Until(() => server.Asked.OfType<ReleaseScreenRequest>().Any(), "the release");
    });

    [Fact]
    public void With_nothing_selected_the_whole_screen_is_copied_and_a_blank_one_is_not() => With(async (server, _, selection) =>
    {
        Assert.Equal("ABCDEFGH", (await selection.Copy(Interpretation.Columns)).Text);
        var request = Assert.Single(server.Asked.OfType<GetScreenTextRequest>());
        Assert.Equal((false, null, ScreenTextSearch.Aligned), (request.HasHoldId, request.Region, request.Search));
        server.ScreenText = new() { Supported = true, Text = "\n\n" };
        Assert.Equal(default, await selection.Copy(Interpretation.Rows));
    });

    [Fact]
    public void A_hold_the_server_has_dropped_ends_the_selection() => With(async (server, session, selection) =>
    {
        selection.Begin(1, 1, Interpretation.Rows);
        await Until(() => session.Frames.Showing!.FrameNumber == 9 && selection.Overlay()!.Text.Count > 0, "the still");
        server.ScreenText = null;
        Assert.Contains("Select the text again", (await selection.Copy(Interpretation.Rows)).Problem, StringComparison.Ordinal);
        Assert.False(selection.IsSelecting);
    });
}
