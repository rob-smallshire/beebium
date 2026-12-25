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

using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;

namespace Beebium;

/// <summary>Machines as cards: a picture or a placeholder, a name and a line or two. A click or Return opens one.</summary>
internal sealed partial class CardGrid : GridView
{
    private const double CardWidth = 220, CardHeight = 224, PictureHeight = 132;

    public CardGrid()
    {
        SelectionMode = ListViewSelectionMode.None;
        IsItemClickEnabled = true;
        ItemClick += (_, e) => Opened?.Invoke(((FrameworkElement)e.ClickedItem).Tag);
    }

    /// <summary>A card was opened: what it stands for.</summary>
    public event Action<object>? Opened;

    /// <param name="picture">The file of the picture, now or later; null for the placeholder.</param>
    public void AddCard(object machine, string name, IEnumerable<string> details, Task<string?> picture, string mark = "", FlyoutBase? menu = null)
    {
        var image = new Image { Stretch = Stretch.Uniform };
        var frame = new Grid
        {
            Height = PictureHeight,
            Background = new SolidColorBrush(Microsoft.UI.Colors.Black),
            CornerRadius = new CornerRadius(4),
            Children = { new FontIcon { Glyph = "\uE7F4", FontSize = 32, Foreground = new SolidColorBrush(Microsoft.UI.Colors.DimGray) }, image },
        };
        if (mark.Length > 0)
        {
            frame.Children.Add(new Border
            {
                Child = new TextBlock { Text = mark, FontSize = 12, Foreground = new SolidColorBrush(Microsoft.UI.Colors.White) },
                Background = Controls.ThemeBrush("SystemFillColorSuccessBrush"),
                CornerRadius = new CornerRadius(4),
                Padding = new Thickness(6, 1, 6, 2),
                Margin = new Thickness(6),
                HorizontalAlignment = HorizontalAlignment.Right,
                VerticalAlignment = VerticalAlignment.Top,
            });
        }
        var title = Controls.Heading(name);
        (title.TextWrapping, title.MaxLines) = (TextWrapping.Wrap, 2);
        var card = new StackPanel { Tag = machine, Width = CardWidth, MinHeight = CardHeight, Padding = new Thickness(8), Spacing = 2, Children = { frame, title } };
        foreach (var detail in details.Where(d => d.Length > 0))
        {
            var line = Controls.Caption(detail);
            line.TextWrapping = TextWrapping.Wrap;
            line.MaxLines = 2;
            card.Children.Add(line);
        }
        card.ContextFlyout = menu;
        // A card trims what does not fit; pointing at it tells the whole.
        ToolTipService.SetToolTip(card, string.Join("\n", details.Prepend(name).Where(d => d.Length > 0)));
        AutomationProperties.SetName(card, mark.Length > 0 ? $"{name}, {mark}" : name);
        ToolTipService.SetToolTip(card, string.Join('\n', details.Prepend(name)));
        Items.Add(card);
        _ = Show(image, picture);
    }

    private static async Task Show(Image image, Task<string?> picture)
    {
        if (await picture is { } filepath && File.Exists(filepath))
        {
            // From memory, so that the file is not held open: a machine rewrites its own.
            var bitmap = new BitmapImage { CreateOptions = BitmapCreateOptions.IgnoreImageCache };
            using var stream = new MemoryStream(await File.ReadAllBytesAsync(filepath));
            await bitmap.SetSourceAsync(stream.AsRandomAccessStream());
            image.Source = bitmap;
        }
    }
}
