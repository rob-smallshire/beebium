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
using Microsoft.Graphics.Canvas;
using Beebium.Client.Selection;
using Microsoft.Graphics.Canvas.Text;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI;
using Windows.Foundation;
using Windows.Graphics.DirectX;

namespace Beebium;

/// <summary>
/// Draws the frames on a thread of its own into a swap chain, on a frame's
/// arrival or a change of size and never from a display-linked callback,
/// which stops when the screen sleeps (client specification 6.1).
/// </summary>
internal sealed class DisplayRenderer : IDisposable
{
    private readonly record struct Size(double Width, double Height, float Dpi)
    {
        public float PixelWidth => (float)Math.Round(Width * Dpi / 96);
        public float PixelHeight => (float)Math.Round(Height * Dpi / 96);
        public bool IsEmpty => PixelWidth < 1 || PixelHeight < 1;
    }

    private readonly FrameMailbox _frames;
    private readonly Action<string> _log;
    private readonly AutoResetEvent _wake = new(false);
    private readonly Lock _gate = new();
    private Size _wanted;
    private VideoSettings _video = VideoSettings.Default;
    private SelectionOverlay? _selection;
    private volatile bool _isStopping;

    public DisplayRenderer(FrameMailbox frames, Action<string> log)
    {
        _frames = frames;
        _log = log;
        Panel.SizeChanged += (_, _) => NoteSize();
        Panel.CompositionScaleChanged += (_, _) => NoteSize();
        frames.FrameArrived += Wake;
        new Thread(Run) { IsBackground = true, Name = "beebium-draw" }.Start();
    }

    public CanvasSwapChainPanel Panel { get; } = new();

    /// <summary>Raised when the drawable's size has changed.</summary>
    public event Action? Resized;

    /// <summary>The drawable's size in device pixels.</summary>
    public (double Width, double Height) Pixels => (_wanted.PixelWidth, _wanted.PixelHeight);

    /// <summary>A selection of the picture's text, to be drawn over it.</summary>
    public SelectionOverlay? Selection
    {
        set
        {
            lock (_gate)
            {
                _selection = value;
            }
            _wake.Set();
        }
    }

    /// <summary>How the picture is shown, from now on, though no frame should come.</summary>
    public VideoSettings Video
    {
        set
        {
            lock (_gate)
            {
                _video = value;
            }
            _wake.Set();
        }
    }

    public void Dispose()
    {
        _frames.FrameArrived -= Wake;
        _isStopping = true;
        _wake.Set();
    }

    private void Wake() => _wake.Set();

    private void NoteSize()
    {
        lock (_gate)
        {
            _wanted = new Size(Panel.ActualWidth, Panel.ActualHeight, 96 * Panel.CompositionScaleX);
        }
        _wake.Set();
        Resized?.Invoke();
    }

    private void Run()
    {
        while (!_isStopping)
        {
            try
            {
                using var device = new CanvasDevice();
                Draw(device);
            }
            catch (Exception e)
            {
                // A removed or reset graphics device: start again on another.
                _log($"drawing: {e.GetType().Name} {e.HResult:X8} {e.Message}");
                Thread.Sleep(500);
            }
        }
    }

