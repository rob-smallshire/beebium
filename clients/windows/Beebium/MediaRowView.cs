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

using Beebium.Client.Storage;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.ApplicationModel.DataTransfer;
using Windows.Storage;

namespace Beebium;

/// <summary>
/// A row of the storage sidebar with somewhere to put a disc or a tape: its
/// name and what is in it, the ways in while it is empty, and what can be
/// done with what is loaded. The deck and a drive add their own parts.
/// </summary>
internal abstract partial class MediaRowView : StackPanel
{
    private readonly MediaRow _row;
    private readonly Microsoft.UI.Xaml.Shapes.Ellipse _activity = new()
    {
        Width = 8,
        Height = 8,
        Fill = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 0x2E, 0xB8, 0x4D)),
        VerticalAlignment = VerticalAlignment.Center,
        Visibility = Visibility.Collapsed,
    };
    private readonly TextBlock _line = new() { TextTrimming = TextTrimming.CharacterEllipsis };
    private readonly Border _badge = new()
    {
        Child = Controls.Caption("Library"),
        BorderBrush = Controls.ThemeBrush("ControlStrongStrokeColorDefaultBrush"),
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(7),
        Padding = new Thickness(6, 0, 6, 1),
        VerticalAlignment = VerticalAlignment.Center,
    };
    private readonly InfoBar _message = new();
    private readonly UiButton _copyMessage = new() { Content = "Copy" };
    private readonly UiButton _ejectOffer = new() { Content = "Eject" };
    private readonly UiButton _forceOffer = new() { Content = "Force Eject" };
    private readonly UiButton _browse = Controls.IconButton("\uE8B7", "Browse"), _insert = Controls.IconButton("\uE70D", ""), _more = Controls.IconButton("\uE712", "");
    private readonly Border _browseHint;
    private readonly MenuFlyout _insertMenu = new() { Placement = Microsoft.UI.Xaml.Controls.Primitives.FlyoutPlacementMode.BottomEdgeAlignedLeft };
    private readonly MenuFlyout _actionsMenu = new() { Placement = Microsoft.UI.Xaml.Controls.Primitives.FlyoutPlacementMode.BottomEdgeAlignedRight };

    protected MediaRowView(MediaRow row)
    {
        _row = row;
        Spacing = 6;
        Padding = new Thickness(12, 10, 12, 12);
        Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent);
        AllowDrop = true;
        ToolTipService.SetToolTip(_badge, "Borrowed from the library");
        AutomationProperties.SetName(_insert, $"Insert a recent, blank or library {row.Medium}");
        AutomationProperties.SetName(_more, $"Actions for this {row.Medium}");
        AutomationProperties.SetName(_activity, "Active");
        _browseHint = Controls.Hinted(_browse, "");

        Children.Add(new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { Controls.Heading(row.Title), _activity } });
        _line.VerticalAlignment = VerticalAlignment.Center;
        var line = Controls.Columns(8, (_line, true), (_badge, false), (_more, false));
        line.MinHeight = 32;  // the menu's, so that nothing moves as it comes
        Children.Add(line);
        _message.Content = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(0, 0, 0, 12), Children = { _copyMessage, _ejectOffer, _forceOffer } };
        Children.Add(_message);
        // One control in two parts: the folder opens a file, its arrow has the other ways.
        ((FontIcon)_insert.Content).FontSize = 10;
        _insert.Padding = new Thickness(4, 6, 4, 6);
        _insert.VerticalAlignment = VerticalAlignment.Stretch;
        Entry = new StackPanel { Orientation = Orientation.Horizontal, Margin = Controls.IconAtEdge, Children = { _browseHint, _insert } };

        _copyMessage.Click += (_, _) => Controls.Copy(row.Message?.Text ?? "");
        _ejectOffer.Click += (_, _) => Eject();
        _forceOffer.Click += (_, _) => ForceEject();
        _message.CloseButtonClick += (_, _) => row.DismissMessage();
        _browse.Click += (_, _) => _ = Browse();
        _insert.Flyout = _insertMenu;
        _insertMenu.Opening += (_, _) => FillInsertMenu();
        _more.Flyout = _actionsMenu;
        _actionsMenu.Opening += (_, _) => FillActionsMenu();
        RightTapped += (_, e) =>
        {
            if (row.Actions != RowActions.None)
            {
                _actionsMenu.ShowAt(this, e.GetPosition(this));
            }
        };
        DragOver += (_, e) => OnDragOver(e);
        DragLeave += (_, _) => Highlight(false);
        Drop += (_, e) => _ = OnDrop(e);
    }

    /// <summary>The ways to fill an empty row, for a subclass to place.</summary>
    protected StackPanel Entry { get; }

    protected abstract void Eject();
    /// <summary>Only a drive offers it.</summary>
    protected virtual void ForceEject()
    {
    }
    protected abstract string ImageKind { get; }
    protected abstract IReadOnlyList<string> OpenExtensions { get; }

    /// <summary>More ways in than a drive and the deck share.</summary>
    protected virtual void AddToInsertMenu(MenuFlyout menu)
    {
    }

    public void SetActive(bool isActive) => _activity.ShowIf(isActive);

    protected virtual void Present()
    {
        var isEmpty = _row.IsEmpty;
        _line.Text = _row.Line;
        _line.Foreground = Controls.ThemeBrush(isEmpty ? "TextFillColorSecondaryBrush" : "TextFillColorPrimaryBrush");
        ToolTipService.SetToolTip(_line, _row.Filepath.Length > 0 ? _row.Filepath : _row.Line);
        _badge.ShowIf(!isEmpty && _row.IsBorrowed);
        _insert.IsEnabled = isEmpty;
        _browse.IsEnabled = isEmpty && _row.IsServerLocal;
        Controls.SetHint(_browseHint, _browse, !_row.IsServerLocal ? MediaRow.RemoteReason : isEmpty ? $"Choose a {_row.Medium} image to insert" : $"Eject the {_row.Medium} first");
        _more.ShowIf(_row.Actions != RowActions.None);

        var message = _row.Message;
        _message.IsOpen = message is not null;
        if (message is not null)
        {
            _message.Severity = message.IsFailure ? InfoBarSeverity.Error : InfoBarSeverity.Informational;
            _message.Title = message.Title;
            _message.Message = message.Detail;
            _message.IsClosable = message.IsFailure;
            ((StackPanel)_message.Content).ShowIf(message.IsFailure);
            _ejectOffer.ShowIf(message.OffersEject && !isEmpty);
            _forceOffer.ShowIf(message.OffersForceEject && !isEmpty);
        }
    }

    // The menus are filled as they open, so that they are as things are.

    private void FillInsertMenu()
    {
        var isLocal = _row.IsServerLocal;
        _insertMenu.Items.Clear();
        if (!isLocal)
        {
            _insertMenu.Items.Add(Controls.Greyed(MediaRow.RemoteReason));
        }
        var browse = CommandMenus.Item("Browse...", () => _ = Browse());
        browse.IsEnabled = isLocal;
        _insertMenu.Items.Add(browse);
        var recent = new MenuFlyoutSubItem { Text = "Recent" };
        var recents = _row.Recents;
        foreach (var file in recents)
        {
            var item = CommandMenus.Item(file.Label, () => _ = _row.Insert(file.Filepath));
            item.IsEnabled = isLocal && file.Exists;
            ToolTipService.SetToolTip(item, file.Filepath);
            recent.Items.Add(item);
        }
        var plural = _row.Medium == "disc" ? "Discs" : "Tapes";
        if (recents.Count == 0)
        {
            _insertMenu.Items.Add(Controls.Greyed($"No Recent {plural}"));
        }
        else
        {
            recent.Items.Add(new MenuFlyoutSeparator());
            recent.Items.Add(CommandMenus.Item($"Clear Recent {plural}", _row.ClearRecents));
            _insertMenu.Items.Add(recent);
        }

        var single = plural[..^1];
        if (_row.Blanks.Count > 0)
        {
            var blanks = new MenuFlyoutSubItem { Text = $"New Blank {single}" };
            foreach (var blank in _row.Blanks)
            {
                var item = CommandMenus.Item($"{blank.Label}...", () => _ = MakeBlank(blank));
                item.IsEnabled = isLocal;
                blanks.Items.Add(item);
            }
            _insertMenu.Items.Add(blanks);
        }
        else
        {
            _insertMenu.Items.Add(Controls.Greyed($"No blank {_row.Medium}s to copy"));
        }

        var offered = _row.OfferedLibrary;
        if (offered.Count == 0)
        {
            _insertMenu.Items.Add(Controls.Greyed($"No library {_row.Medium}s for this machine"));
        }
        else
        {
            var library = new MenuFlyoutSubItem { Text = "Library" };
            for (var i = 0; i < offered.Count; i++)
            {
                var item = offered[i];
                if (i > 0 && Library.IsFromPreset(offered[i - 1]) && !Library.IsFromPreset(item))
                {
                    library.Items.Add(new MenuFlyoutSeparator());
                }
                var entry = CommandMenus.Item(item.Title, () => _ = _row.Borrow(item));
                ToolTipService.SetToolTip(entry, item.Description.Length > 0 ? item.Description : null);
                library.Items.Add(entry);
            }
            _insertMenu.Items.Add(library);
        }
        AddToInsertMenu(_insertMenu);
    }

    private void FillActionsMenu()
    {
        _actionsMenu.Items.Clear();
        if (!_row.IsServerLocal)
        {
            _actionsMenu.Items.Add(Controls.Greyed(MediaRow.RemoteReason));
        }
        switch (_row.Actions)
        {
            case RowActions.File:
                _actionsMenu.Items.Add(CommandMenus.Item("Copy Path", () => Controls.Copy(_row.Filepath)));
                AddGated("Show in Folder", () => FileDialogs.Reveal(_row.Filepath));
                break;
            case RowActions.Borrowed:
                AddGated("Save a Copy...", () => _ = SaveCopy());
                _actionsMenu.Items.Add(CommandMenus.Item("Restore Original...", () => _ = Restore()));
                break;
        }
    }

    private void AddGated(string text, Action run)
    {
        var item = CommandMenus.Item(text, run);
        item.IsEnabled = _row.IsServerLocal;
        _actionsMenu.Items.Add(item);
    }

    private async Task Browse()
    {
        if (await FileDialogs.Open(XamlRoot, _row.InsertDialog, $"Insert a {_row.Medium}", ImageKind, OpenExtensions) is { } filepath)
        {
            await _row.Insert(filepath);
        }
    }

    private async Task MakeBlank(BlankImage blank)
    {
        if (await FileDialogs.Save(XamlRoot, _row.BlankDialog, $"New blank {_row.Medium}", blank.Label + blank.Extension, ImageKind) is { } filepath)
        {
            await _row.InsertNewBlank(blank, filepath);
        }
    }

    private async Task SaveCopy()
    {
        if (await FileDialogs.Save(XamlRoot, _row.CopyDialog, "Save a copy", _row.CopyFilename, ImageKind) is { } filepath)
        {
            await _row.SaveCopy(filepath);
        }
    }

    private async Task Restore()
    {
        var dialog = new ContentDialog
        {
            XamlRoot = XamlRoot,
            Title = $"Restore \"{_row.Line}\" to its original contents?",
            Content = "Your changes to it will be lost.",
            PrimaryButtonText = "Restore",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Close,
        };
        if (await Dialogs.Show(dialog) == ContentDialogResult.Primary)
        {
            await _row.RestoreOriginal();
        }
    }

    // Drops

    private void OnDragOver(DragEventArgs e)
    {
        e.Handled = true;
        if (!e.DataView.Contains(StandardDataFormats.StorageItems))
        {
            return;
        }
        var refusal = _row.DropRefusal;
        e.AcceptedOperation = refusal is null ? DataPackageOperation.Copy : DataPackageOperation.None;
        e.DragUIOverride.Caption = refusal ?? $"Insert in {_row.Title}";
        Highlight(refusal is null);
    }

    private async Task OnDrop(DragEventArgs e)
    {
        e.Handled = true;
        Highlight(false);
        await _row.Drop(await FilepathsOf(e));
    }

    public static async Task<IReadOnlyList<string>> FilepathsOf(DragEventArgs e)
    {
        var deferral = e.GetDeferral();
        try
        {
            return (await e.DataView.GetStorageItemsAsync()).OfType<StorageFile>().Select(f => f.Path).ToList();
        }
        finally
        {
            deferral.Complete();
        }
    }

    private void Highlight(bool isOn) => Background = isOn
        ? Controls.ThemeBrush("AccentFillColorTertiaryBrush") : new SolidColorBrush(Microsoft.UI.Colors.Transparent);
}

