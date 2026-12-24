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
using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Beebium.Client.Indicators;
using Beebium.Client.Keyboard;
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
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
    private readonly SessionIndicators _indicators;
    private readonly Dictionary<string, LedView> _leds = [];
    private readonly StorageView _storage;
    private readonly SoundView _sound;
    private readonly ProcessorView _processor;
    private readonly ToggleMenuFlyoutItem _showSidebar = new()
    {
        Text = "Sidebar",
        KeyboardAcceleratorTextOverride = WindowShortcuts.For(WindowCommand.Sidebar).Text,
    };

    private readonly MenuFlyoutItem _save, _saveAs, _rename, _move;
    private bool _isClosing, _mayClose;

    /// <param name="launched">The server, when this client started it for this window.</param>
    public MachineWindow(Endpoint endpoint, LaunchedServer? launched)
    {
        InitializeComponent();
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "Assets", "beebium.ico"));
        Session = new MachineSession(App.Current.HostFingerprint, ProtocolFingerprint.Value, App.Current.Log);
        Machine = new SessionMachine(Session, launched, App.Current.Log);
        _save = CommandMenus.Item("Save", () => _ = Save(), WindowCommand.Save);
        _saveAs = CommandMenus.Item("Save As...", () => _ = SaveAs(), WindowCommand.SaveAs);
        _rename = CommandMenus.Item("Rename...", () => _ = Rename());
        _move = CommandMenus.Item("Move...", () => _ = Move());
        Machine.Changed += ShowState;
        AppWindow.Closing += (sender, e) =>
        {
            if (!_mayClose)
            {
                e.Cancel = true;
                _ = RequestClose(isQuitting: false);
            }
        };
        _recovery = new ConnectionRecovery(Session, TimeProvider.System);
        _keyboard = new KeyboardInput(new WindowsKeyboard(),
            action => DispatcherQueue.TryEnqueue(DispatcherQueuePriority.Low, () => action()));
        _keyboard.SetMapping(App.Current.CurrentMapping);
        _renderer = new DisplayRenderer(Session.Frames, App.Current.Log);
        Surface.Children.Add(_renderer.Panel);
        _indicators = new SessionIndicators(Session, App.Current.Log);
        _indicators.Listed += ShowLeds;
        _indicators.ValueChanged += (name, value) => _leds.GetValueOrDefault(name)?.Show(value);
        _storage = new StorageView(Session, _indicators);
        var mixer = new Mixer(App.Current.Settings.Current.Mixer);
        mixer.Changed += (control, setting) => App.Current.Settings.UpdateOften(s => s.WithMixer(control, setting));
        _sound = new SoundView(Session, new SessionAudio(Session, mixer, r => new WasapiOutput(r, App.Current.Log), App.Current.Log));
        _processor = new ProcessorView(Session);
        BuildMenus();
        BuildSidebar();
        SizeForPicture();

        Session.Connected += OnConnected;
        Session.ConnectionFailed += OnConnectionFailed;
        Session.IdentityChanged += ShowState;
        Session.GuestReadyReported += _keyboard.SetGuestReady;
        _recovery.VerdictChanged += OnVerdictChanged;
        App.Current.Power.WillSleep += _recovery.OnWillSleep;
        App.Current.Power.DidWake += _recovery.OnWake;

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
        Root.AllowDrop = true;
        Root.DragOver += (_, e) => _storage.OnWindowDragOver(e);
        Root.Drop += (_, e) => _ = OnDrop(e);

        _ = Session.Connect(endpoint);
        ShowState();
    }

    public MachineSession Session { get; }
    public SessionMachine Machine { get; }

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
        var sidebar = App.Current.Settings.Current.IsSidebarShown ? SidebarWidth * scale : 0;
        AppWindow.ResizeClient(new SizeInt32((int)((PictureWidth * times) + sidebar), (int)((PictureHeight * times) + (MenuAndStatus * scale))));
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
        Menus.Items.Add(CommandMenus.Menu("File", _save, _saveAs, _rename, _move, new MenuFlyoutSeparator(),
            CommandMenus.Item("Machines", () => App.Current.ShowHome(), WindowCommand.ShowMachines), new MenuFlyoutSeparator(),
            CommandMenus.Item("Close Window", () => _ = RequestClose(isQuitting: false), WindowCommand.CloseWindow),
            CommandMenus.Item("Quit", () => _ = App.Current.Quit(), WindowCommand.Quit)));
        Menus.Items.Add(CommandMenus.Menu("View", _showSidebar, _fullScreen, new MenuFlyoutSeparator(), mappings));
        Menus.Items.Add(CommandMenus.Help(this));
    }

    private void ToggleFullScreen() => AppWindow.SetPresenter(
        AppWindow.Presenter.Kind == AppWindowPresenterKind.FullScreen ? AppWindowPresenterKind.Default : AppWindowPresenterKind.FullScreen);

    /// <summary>Full screen is the picture alone.</summary>
    private void ShowPresenter()
    {
        var isFullScreen = AppWindow.Presenter.Kind == AppWindowPresenterKind.FullScreen;
        _fullScreen.IsChecked = isFullScreen;
        Menus.ShowIf(!isFullScreen);
        StatusBar.ShowIf(!isFullScreen);
        ShowSidebar();
    }

    // The sidebar

    public double SidebarWidth => 320;

    private void BuildSidebar()
    {
        foreach (var mode in Enum.GetValues<SidebarMode>())
        {
            Modes.Items.Add(new SelectorBarItem { Text = mode.ToString(), Tag = mode, IsSelected = mode == App.Current.Settings.Current.SidebarMode });
        }
        _showSidebar.Click += (_, _) => ToggleSidebar();
        ShowSidebar();
    }

    private void OnModeSelected(SelectorBar sender, SelectorBarSelectionChangedEventArgs args)
    {
        if (sender.SelectedItem?.Tag is SidebarMode mode)
        {
            ModeContent.Content = mode switch
            {
                SidebarMode.Sound => _sound,
                SidebarMode.Processor => _processor,
                _ => _storage,
            };
            App.Current.Settings.Update(s => s with { SidebarMode = mode });
        }
    }

    private void ToggleSidebar()
    {
        App.Current.Settings.Update(s => s with { IsSidebarShown = !s.IsSidebarShown });
        ShowSidebar();
    }

    private void ShowSidebar()
    {
        var isShown = App.Current.Settings.Current.IsSidebarShown;
        _showSidebar.IsChecked = isShown;
        Sidebar.ShowIf(isShown && AppWindow.Presenter.Kind != AppWindowPresenterKind.FullScreen);
    }

    private async Task OnDrop(DragEventArgs e)
    {
        if (!e.Handled)
        {
            // What comes of it is said there.
            Modes.SelectedItem = Modes.Items[(int)SidebarMode.Storage];
            await _storage.OnWindowDrop(e);
        }
    }

    // Else the click would take the focus to the window's root.
    private void OnSidebarPressed(object sender, PointerRoutedEventArgs e) => e.Handled = true;

    private void ShowLeds()
    {
        Leds.Children.Clear();
        _leds.Clear();
        foreach (var led in _indicators.Leds)
        {
            Leds.Children.Add(_leds[led.Name] = new LedView(led));
        }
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
        // The name and nothing else; a mark of the platform's for what a close would lose (client specification 5.7, 5.3).
        Title = Session.Identity.Name.Length == 0 ? "Beebium" : Machine.HasUnsavedChanges ? $"*{machine}" : machine;
        MachineText.Text = Session.Identity.Description.Length > 0
            ? $"{Session.Identity.ModelName}, {Session.Identity.Description}" : Session.Identity.ModelName;
        // A machine not yet saved is no document, so its first save is Save.
        _save.IsEnabled = Machine.CanSave;
        _saveAs.IsEnabled = _move.IsEnabled = Machine.CanMove;
        _rename.IsEnabled = Session.IsConnected;
        var remote = Session.IsConnected && !Session.IsServerLocal ? "The machine is on another computer, so it cannot be saved from here." : null;
        ToolTipService.SetToolTip(_save, remote);
        ToolTipService.SetToolTip(_saveAs, remote);
        ToolTipService.SetToolTip(_move, remote);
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
        var isAvailable = Session.IsConnected && _failure is null && _recovery.Verdict == ConnectionVerdict.Live;
        SidebarBanner.Text = $"Not available: {ConnectionText.Text}";
        SidebarBanner.ShowIf(!isAvailable);
        ModeContent.IsEnabled = isAvailable;
        ModeContent.Opacity = isAvailable ? 1 : 0.4;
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
        Controls.Copy($"{OverlayTitle.Text}\n{OverlayDetail.Text}");
    }

    private void OnClose(object sender, RoutedEventArgs e) => _ = RequestClose(isQuitting: false);

    // The machine as a document

    private async Task<bool> Save() => Machine.IsSaved ? await Report(Machine.Save(), "Save") : await SaveAs();

    private async Task<bool> SaveAs()
    {
        var suggested = Machine.IsSaved ? $"{Session.DisplayName} Copy" : Session.DisplayName;
        return await MachineDialogs.Name(this, "Save the machine", "Save", suggested, FileDialog.SaveMachine, canReplace: true, isFolderName: true) is { } chosen
            && await Report(Machine.SaveTo(chosen.Chosen, chosen.MayReplace), "Save");
    }

    private async Task Rename()
    {
        if (await MachineDialogs.Name(this, "Rename the machine", "Rename", Session.DisplayName, null, canReplace: false, isFolderName: Machine.IsSaved) is { } chosen)
        {
            await Report(Machine.Rename(chosen.Chosen), "Rename");
        }
    }

    private async Task Move()
    {
        if (await MachineDialogs.Name(this, "Move the machine", "Move", Session.DisplayName, FileDialog.MoveMachine, canReplace: false, isFolderName: true) is { } chosen)
        {
            await Report(Machine.MoveTo(chosen.Chosen), "Move");
        }
    }

    private async Task<bool> Report(Task<string?> command, string title)
    {
        if (await command is not { } failure)
        {
            return true;
        }
        await MachineDialogs.Tell(this, title, failure);
        return false;
    }

    // Closing

    /// <summary>
    /// Every way of closing the window (client specification 4.5): asks what
    /// must be asked, ends the server when it is ours alone, and closes.
    /// </summary>
    /// <returns>False if the user would rather it stayed.</returns>
    public async Task<bool> RequestClose(bool isQuitting)
    {
        if (_isClosing)
        {
            return false;
        }
        _isClosing = true;
        try
        {
            var isRunning = Session.IsConnected && _recovery.Verdict == ConnectionVerdict.Live;
            var action = CloseAction.Disconnect;
            if (isRunning)
            {
                var clients = Machine.IsOurs ? await Machine.CountClients() : 1;
                action = isQuitting ? CloseDecision.OnQuit(Machine.IsOurs, clients) : CloseDecision.OnClose(Machine.IsOurs, clients);
            }
            if (action == CloseAction.Ask)
            {
                switch (await MachineDialogs.Ask(this, $"Shut down {Session.DisplayName}?",
                    "Others are connected to this machine. Shutting it down ends it for them too.", "Shut Down", "Leave Running", isDestructive: true))
                {
                    case MachineDialogs.Answer.Cancel:
                        return false;
                    case MachineDialogs.Answer.Yes:
                        action = CloseAction.ShutDown;
                        break;
                    default:
                        action = CloseAction.Disconnect;
                        break;
                }
            }
            if (action == CloseAction.ShutDown && Machine is { IsSaved: false, HasUnsavedChanges: true })
            {
                switch (await MachineDialogs.Ask(this, $"Save {Session.DisplayName}?",
                    "The machine has written to its discs, and what it wrote is lost if it is not saved.", "Save...", "Don't Save"))
                {
                    case MachineDialogs.Answer.Cancel:
                        return false;
                    case MachineDialogs.Answer.Yes when !await SaveAs():
                        return false;
                }
            }
            if (action == CloseAction.Disconnect && isRunning && Machine.IsOurs && !await Report(Machine.Release(), "Leave Running"))
            {
                return false;
            }
            _recovery.OnWindowClosing();
            if (action == CloseAction.ShutDown)
            {
                // The window has done with the user; the server takes a moment.
                AppWindow.Hide();
                _sound.Stop();
                await Machine.ShutDown();
            }
            _mayClose = true;
            Close();
            return true;
        }
        finally
        {
            _isClosing = false;
        }
    }

    private void OnClosed(object sender, WindowEventArgs args)
    {
        App.Current.Power.WillSleep -= _recovery.OnWillSleep;
        App.Current.Power.DidWake -= _recovery.OnWake;
        _recovery.OnWindowClosing();
        _sound.Stop();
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
            switch (command)
            {
                case WindowCommand.FullScreen:
                    ToggleFullScreen();
                    return true;
                case WindowCommand.Sidebar:
                    ToggleSidebar();
                    return true;
                case WindowCommand.Save when Machine.CanSave:
                    _ = Save();
                    return true;
                case WindowCommand.SaveAs when Machine.CanMove:
                    _ = SaveAs();
                    return true;
                case WindowCommand.CloseWindow:
                    // After the key event, which the window must outlive.
                    DispatcherQueue.TryEnqueue(() => _ = RequestClose(isQuitting: false));
                    return true;
                default:
                    return false;
            }
        });
    }

    private void OnKeyUp(object sender, KeyRoutedEventArgs e) => e.Handled = _isDisplayFocused && _keyboard.KeyRelease(KeyOf(e));

    private static HostKeyEvent KeyOf(KeyRoutedEventArgs e) =>
        new(e.KeyStatus.ScanCode, e.KeyStatus.IsExtendedKey, (uint)e.Key, e.KeyStatus.WasKeyDown);
}
