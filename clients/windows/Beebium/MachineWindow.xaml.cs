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

using System.Runtime.InteropServices;
using Beebium.Client;
using Beebium.Client.Application;
using Beebium.Client.Connection;
using Beebium.Client.Keyboard;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.ApplicationModel.DataTransfer;
using Windows.Graphics;

namespace Beebium;

/// <summary>A window on one machine: its picture, its keyboard and what has become of its server.</summary>
public sealed partial class MachineWindow : Window
{
    private readonly KeyboardInput _keyboard;
    private readonly ConnectionRecovery _recovery;
    private readonly DisplayRenderer _renderer;
    private readonly List<(MappingFile Mapping, RadioMenuFlyoutItem Item)> _mappingItems = [];
    private readonly ToggleMenuFlyoutItem _fullScreen = new()
    {
        Text = "Full Screen",
        KeyboardAcceleratorTextOverride = WindowShortcuts.For(WindowCommand.FullScreen).Text,
    };
    // Why the first connection failed; recovery counts the failures after that.
    private ConnectionFailure? _failure;
    private bool _isDisplayFocused;

    public MachineWindow(Endpoint endpoint)
    {
        InitializeComponent();
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "Assets", "beebium.ico"));
        SizeForPicture();

        Session = new MachineSession(App.Current.HostFingerprint, ProtocolFingerprint.Value, App.Current.Log);
        _recovery = new ConnectionRecovery(Session, TimeProvider.System);
        _keyboard = new KeyboardInput(new WindowsKeyboard(),
            action => DispatcherQueue.TryEnqueue(DispatcherQueuePriority.Low, () => action()));
        _keyboard.SetMapping(App.Current.CurrentMapping);
        _renderer = new DisplayRenderer(Session.Frames, App.Current.Log);
        Surface.Children.Add(_renderer.Panel);
        BuildMenus();

        Session.Connected += OnConnected;
        Session.ConnectionFailed += OnConnectionFailed;
        Session.IdentityChanged += ShowState;
        Session.GuestReadyReported += _keyboard.SetGuestReady;
        _recovery.VerdictChanged += OnVerdictChanged;

        // Before any control sees the key: the display's keys are the machine's.
        Root.PreviewKeyDown += OnKeyDown;
        Root.PreviewKeyUp += OnKeyUp;
        Display.GotFocus += (_, _) => OnDisplayFocus(true);
        Display.LostFocus += (_, _) => OnDisplayFocus(false);
        Activated += OnActivated;
        AppWindow.Changed += (_, e) =>
        {
            if (e.DidPresenterChange)
            {
                ShowPresenter();
            }
        };
        Closed += OnClosed;

        _ = Session.Connect(endpoint);
        ShowState();
    }

    public MachineSession Session { get; }

    /// <summary>Whether the connection is over: failed, stopped, or given up.</summary>
    public bool IsEnded => _failure is not null
        || _recovery.Verdict is ConnectionVerdict.Stopped or ConnectionVerdict.Died or ConnectionVerdict.CouldNotReconnect;

    /// <summary>The user asked for the machine again: connect again if the connection is over.</summary>
    public void Reopen()
    {
        if (IsEnded)
        {
            _failure = null;
            _ = Session.Reconnect();
            ShowState();
        }
    }

    public void UseMapping(MappingFile mapping)
    {
        _keyboard.SetMapping(mapping);
        foreach (var (offered, item) in _mappingItems)
        {
            item.IsChecked = offered.Id == mapping.Id;
        }
    }

    /// <summary>The largest whole multiple of a full picture that sits well on the screen.</summary>
    private void SizeForPicture()
    {
        const double PictureWidth = 640 * Client.Display.PictureLayout.AuthenticPixelAspect, PictureHeight = 512;
        const double MenuAndStatus = 40 + 26;
        var scale = Native.ScaleOf(this);
        var screen = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Nearest).WorkArea;
        var times = Math.Max(1, Math.Floor(((screen.Height * 0.85) - (MenuAndStatus * scale)) / PictureHeight));
        AppWindow.ResizeClient(new SizeInt32((int)(PictureWidth * times), (int)((PictureHeight * times) + (MenuAndStatus * scale))));
    }

    private void BuildMenus()
    {
        _fullScreen.Click += (_, _) => ToggleFullScreen();
        var mappings = new MenuFlyoutSubItem { Text = "Keyboard Mapping" };
        foreach (var mapping in App.Current.Mappings)
        {
            var item = new RadioMenuFlyoutItem
            {
                Text = mapping.Name,
                GroupName = "KeyboardMapping",
                IsChecked = mapping.Id == _keyboard.Mapping.Id,
            };
            item.Click += (_, _) => App.Current.UseMapping(mapping);
            _mappingItems.Add((mapping, item));
            mappings.Items.Add(item);
        }
        Menus.Items.Add(CommandMenus.File(this));
        Menus.Items.Add(CommandMenus.Menu("View", _fullScreen, new MenuFlyoutSeparator(), mappings));
        Menus.Items.Add(CommandMenus.Help(this));
    }

    private void ToggleFullScreen() => AppWindow.SetPresenter(
        AppWindow.Presenter.Kind == AppWindowPresenterKind.FullScreen ? AppWindowPresenterKind.Default : AppWindowPresenterKind.FullScreen);

    /// <summary>Full screen is the picture alone.</summary>
    private void ShowPresenter()
    {
        var isFullScreen = AppWindow.Presenter.Kind == AppWindowPresenterKind.FullScreen;
        _fullScreen.IsChecked = isFullScreen;
        Menus.Visibility = StatusBar.Visibility = isFullScreen ? Visibility.Collapsed : Visibility.Visible;
    }

    // The connection

    private void OnConnected()
    {
        _failure = null;
        _keyboard.Attach(Session.KeyTable, Session.Send);
        Display.Focus(FocusState.Programmatic);
        ShowState();
    }

    private void OnConnectionFailed(ConnectionFailure failure)
    {
        if (!_recovery.IsRecovering || failure.Kind == FailureKind.Incompatible)
        {
            _failure = failure;
        }
        ShowState();
        if (_failure is not null)
        {
            OverlayRetry.Focus(FocusState.Programmatic);
        }
    }

    private void OnVerdictChanged()
    {
        if (_recovery.Verdict is not (ConnectionVerdict.Live or ConnectionVerdict.Unreachable))
        {
            _keyboard.Detach();
        }
        ShowState();
        App.Current.NoteMachinesChanged();
    }

    private void ShowState()
    {
        var machine = Session.DisplayName;
        Title = machine;
        MachineText.Text = Session.Identity.Description.Length > 0
            ? $"{Session.Identity.ModelName}, {Session.Identity.Description}" : Session.Identity.ModelName;
        var overlay = _failure is not null ? new OverlayContent(_failure.Sentence, _failure.Detail, CanRetry: true)
            : OverlayContent.For(_recovery.Verdict, machine, _recovery.Attempt);
        Overlay.Visibility = overlay is null ? Visibility.Collapsed : Visibility.Visible;
        if (overlay is not null)
        {
            OverlayTitle.Text = overlay.Title;
            OverlayDetail.Text = overlay.Detail;
            OverlaySpinner.Visibility = overlay.HasSpinner ? Visibility.Visible : Visibility.Collapsed;
            OverlayRetry.Visibility = overlay.CanRetry ? Visibility.Visible : Visibility.Collapsed;
            OverlayCopy.Visibility = _failure is not null ? Visibility.Visible : Visibility.Collapsed;
        }
        ConnectionText.Text = _failure is not null ? "Not connected"
            : _recovery.Verdict != ConnectionVerdict.Live ? overlay!.Title
            : Session.IsConnected ? $"Connected to {Session.Endpoint}" : $"Connecting to {Session.Endpoint}";
        KeysText.Text = _isDisplayFocused && _keyboard.IsAttached ? "Keys go to the BBC Micro" : "Keys go to this window";
    }

    private void OnRetry(object sender, RoutedEventArgs e)
    {
        if (_failure is null)
        {
            _recovery.Retry();
        }
        else
        {
            Reopen();
        }
    }

    private void OnCopy(object sender, RoutedEventArgs e)
    {
        var data = new DataPackage();
        data.SetText($"{OverlayTitle.Text}\n{OverlayDetail.Text}");
        try
        {
            Clipboard.SetContent(data);
        }
        catch (COMException error)
        {
            App.Current.Log($"the clipboard refused the details: {error.Message}");
        }
    }

    private void OnClose(object sender, RoutedEventArgs e) => Close();

    private void OnClosed(object sender, WindowEventArgs args)
    {
        _recovery.OnWindowClosing();
        _keyboard.Detach();
        Session.Disconnect();
        _renderer.Dispose();
    }

    // The keyboard

    private void OnPointerPressed(object sender, PointerRoutedEventArgs e)
    {
        Display.Focus(FocusState.Pointer);
        e.Handled = true;  // else the window's root takes the focus away again
    }

    private void OnDisplayFocus(bool isFocused)
    {
        _isDisplayFocused = isFocused;
        if (isFocused)
        {
            // The host's lock may have changed while it was elsewhere (client specification 7.3).
            _keyboard.SyncCapsLock();
        }
        else
        {
            _keyboard.ReleaseAll();
        }
        ShowState();
    }

    private void OnActivated(object sender, WindowActivatedEventArgs args)
    {
        if (args.WindowActivationState == WindowActivationState.Deactivated)
        {
            _keyboard.ReleaseAll();
        }
        else if (_isDisplayFocused)
        {
            _keyboard.SyncCapsLock();
        }
    }

    private void OnKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (_isDisplayFocused && _keyboard.KeyPress(KeyOf(e)))
        {
            e.Handled = true;
            return;
        }
        e.Handled = CommandMenus.RunShortcut(this, e, command =>
        {
            _keyboard.YieldToWindow();
            if (command == WindowCommand.FullScreen)
            {
                ToggleFullScreen();
                return true;
            }
            return false;
        });
    }

    private void OnKeyUp(object sender, KeyRoutedEventArgs e) => e.Handled = _isDisplayFocused && _keyboard.KeyRelease(KeyOf(e));

    private static HostKeyEvent KeyOf(KeyRoutedEventArgs e) =>
        new(e.KeyStatus.ScanCode, e.KeyStatus.IsExtendedKey, (uint)e.Key, e.KeyStatus.WasKeyDown);
}