/// <summary>A floppy drive.</summary>
internal sealed partial class DriveRowView : MediaRowView
{
    private readonly DriveRow _drive;
    private readonly TextBlock _readOnly = Controls.Caption("Read-only");
    // It stays while it is so, and cannot be closed.
    private readonly InfoBar _writeFailure = new() { Severity = InfoBarSeverity.Warning, IsClosable = false };
    private readonly UiButton _eject = Controls.KeyButton("\uF847", "Eject");
    private readonly UiButton _cancel = new() { Content = "Cancel" };
    private readonly UiButton _force = new() { Content = "Force Eject" };

    public DriveRowView(DriveRow drive) : base(drive)
    {
        _drive = drive;
        ToolTipService.SetToolTip(_cancel, "Stop ejecting and keep the disc in the drive");
        ToolTipService.SetToolTip(_force, "Remove the disc now, without waiting for the drive to stop");
        ToolTipService.SetToolTip(_eject, "Eject");
        Children.Add(_readOnly);
        Children.Add(_writeFailure);
        Children.Add(Controls.Columns(8, (Entry, true), (_cancel, false), (_force, false), (_eject, false)));
        _eject.Click += (_, _) => Eject();
        _cancel.Click += (_, _) => _ = drive.CancelEject();
        _force.Click += (_, _) => ForceEject();
        drive.Changed += Present;
        Present();
    }

