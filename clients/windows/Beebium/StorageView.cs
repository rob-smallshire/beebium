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

using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Beebium.Client.Indicators;
using Beebium.Client.Peripherals;
using Beebium.Client.Storage;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.ApplicationModel.DataTransfer;

namespace Beebium;

/// <summary>
/// The storage sidebar: the cassette deck, the floppy drives, then what
/// storage the peripherals provide.
/// </summary>
internal sealed partial class StorageView : StackPanel
{
    private readonly MachineSession _session;
    private readonly SessionDiscs _discs;
    private readonly SessionPeripherals _peripherals;
    private readonly SessionIndicators _indicators;
    private readonly DeckRow _deck;
    private readonly DeckRowView _deckView;
    private readonly StackPanel _driveViews = new(), _peripheralViews = new();
    private readonly TextBlock _nothing = Controls.Caption();

    public StorageView(MachineSession session, SessionIndicators indicators, SessionPeripherals peripherals)
    {
        (_session, _indicators, _peripherals) = (session, indicators, peripherals);
        _discs = new SessionDiscs(session, App.Current.Log);
        var deck = new SessionDeck(session, App.Current.Log);
        var live = new LiveInput(session, deck, new WasapiInputs(App.Current.Log), TimeProvider.System, App.Current.Log);
        _deck = new DeckRow(deck, live, App.Current.Settings, () => session.IsServerLocal, TimeProvider.System);
        _deckView = new DeckRowView(_deck);
        _nothing.Margin = new Thickness(12);
        _nothing.TextWrapping = TextWrapping.Wrap;
        foreach (var part in new UIElement[] { _deckView, _driveViews, _peripheralViews, _nothing })
        {
            Children.Add(part);
        }
        _deck.Changed += ShowWhatThereIs;
        _discs.Changed += ShowDrives;
        _peripherals.Changed += ShowPeripherals;
        indicators.ValueChanged += (_, _) => ShowActivity();
        ShowWhatThereIs();
    }

    private IEnumerable<DriveRowView> Drives => _driveViews.Children.Cast<DriveRowView>();

    /// <summary>What a drag over the window, not over a row, may do.</summary>
    public void OnWindowDragOver(DragEventArgs e)
    {
        if (!e.Handled && e.DataView.Contains(StandardDataFormats.StorageItems))
        {
            e.AcceptedOperation = _session.IsServerLocal ? DataPackageOperation.Copy : DataPackageOperation.None;
            if (!_session.IsServerLocal)
            {
                _deck.ShowNotice(_deck.DropRefusal!);
            }
        }
    }

    public async Task OnWindowDrop(DragEventArgs e)
    {
        if (e.Handled)
        {
            return;
        }
        var filepaths = await MediaRowView.FilepathsOf(e);
        if (filepaths.Count > 0 && WindowDrop.Target(filepaths[0], _deck, Drives.Select(d => d.Drive).ToList()) is { } row)
        {
            await row.Drop(filepaths);
        }
    }

    private void ShowDrives()
    {
        if (!_discs.Drives.Select(d => d.Drive).SequenceEqual(Drives.Select(d => d.Drive.Number)))
        {
            _driveViews.Children.Clear();
            foreach (var drive in _discs.Drives)
            {
                _driveViews.Children.Add(new DriveRowView(new DriveRow(
                    _discs, drive.Drive, App.Current.Settings, () => _session.IsServerLocal, TimeProvider.System)));
            }
        }
        foreach (var view in Drives)
        {
            view.Drive.Refresh();
        }
        ShowActivity();
        ShowWhatThereIs();
    }

    private void ShowPeripherals()
    {
        _peripheralViews.Children.Clear();
        foreach (var device in _peripherals.Devices)
        {
            _peripheralViews.Children.Add(new PeripheralRowView(device, () => _session.IsServerLocal));
        }
        ShowActivity();
        ShowWhatThereIs();
    }

    private void ShowActivity()
    {
        foreach (var view in Drives)
        {
            view.SetActive(_indicators.Value(view.Drive.ActivityIndicator) > 0);
        }
        foreach (var view in _peripheralViews.Children.Cast<PeripheralRowView>())
        {
            view.SetActive(_indicators.Value(view.Device.ActivityIndicatorName) > 0);
        }
    }

    private void ShowWhatThereIs()
    {
        // A machine without a cassette interface has no deck: absent, not disabled.
        _deckView.ShowIf(_deck.Exists);
        _nothing.Text = _discs.IsLoaded ? "This machine has no storage: no disc controller and no cassette interface." : "Loading...";
        _nothing.ShowIf(_session.Link is not null && !_deck.Exists && _driveViews.Children.Count == 0 && _peripheralViews.Children.Count == 0);
    }
}

/// <summary>A device of a peripheral's, a hard disc say: fixed, so there is nothing to insert or eject.</summary>
internal sealed partial class PeripheralRowView : StackPanel
{
    private readonly TextBlock _activity = Controls.Caption("Active");

    public PeripheralRowView(StorageDevice device, Func<bool> isServerLocal)
    {
        Device = device;
        Spacing = 4;
        Padding = new Thickness(12, 10, 12, 12);
        Background = new Microsoft.UI.Xaml.Media.SolidColorBrush(Microsoft.UI.Colors.Transparent);
        var filename = ServerPath.FilenameOf(device.BackingPath);
        Children.Add(new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { Controls.Heading(device.Name), _activity } });
        Children.Add(Controls.Caption(filename.Length > 0 ? filename : "No image"));
        SetActive(false);
        if (filename.Length > 0)
        {
            ToolTipService.SetToolTip(this, device.BackingPath);
            var reveal = CommandMenus.Item("Show in Folder", () => FileDialogs.Reveal(device.BackingPath));
            var menu = new MenuFlyout { Items = { CommandMenus.Item("Copy Path", () => Controls.Copy(device.BackingPath)), reveal } };
            menu.Opening += (_, _) => reveal.IsEnabled = isServerLocal();
            ContextFlyout = menu;
        }
    }

    public StorageDevice Device { get; }

    public void SetActive(bool isActive) => _activity.ShowIf(isActive);
}