    private void Draw(CanvasDevice device)
    {
        CanvasSwapChain? chain = null;
        CanvasBitmap? picture = null;
        Frame? shown = null;
        var size = default(Size);
        try
        {
            while (_wake.WaitOne() && !_isStopping)
            {
                Size wanted;
                VideoSettings video;
                SelectionOverlay? selection;
                lock (_gate)
                {
                    (wanted, video, selection) = (_wanted, _video, _selection);
                }
                if (wanted.IsEmpty)
                {
                    continue;
                }
                if (chain is null)
                {
                    var created = chain = new CanvasSwapChain(device, (float)wanted.Width, (float)wanted.Height, wanted.Dpi);
                    Panel.DispatcherQueue.TryEnqueue(() => Panel.SwapChain = created);
                    _log($"drawing at {wanted.PixelWidth}x{wanted.PixelHeight}, {wanted.Dpi} dpi");
                }
                else if (wanted != size)
                {
                    chain.ResizeBuffers((float)wanted.Width, (float)wanted.Height, wanted.Dpi);
                }
                size = wanted;
                using (var frame = _frames.Take())
                {
                    if (frame is not null)
                    {
                        shown = frame.Header;
                        Upload(device, ref picture, frame);
                    }
                }
                using (var drawing = chain.CreateDrawingSession(ColourOf(video.Boxing())))
                {
                    if (picture is not null && shown is not null)
                    {
                        drawing.Units = CanvasUnits.Pixels;
                        var plan = video.Style().Plan(shown, size.PixelWidth, size.PixelHeight, video);
                        foreach (var (area, colour) in plan.Surround)
                        {
                            drawing.FillRectangle(RectOf(area), ColourOf(colour));
                        }
                        foreach (var band in PictureLayout.Bands(shown, plan.Picture))
                        {
                            drawing.DrawImage(picture, RectOf(band.Target), RectOf(band.Source), 1, CanvasImageInterpolation.NearestNeighbor);
                        }
                        if (selection is not null)
                        {
                            Draw(drawing, selection, size);
                        }
                    }
                }
                chain.Present();
            }
        }
        finally
        {
            picture?.Dispose();
            if (chain is { } ended)
            {
                Panel.DispatcherQueue.TryEnqueue(() =>
                {
                    if (Panel.SwapChain == ended)
                    {
                        Panel.SwapChain = null;
                    }
                    ended.Dispose();
                });
            }
        }
    }

    private static void Draw(CanvasDrawingSession drawing, SelectionOverlay selection, Size size)
    {
        var accent = new Windows.UI.ViewManagement.UISettings().GetColorValue(Windows.UI.ViewManagement.UIColorType.Accent);
        Windows.UI.Color Tint(double alpha) => Windows.UI.Color.FromArgb((byte)(255 * alpha), accent.R, accent.G, accent.B);
        // Edges on whole pixels, that neighbours neither overlap nor part.
        static Rect Whole(PixelRect r) => new(new Point(Math.Round(r.X), Math.Round(r.Y)), new Point(Math.Round(r.X + r.Width), Math.Round(r.Y + r.Height)));
        foreach (var rect in selection.Range)
        {
            drawing.FillRectangle(Whole(rect), Tint(0.25));
        }
        foreach (var rect in selection.Text)
        {
            drawing.FillRectangle(Whole(rect), Tint(0.45));
        }
        if (selection.Marquee is { } marquee)
        {
            drawing.DrawRectangle(Whole(marquee), Tint(0.9), size.Dpi / 96);
        }
        using var format = new CanvasTextFormat { FontFamily = "Segoe UI Variable", FontSize = 12 * size.Dpi / 96, WordWrapping = CanvasWordWrapping.NoWrap };
        using var label = new CanvasTextLayout(drawing, selection.Interpretation.ToString(), format, 0, 0);
        double pad = size.Dpi / 16, width = Math.Ceiling(label.LayoutBounds.Width + (2 * pad)), height = Math.Ceiling(label.LayoutBounds.Height + (pad / 2));
        var place = selection.LabelPlace(width, height, size.PixelWidth, size.PixelHeight, pad);
        drawing.FillRoundedRectangle(RectOf(place), (float)pad / 2, (float)pad / 2, Tint(0.9));
        drawing.DrawTextLayout(label, (float)(place.X + pad), (float)(place.Y + (pad / 4)), Colors.White);
    }

    private static void Upload(CanvasDevice device, ref CanvasBitmap? picture, VideoFrame frame)
    {
        var (width, height) = (frame.Header.Width, frame.Header.Height);
        if (picture is not null && picture.SizeInPixels.Width == width && picture.SizeInPixels.Height == height)
        {
            picture.SetPixelBytes(frame.Pixels);
            return;
        }
        picture?.Dispose();
        picture = CanvasBitmap.CreateFromBytes(device, frame.Pixels, (int)width, (int)height,
            DirectXPixelFormat.B8G8R8A8UIntNormalized, 96, CanvasAlphaMode.Ignore);
    }

    private static Windows.UI.Color ColourOf(Client.Indicators.Rgb colour) => Windows.UI.Color.FromArgb(255, colour.R, colour.G, colour.B);

    private static Rect RectOf(PixelRect rect) => new(rect.X, rect.Y, rect.Width, rect.Height);
}