    public DriveRow Drive => _drive;

    protected override string ImageKind => "Disc image";
    // The running server has no list of the formats it reads to give.
    protected override IReadOnlyList<string> OpenExtensions => [];

    protected override void Eject() => _ = _drive.Eject();
    protected override void ForceEject() => _ = _drive.Eject(isImmediate: true);

    protected override void Present()
    {
        base.Present();
        _readOnly.ShowIf(_drive.IsReadOnly);
        _writeFailure.Message = _drive.WriteFailure;
        // A refused eject's message says it too.
        _writeFailure.IsOpen = _drive.WriteFailure.Length > 0 && _drive.Message is not { OffersForceEject: true };
        _eject.IsEnabled = !_drive.IsEmpty;
        _eject.ShowIf(!_drive.IsEjecting);
        _cancel.ShowIf(_drive.IsEjecting);
        _force.ShowIf(_drive.IsEjecting && _drive.CanForce);
    }
}

/// <summary>The cassette deck: its keys, its counter and where the head is on the tape.</summary>
internal sealed partial class DeckRowView : MediaRowView
{
    private static readonly IReadOnlyDictionary<DeckKey, string> Glyphs = new Dictionary<DeckKey, string>
    {
        [DeckKey.ToBeginning] = "\uE892",
        [DeckKey.Rewind] = "\uEB9E",
        [DeckKey.Stop] = "\uE71A",
        [DeckKey.Play] = "\uE768",
        [DeckKey.Record] = "\uE7C8",
        [DeckKey.FastForward] = "\uEB9D",
        [DeckKey.ToAppendPoint] = "\uE893",
        [DeckKey.Eject] = "\uF847",
    };

