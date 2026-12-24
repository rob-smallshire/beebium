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
using Grpc.Core;

namespace Beebium.Client.Selection;

/// <summary>What of the drawable shows a selection, in device pixels, from the back to the front.</summary>
/// <param name="Range">What is selected.</param>
/// <param name="Text">The characters a copy will take.</param>
/// <param name="Marquee">The rectangle drawn, when it is that which selects.</param>
public sealed record SelectionOverlay(Interpretation Interpretation, IReadOnlyList<PixelRect> Range, IReadOnlyList<PixelRect> Text, PixelRect? Marquee)
{
    /// <summary>A place for a label of this size that covers none of the selection, if there is one, within the drawable.</summary>
    public PixelRect LabelPlace(double width, double height, double drawableWidth, double drawableHeight, double gap)
    {
        var all = Range.Concat(Text).Concat(Marquee is { } m ? [m] : []).DefaultIfEmpty().ToList();
        var (top, bottom) = (all.Min(r => r.Y), all.Max(r => r.Y + r.Height));
        var x = Math.Clamp(all.Min(r => r.X), 0, Math.Max(0, drawableWidth - width));
        var y = top - gap - height >= 0 ? top - gap - height : bottom + gap + height <= drawableHeight ? bottom + gap : 0;
        return new(x, y, width, height);
    }
}

/// <summary>What came of a copy: the text, or why there is none; neither when there was nothing to copy.</summary>
public readonly record struct ScreenCopy(string? Text, string? Problem);

/// <summary>
/// Selecting text on a machine's screen and copying it (client specification
/// 6.5). A selection holds the screen on the server and shows that still,
/// the machine running on behind it; the server reads the text of it.
/// </summary>
/// <param name="copiesDisplayed">Whether Mode 7 is copied as displayed: asked at each reading.</param>
public sealed class ScreenSelection(MachineSession session, Func<bool> copiesDisplayed, Action<string> log)
{
    private Held? _held;

    /// <summary>One selection, from its beginning to its end.</summary>
    private sealed class Held(Frame frame)
    {
        public Frame Frame = frame;
        public (double X, double Y) From, To;
        public FramePoint Anchor, Focus;
        public Interpretation Interpretation;
        public ulong Id;
        public ScreenGeometry Grid = new();
        public Task Asked = Task.CompletedTask;
        public IReadOnlyList<PixelRegion> Read = [];
        public bool IsReading, IsReadStale;
        public ScreenBandGeometry? Band => SelectionGeometry.BandFor(Grid, Math.Min(Anchor.Y, Focus.Y));
    }

    private (double Width, double Height, VideoSettings Video) _view = (0, 0, VideoSettings.Default);

    public event Action? Changed;

    public bool IsSelecting => _held is not null;
    public Interpretation Interpretation => _held?.Interpretation ?? Interpretation.Rows;

    /// <summary>Where the picture is drawn: a selection stays on its text as the window changes.</summary>
    public void SetView(double width, double height, VideoSettings video)
    {
        _view = (width, height, video);
        Changed?.Invoke();
    }

    /// <summary>The pixel of the picture shown at a point of the drawable; null off it.</summary>
    public FramePoint? FrameAt(double x, double y) => session.Frames.Showing is { } frame ? Mapping(frame).FrameAt(x, y) : null;

    /// <summary>Starts a selection at a point of the drawable, ending any other.</summary>
    /// <returns>False outside the picture, or when there is none.</returns>
    public bool Begin(double x, double y, Interpretation interpretation)
    {
        if (session.Link is not { } link || session.Frames.Showing is not { } frame || Mapping(frame).FrameAt(x, y) is not { } point)
        {
            return false;
        }
        Cancel();
        // Still at once, so that nothing moves while the hold is asked for.
        session.Frames.Freeze();
        var held = _held = new Held(frame) { From = (x, y), To = (x, y), Anchor = point, Focus = point, Interpretation = interpretation };
        held.Asked = Hold(link, held);
        Changed?.Invoke();
        return true;
    }

    /// <summary>The drag's end moved; one outside the picture stays where it was.</summary>
    public void MoveTo(double x, double y)
    {
        if (_held is { } held && Mapping(held.Frame).FrameAt(x, y) is { } point)
        {
            (held.To, held.Focus) = ((x, y), point);
            Refresh(held);
        }
    }

    public void Interpret(Interpretation interpretation)
    {
        if (_held is { } held && held.Interpretation != interpretation)
        {
            held.Interpretation = interpretation;
            held.Read = [];
            Refresh(held);
        }
    }

    /// <summary>Ends the selection and shows the machine as it is.</summary>
    public void Cancel()
    {
        if (_held is not { } held)
        {
            return;
        }
        _held = null;
        Release(held.Id);
        session.Frames.Resume();
        Changed?.Invoke();
    }

    /// <summary>The text of the selection read so, or of the whole screen as it is when there is none.</summary>
    public async Task<ScreenCopy> Copy(Interpretation interpretation)
    {
        if (_held is { } held)
        {
            await held.Asked;
            if (_held != held)
            {
                return new(null, "The machine could not hold its screen to be read.");
            }
            var (_, text, problem) = await Read(held, interpretation);
            return Copied(text, problem);
        }
        if (session.Link is not { } link)
        {
            return default;
        }
        // The rows and the columns of a whole screen are the same text.
        var reply = await Ask(link, Request(interpretation));
        return Copied(reply.Value?.Text ?? "", reply.Value is null ? reply.Failure : null);
    }

