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
using Beebium.Client.Controllers;
using Beebium.Client.Indicators;
using Beebium.Client.Keyboard;
using Beebium.Client.Peripherals;
using Beebium.Client.Machines;
using Beebium.Client.Pointing;
using Beebium.Client.Selection;
using Beebium.Client.Servers;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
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
    private readonly MemoryView _memory;
    private readonly PeripheralsView _peripherals;
    private readonly VideoView _video;
    private readonly SoundView _sound;
    private readonly KeyboardView _keys;
    private readonly ProcessorView _processor;
    private readonly NetworkView _network;
    private readonly SessionTyping _typing;
    private readonly Dictionary<SidebarMode, RadioMenuFlyoutItem> _modeItems = [];
    private readonly ToggleMenuFlyoutItem _showStatusBar = new() { Text = "Status Bar" };
    private readonly MenuFlyoutItem _paste, _copy, _copyColumns, _copyGraphics, _switchMapping;
    private readonly ToggleMenuFlyoutItem _selectText = new() { Text = "Select Screen Text", KeyboardAcceleratorTextOverride = WindowShortcuts.For(WindowCommand.SelectText).Text };
    private readonly RadioMenuFlyoutItem _mode7Codes = new() { Text = "Character Codes", GroupName = "Mode7" }, _mode7Displayed = new() { Text = "Displayed Characters", GroupName = "Mode7" };
    private readonly ScreenSelection _selection;
    private readonly SessionPointers _pointers;
    private readonly DisplayInput _input;
    private readonly SessionControllers _controllers;
    private readonly DispatcherQueueTimer _gamepadTimer = DispatcherQueue.GetForCurrentThread().CreateTimer();
    private bool _isActive;
    private readonly ToggleMenuFlyoutItem _showSidebar = new()
    {
        Text = "Sidebar",
        KeyboardAcceleratorTextOverride = WindowShortcuts.For(WindowCommand.Sidebar).Text,
    };

    private readonly MenuFlyoutItem _save, _saveAs, _rename, _move;
    private bool _isClosing, _mayClose, _isUnlinked;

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
        _pointers = new SessionPointers(Session, () => App.Current.Settings.Current.HostPointer, App.Current.Log);
        _controllers = new SessionControllers(Session, new XInputGamepads(), App.Current.Log);
        _gamepadTimer.Interval = TimeSpan.FromMilliseconds(10);
        _gamepadTimer.Tick += (_, _) => _controllers.Update(_isActive);
        _controllers.Changed += () =>
        {
            if (_controllers.Groups.Count > 0)
            {
                _gamepadTimer.Start();
            }
            else
            {
                _gamepadTimer.Stop();
            }
        };
        var peripherals = new SessionPeripherals(Session, App.Current.Log);
        _storage = new StorageView(Session, _indicators, peripherals);
        _memory = new MemoryView(Session);
        _peripherals = new PeripheralsView(Session, peripherals, _pointers, _controllers);
        _video = new VideoView(App.Current.Settings.Current.Video, FocusMachine);
        _video.Changed += () => _renderer.Video = _video.Settings;
        _renderer.Video = _video.Settings;
        _selection = new ScreenSelection(Session, () => App.Current.Settings.Current.CopiesMode7AsDisplayed, App.Current.Log);
        _selection.Changed += () => _renderer.Selection = _selection.Overlay();
        _renderer.Resized += PlaceSelection;
        _video.Changed += PlaceSelection;
        _input = new DisplayInput(Surface, _renderer, _selection, _pointers, _keyboard);
        _input.TextModeChanged += ShowState;
        var mixer = new Mixer(App.Current.Settings.Current.Mixer);
        mixer.Changed += (control, setting) => App.Current.Settings.UpdateOften(s => s.WithMixer(control, setting));
        _sound = new SoundView(Session, new SessionAudio(Session, mixer, r => new WasapiOutput(r, App.Current.Log), App.Current.Log));
        _keys = new KeyboardView(_keyboard, Tap);
        _processor = new ProcessorView(Session);
        _network = new NetworkView(Session, () => KeyRow.For(_keyboard.Mapping, Session.KeyTable).FirstOrDefault(k => k is { BbcKey: "Break", BbcShift: false, BbcCtrl: false })?.HostKey ?? "",
            () => Tap("Break", false, false), FocusMachine);
        _typing = new SessionTyping(Session, App.Current.Log);
        _typing.Changed += ShowState;
        _paste = CommandMenus.Item("Paste", () => _ = Paste(), WindowCommand.Paste);
        _copy = CommandMenus.Item("Copy", () => _ = CopyScreen(Interpretation.Rows), WindowCommand.Copy);
        _copyColumns = CommandMenus.Item("Copy as Columns", () => _ = CopyScreen(Interpretation.Columns), WindowCommand.CopyColumns);
        _copyGraphics = CommandMenus.Item("Copy Text from Graphics", () => _ = CopyScreen(Interpretation.Anywhere), WindowCommand.CopyGraphicsText);
        _switchMapping = CommandMenus.Item("", SwitchMapping, WindowCommand.SwitchMapping);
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
        _keys.Update();
        ShowState();
    }

    /// <summary>The largest whole multiple of a full picture that sits well on the screen.</summary>
    private void SizeForPicture()
    {
        var video = _video.Settings;
        var margins = video.Style().HasEdgeMargin ? 1 - (2 * video.Margin()) : 1;
        double pictureWidth = 640 * video.PixelAspect() / margins, pictureHeight = 512 / margins;
        const double MenuAndStatus = 40 + 26;
        var scale = Native.ScaleOf(this);
        var screen = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Nearest).WorkArea;
        var times = Math.Max(1, Math.Floor(((screen.Height * 0.85) - (MenuAndStatus * scale)) / pictureHeight));
        var sidebar = App.Current.Settings.Current.IsSidebarShown ? SidebarWidth * scale : 0;
        AppWindow.ResizeClient(new SizeInt32((int)Math.Ceiling((pictureWidth * times) + sidebar), (int)Math.Ceiling((pictureHeight * times) + (MenuAndStatus * scale))));
    }

    private void BuildMenus()
    {
        _fullScreen.Click += (_, _) => ToggleFullScreen();
        _showStatusBar.Click += (_, _) =>
        {
            App.Current.Settings.Update(s => s with { IsStatusBarShown = !s.IsStatusBarShown });
            ShowPresenter();
        };
        foreach (var mode in Enum.GetValues<SidebarMode>())
        {
            var item = _modeItems[mode] = new RadioMenuFlyoutItem { Text = mode.ToString(), GroupName = "SidebarMode", KeyboardAcceleratorTextOverride = WindowShortcuts.For(mode).Text };
            item.Click += (_, _) => ToggleMode(mode);
        }
        Menus.Items.Add(CommandMenus.Menu("File", _save, _saveAs, _rename, _move, new MenuFlyoutSeparator(),
            CommandMenus.Item("Machines", () => App.Current.ShowHome(), WindowCommand.ShowMachines),
            CommandMenus.Item("Settings...", App.Current.ShowSettings), new MenuFlyoutSeparator(),
            CommandMenus.Item("Close Window", () => _ = RequestClose(isQuitting: false), WindowCommand.CloseWindow),
            CommandMenus.Item("Quit", () => _ = App.Current.Quit(), WindowCommand.Quit)));
        _selectText.Click += (_, _) => _input.IsTextMode = _selectText.IsChecked;
        _mode7Codes.Click += (_, _) => App.Current.Settings.Update(s => s with { CopiesMode7AsDisplayed = false });
        _mode7Displayed.Click += (_, _) => App.Current.Settings.Update(s => s with { CopiesMode7AsDisplayed = true });
        var mode7 = new MenuFlyoutSubItem { Text = "Mode 7 Copies As", Items = { _mode7Codes, _mode7Displayed } };
        // One setting for every window, so shown afresh.
        mode7.Loaded += (_, _) => (App.Current.Settings.Current.CopiesMode7AsDisplayed ? _mode7Displayed : _mode7Codes).IsChecked = true;
        Menus.Items.Add(CommandMenus.Menu("Edit", _copy, _copyColumns, _copyGraphics, _paste, new MenuFlyoutSeparator(), _selectText, mode7,
            new MenuFlyoutSeparator(), _switchMapping));
        var hostPointer = new MenuFlyoutSubItem { Text = "Host Pointer" };
        foreach (var (state, text) in new[] { (HostPointerState.Hidden, "Hidden"), (HostPointerState.ShownWhenApart, "Shown When Apart"), (HostPointerState.Shown, "Shown") })
        {
            var item = new RadioMenuFlyoutItem { Text = text, GroupName = "HostPointer" };
            item.Click += (_, _) =>
            {
                App.Current.Settings.Update(s => s with { HostPointer = state });
                _pointers.Update();
            };
            // One setting for every window, so shown afresh.
            item.Loaded += (_, _) => item.IsChecked = App.Current.Settings.Current.HostPointer == state;
            hostPointer.Items.Add(item);
        }
        Menus.Items.Add(CommandMenus.Menu("View", new MenuFlyoutItemBase[] { _showSidebar, _showStatusBar, _fullScreen, hostPointer, new MenuFlyoutSeparator() }.Concat(_modeItems.Values).ToArray()));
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
        _showStatusBar.IsChecked = App.Current.Settings.Current.IsStatusBarShown;
        StatusBar.ShowIf(!isFullScreen && App.Current.Settings.Current.IsStatusBarShown);
        ShowSidebar();
    }

    // The sidebar

    public double SidebarWidth => 320;

    private void BuildSidebar()
    {
        foreach (var mode in Enum.GetValues<SidebarMode>())
        {
            var item = new SelectorBarItem { Icon = ModeIcons.For(mode), Padding = new Thickness(8, 7, 8, 5), Tag = mode, IsSelected = mode == App.Current.Settings.Current.SidebarMode };
            AutomationProperties.SetName(item, mode.ToString());
            ToolTipService.SetToolTip(item, $"{mode} ({WindowShortcuts.For(mode).Text})");
            Modes.Items.Add(item);
        }
        _showSidebar.Click += (_, _) => ToggleSidebar();
        ShowPresenter();
    }

    private void OnModeSelected(SelectorBar sender, SelectorBarSelectionChangedEventArgs args)
    {
        if (sender.SelectedItem?.Tag is SidebarMode mode)
        {
            ModeContent.Content = mode switch
            {
                SidebarMode.Memory => _memory,
                SidebarMode.Peripherals => _peripherals,
                SidebarMode.Video => _video,
                SidebarMode.Sound => _sound,
                SidebarMode.Keyboard => _keys,
                SidebarMode.Processor => _processor,
                SidebarMode.Network => _network,
                _ => _storage,
            };
            ModeHeading.Text = mode.ToString();
            _modeItems[mode].IsChecked = true;
            App.Current.Settings.Update(s => s with { SidebarMode = mode });
            ShowMode();
        }
    }

    // A mode follows its machine only while it is there to be seen.
    private void ShowMode()
    {
        foreach (var mode in new ISidebarMode[] { _memory, _peripherals, _keys, _processor, _network })
        {
            mode.IsShown = ModeContent.Content == mode && Sidebar.Visibility == Visibility.Visible;
        }
    }

    /// <summary>Shows the sidebar in a mode; hides it when it is showing that one.</summary>
    private void ToggleMode(SidebarMode mode)
    {
        var item = Modes.Items[(int)mode];
        if (!App.Current.Settings.Current.IsSidebarShown || Modes.SelectedItem == item)
        {
            ToggleSidebar();
        }
        Modes.SelectedItem = item;
        // A click on the item in use would clear its mark.
        _modeItems[mode].IsChecked = true;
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
        ShowMode();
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
            Leds.Children.Add(_leds[led.Name] = new LedView(led, key => Tap(key, false, false)));
        }
    }

    // The connection

    private void OnConnected()
    {
        _selection.Cancel();
        _failure = null;
        _keyboard.Attach(Session.KeyTable, Session.Send);
        _keys.Use(Session.KeyTable);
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
        _pointers.IsLive = _recovery.Verdict == ConnectionVerdict.Live;
        if (_recovery.Verdict != ConnectionVerdict.Live)
        {
            // Its still may be gone, and the machine can say nothing of it.
            _input.IsTextMode = false;
            _selection.Cancel();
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
            : Session.IsConnected ? "Connected" : "Connecting";
        ToolTipService.SetToolTip(ConnectionText, Session.Endpoint?.ToString());
        VersionText.Say(Session.VersionNotice);
        ToolTipService.SetToolTip(VersionText, Session.VersionNotice);
        var isAvailable = Session.IsConnected && _failure is null && _recovery.Verdict == ConnectionVerdict.Live;
        SidebarBanner.Text = $"Not available: {ConnectionText.Text}";
        SidebarBanner.ShowIf(!isAvailable);
        ModeContent.IsEnabled = isAvailable;
        ModeContent.Opacity = isAvailable ? 1 : 0.4;
        MappingText.Text = _keyboard.Mapping.Name;
        var other = App.Current.SwitchTarget;
        _switchMapping.Text = other is null ? "Switch to Previous Keyboard Mapping" : $"Switch to {other.Name} Keyboard Mapping";
        _switchMapping.IsEnabled = other is not null;
        Link.ShowIf(Session.IsConnected && Machine.IsOurs);
        var apart = _isUnlinked ? 4.2 : 2.2;
        Canvas.SetLeft(LeftLink, 4 - apart);
        Canvas.SetLeft(RightLink, 4 + apart);
        AutomationProperties.SetName(Link, _isUnlinked ? "Unlinked" : "Linked");
        ToolTipService.SetToolTip(Link, _isUnlinked
            ? "Unlinked: the machine will keep running when this window closes. Click to re-link."
            : "Linked: closing this window will shut down the machine. Click to unlink.");
        _paste.IsEnabled = isAvailable && !_typing.IsPasting;
        _copy.IsEnabled = _copyColumns.IsEnabled = _copyGraphics.IsEnabled = _selectText.IsEnabled = isAvailable;
        _selectText.IsChecked = _input.IsTextMode;
        CancelPaste.ShowIf(_typing.IsPasting);
        KeysText.Text = _typing.IsPasting ? "Pasting" : _input.IsTextMode ? "Selecting screen text (Esc to end)" : _isDisplayFocused && _keyboard.IsAttached ? "Keys go to the BBC Micro" : "Keys go to this window";
    }

    /// <summary>Whether the machine is to outlive the window. Nothing comes of it until the window closes.</summary>
    private void OnLink(object sender, RoutedEventArgs e)
    {
        _isUnlinked = !_isUnlinked;
        ShowState();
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
                action = isQuitting ? CloseDecision.OnQuit(Machine.IsOurs, clients, _isUnlinked) : CloseDecision.OnClose(Machine.IsOurs, clients, _isUnlinked);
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
        _gamepadTimer.Stop();
        _selection.Cancel();
        _keyboard.Detach();
        Session.Disconnect();
        _renderer.Dispose();
    }

    // The screen's text

    private void PlaceSelection()
    {
        var (width, height) = _renderer.Pixels;
        _selection.SetView(width, height, _video.Settings);
    }

    /// <summary>Copies the selection, or with none the whole screen; a beep says that there is nothing to copy.</summary>
    private async Task CopyScreen(Interpretation interpretation)
    {
        var copy = await _selection.Copy(interpretation);
        if (copy.Problem is not null)
        {
            await MachineDialogs.Tell(this, "Copy", copy.Problem);
        }
        else if (copy.Text is null)
        {
            Native.Beep();
        }
        else
        {
            Controls.Copy(copy.Text.ReplaceLineEndings("\r\n"));
        }
    }

    // The keyboard

    /// <summary>Presses a BBC key for a click; a beep says that it cannot be.</summary>
    private async void Tap(string bbcKey, bool withShift, bool withCtrl)
    {
        if (!await _keyboard.Tap(bbcKey, withShift, withCtrl))
        {
            Native.Beep();
        }
    }

    /// <summary>Types the clipboard's text on the machine's keyboard (client specification 7.5).</summary>
    private async Task Paste()
    {
        var clipboard = Windows.ApplicationModel.DataTransfer.Clipboard.GetContent();
        if (!clipboard.Contains(Windows.ApplicationModel.DataTransfer.StandardDataFormats.Text))
        {
            await MachineDialogs.Tell(this, "Paste", "There is no text on the clipboard to type into the machine.");
        }
        else if (await _typing.Paste(await clipboard.GetTextAsync()) is { } failure)
        {
            await MachineDialogs.Tell(this, "Paste", failure);
        }
    }

    private void SwitchMapping()
    {
        if (!App.Current.SwitchMapping())
        {
            Native.Beep();
            ShowState();
        }
    }

    private void OnCancelPaste(object sender, RoutedEventArgs e) => _ = _typing.Cancel();

    private void OnPointerPressed(object sender, PointerRoutedEventArgs e)
    {
        Display.Focus(FocusState.Pointer);
        e.Handled = true;  // else the window's root takes the focus away again
    }

    // A menu or a list that closes hands the focus to the menu bar, being first, where the machine's keys would work
    // the menus. Tab has a direction, and a click on the bar comes from the display.
    private void OnMenusGettingFocus(UIElement sender, GettingFocusEventArgs e)
    {
        if (e.Direction == FocusNavigationDirection.None && e.OldFocusedElement != Display)
        {
            e.TrySetNewFocusedElement(Display);
        }
    }

    private void FocusMachine() => Display.Focus(FocusState.Programmatic);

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
        _isActive = args.WindowActivationState != WindowActivationState.Deactivated;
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
        if (_isDisplayFocused && _input.KeyDown(e.Key))
        {
            e.Handled = true;
            return;
        }
        if (_isDisplayFocused && _typing.IsPasting && e.Key == Windows.System.VirtualKey.Escape)
        {
            // The one key that is not the machine's while it is typed for.
            _ = _typing.Cancel();
            e.Handled = true;
            return;
        }
        if (_isDisplayFocused && _keyboard.KeyPress(KeyOf(e)))
        {
            e.Handled = true;
            return;
        }
        e.Handled = CommandMenus.RunShortcut(this, e, command =>
        {
            _keyboard.YieldToWindow();
            if (WindowShortcuts.SidebarModeOf(command) is { } mode)
            {
                ToggleMode(mode);
                return true;
            }
            switch (command)
            {
                case WindowCommand.FullScreen:
                    ToggleFullScreen();
                    return true;
                case WindowCommand.Sidebar:
                    ToggleSidebar();
                    return true;
                case WindowCommand.Paste when _paste.IsEnabled:
                    _ = Paste();
                    return true;
                case WindowCommand.Copy when _copy.IsEnabled:
                    _ = CopyScreen(Interpretation.Rows);
                    return true;
                case WindowCommand.CopyColumns when _copy.IsEnabled:
                    _ = CopyScreen(Interpretation.Columns);
                    return true;
                case WindowCommand.CopyGraphicsText when _copy.IsEnabled:
                    _ = CopyScreen(Interpretation.Anywhere);
                    return true;
                case WindowCommand.SelectText when _selectText.IsEnabled:
                    _input.IsTextMode = !_input.IsTextMode;
                    return true;
                case WindowCommand.SwitchMapping:
                    SwitchMapping();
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
        // Else a key kept from the machine would move the focus; Alt's are the desktop's.
        e.Handled |= _isDisplayFocused && _input.IsTextMode && !CommandMenus.HeldNow().HasFlag(HostModifiers.Alt);
    }

    private void OnKeyUp(object sender, KeyRoutedEventArgs e)
    {
        _input.KeyUp();
        e.Handled = _isDisplayFocused && _keyboard.KeyRelease(KeyOf(e));
    }

    private static HostKeyEvent KeyOf(KeyRoutedEventArgs e) =>
        new(e.KeyStatus.ScanCode, e.KeyStatus.IsExtendedKey, (uint)e.Key, e.KeyStatus.WasKeyDown);
}