    private readonly DeckRow _deck;
    private readonly TextBlock _description = Controls.Caption();
    private readonly TextBlock _state = Controls.Caption();
    private readonly TextBlock _counter = new() { FontFamily = new FontFamily("Consolas"), VerticalAlignment = VerticalAlignment.Center };
    private readonly TextBlock _duration = new() { FontFamily = new FontFamily("Consolas"), VerticalAlignment = VerticalAlignment.Center };
    private readonly TapeTimeline _timeline = new();
    private readonly LevelMeterView _meter;
    private readonly Dictionary<DeckKey, (UiButton Button, Border Hint)> _keys = [];
    private readonly StackPanel _loaded = new() { Spacing = 6 };

    public DeckRowView(DeckRow deck) : base(deck)
    {
        _deck = deck;
        _meter = new LevelMeterView(() => deck.Live.Level);
        ToolTipService.SetToolTip(_counter, "Tape counter");
        ToolTipService.SetToolTip(_duration, "Length of the tape");
        ToolTipService.SetToolTip(_timeline, "Drag to wind the tape; it moves when you let go");
        var position = new Grid
        {
            ColumnSpacing = 8,
            ColumnDefinitions = { new() { Width = GridLength.Auto }, new() { Width = new GridLength(1, GridUnitType.Star) }, new() { Width = GridLength.Auto } },
            Children = { _counter, _timeline, _duration },
        };
        Grid.SetColumn(_timeline, 1);
        Grid.SetColumn(_duration, 2);

        // The tape's own order from the left; Eject alone at the right.
        var transport = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 2 };
        var keys = new Grid { Children = { transport } };
        foreach (var (key, glyph) in Glyphs)
        {
            var button = Controls.KeyButton(glyph, DeckPanel.Name(key));
            button.Click += (_, _) => _ = deck.Press(key);
            var hinted = Controls.Hinted(button, DeckPanel.Name(key));
            _keys[key] = (button, hinted);
            if (key == DeckKey.Eject)
            {
                hinted.HorizontalAlignment = HorizontalAlignment.Right;
                keys.Children.Add(hinted);
            }
            else
            {
                transport.Children.Add(hinted);
            }
        }
        foreach (var part in new UIElement[] { _description, _state, position, _meter, keys })
        {
            _loaded.Children.Add(part);
        }
        Children.Add(_loaded);
        Children.Add(Entry);