    public SelectionOverlay? Overlay()
    {
        if (_held is not { } held)
        {
            return null;
        }
        var mapping = Mapping(held.Frame);
        var range = SelectionGeometry.Range(held.Interpretation, held.Anchor, held.Focus, held.Band, held.Frame.Width);
        return new(held.Interpretation, range.Select(mapping.OnDrawable).ToList(), held.Read.Select(mapping.OnDrawable).ToList(),
            held.Interpretation == Interpretation.Anywhere
                ? mapping.OnDrawable(SelectionGeometry.RegionFor(held.Interpretation, held.Anchor, held.Focus, null, held.Frame.Width)) : null);
    }

    private static ScreenCopy Copied(string text, string? problem) =>
        problem is not null ? new(null, problem) : text.Trim('\n').Length == 0 ? default : new(text, null);

    private static VideoService.VideoServiceClient Service(SessionLink link) => new(link.Channel);

    private PictureMapping Mapping(Frame frame) => new(frame, _view.Width, _view.Height, _view.Video);

    private Task<Reply<ScreenText>> Ask(SessionLink link, GetScreenTextRequest request) => link.Ask(o => Service(link).GetScreenTextAsync(request, o), log);

    private GetScreenTextRequest Request(Interpretation interpretation) => new()
    {
        Search = interpretation == Interpretation.Anywhere ? ScreenTextSearch.Anywhere : ScreenTextSearch.Aligned,
        Layout = ScreenTextLayout.Rows,
        Characters = copiesDisplayed() ? ScreenTextCharacters.Displayed : ScreenTextCharacters.Codes,
    };

    private async Task Hold(SessionLink link, Held held)
    {
        var reply = await link.Ask(o => Service(link).HoldScreenAsync(new() { IncludeFrame = true }, o), log);
        if (reply.Value is not { } hold)
        {
            if (_held == held)
            {
                // The screen as it now is would not be what the picture shows.
                Cancel();
            }
            return;
        }
        if (_held != held)
        {
            Release(hold.HoldId);
            return;
        }
        (held.Id, held.Grid) = (hold.HoldId, hold.Geometry ?? new());
        if (hold.Frame is not null && VideoFrame.From(hold.Frame) is { } still)
        {
            // A frame or two later than the one the drag began on: that is the one to be read.
            held.Frame = still.Header;
            session.Frames.ShowStill(still);
            var mapping = Mapping(held.Frame);
            held.Anchor = mapping.FrameAt(held.From.X, held.From.Y) ?? held.Anchor;
            held.Focus = mapping.FrameAt(held.To.X, held.To.Y) ?? held.Focus;
        }
        Refresh(held);
    }

    private void Release(ulong id)
    {
        if (id != 0 && session.Link is { } link)
        {
            _ = link.Ask(o => Service(link).ReleaseScreenAsync(new() { HoldId = id }, o), log);
        }
    }

    private void Refresh(Held held)
    {
        Changed?.Invoke();
        held.IsReadStale = true;
        if (held.Id != 0 && !held.IsReading)
        {
            _ = ReadShown(held);
        }
    }

    // One reading at a time, the last of them of the selection as it is: a drag asks for more than can be answered.
    private async Task ReadShown(Held held)
    {
        held.IsReading = true;
        while (held.IsReadStale && _held == held)
        {
            held.IsReadStale = false;
            var interpretation = held.Interpretation;
            var (runs, _, problem) = await Read(held, interpretation);
            if (_held == held && problem is null && interpretation == held.Interpretation)
            {
                held.Read = SelectionGeometry.CellsRead(runs);
                Changed?.Invoke();
            }
        }
        held.IsReading = false;
    }

    private async Task<(IReadOnlyList<ScreenTextRun> Runs, string Text, string? Problem)> Read(Held held, Interpretation interpretation)
    {
        if (session.Link is not { } link)
        {
            return ([], "", "The connection to the machine was lost.");
        }
        var (band, anchor, focus) = (held.Band, held.Anchor, held.Focus);
        var request = Request(interpretation);
        (request.HoldId, request.Region) = (held.Id, SelectionGeometry.RegionFor(interpretation, anchor, focus, band, held.Frame.Width));
        var reply = await Ask(link, request);
        if (reply.Value is not { } text)
        {
            if (reply.Code == StatusCode.NotFound && _held == held)
            {
                // The server keeps no screen for ever.
                Cancel();
                return ([], "", "The machine held its screen for as long as it could. Select the text again.");
            }
            return ([], "", reply.Failure);
        }
        if (interpretation != Interpretation.Rows || band is null)
        {
            return (text.Runs, text.Text, null);
        }
        var (runs, trimmed) = SelectionGeometry.Trim(text.Runs, band, SelectionGeometry.FlowOf(anchor, focus, band));
        return (runs, trimmed, null);
    }
}