        _timeline.Dragged += seconds => _counter.Text = DeckPanel.Counter(seconds);
        _timeline.Released += seconds => _ = deck.Seek(seconds);
        deck.Changed += Present;
        Present();
    }

    protected override string ImageKind => "Tape image";

    protected override void AddToInsertMenu(MenuFlyout menu)
    {
        var inputs = _deck.Live.Inputs;
        var devices = new MenuFlyoutSubItem { Text = "Input Device" };
        foreach (var input in inputs)
        {
            devices.Items.Add(CommandMenus.Item(input.Name, () => _ = _deck.Insert(input)));
        }
        if (inputs.Count == 0)
        {
            devices.Items.Add(Controls.Greyed("No audio inputs"));
        }
        menu.Items.Add(devices);
    }
    protected override IReadOnlyList<string> OpenExtensions => new[] { ".uef", ".csw", ".wav" };

    protected override void Eject() => _ = _deck.Press(DeckKey.Eject);

    protected override void Present()
    {
        base.Present();
        _loaded.ShowIf(!_deck.IsEmpty);
        Entry.ShowIf(_deck.IsEmpty);
        _meter.SetRunning(!_deck.IsEmpty && _deck.Live.IsCapturing);
        if (_deck.IsEmpty)
        {
            return;
        }
        var status = _deck.Status;
        var duration = status.Tape.DurationSeconds;
        _description.Text = DeckPanel.Description(status.Tape);
        _state.Text = DeckPanel.StateText(status);
        if (!_timeline.IsHeld)
        {
            _counter.Text = DeckPanel.Counter(status.PositionSeconds);
        }
        // A tape of unknown length has its counter alone.
        _duration.Text = duration > 0 ? DeckPanel.Counter(duration) : "";
        _timeline.ShowIf(duration > 0 && !DeckPanel.IsLive(status));
        _timeline.Show(status.PositionSeconds, duration, _deck.SignalMap);
        foreach (var (key, (button, hint)) in _keys)
        {
            var state = DeckPanel.KeyState(key, status);
            button.IsEnabled = state.IsEnabled;
            Controls.SetHint(hint, button, state.Hint);
            AutomationProperties.SetItemStatus(button, state.IsDown ? "down" : "");
            button.Background = state.IsDown ? new SolidColorBrush(Windows.UI.Color.FromArgb(0x70, 0x80, 0x80, 0x80)) : Controls.ThemeBrush("ControlFillColorDefaultBrush");
            var icon = (FontIcon)button.Content;
            switch (state.Motion)
            {
                case TapeMotion.Playing:
                    icon.Foreground = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 0x2E, 0xB8, 0x4D));
                    break;
                case TapeMotion.Recording:
                    icon.Foreground = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 0xE0, 0x3A, 0x3A));
                    break;
                case TapeMotion.Winding:
                    icon.Foreground = new SolidColorBrush(Windows.UI.Color.FromArgb(255, 0x3A, 0x8E, 0xE8));
                    break;
                default:
                    icon.ClearValue(IconElement.ForegroundProperty);
                    break;
            }
        }
    }
}
