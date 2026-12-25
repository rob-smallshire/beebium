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

using Beebium.Client;
using Beebium.Client.Application;
using Beebium.Client.Connection;
using Beebium.Client.Discovery;
using Beebium.Client.Keyboard;
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;

namespace Beebium;

/// <summary>
/// The client: its log, its settings, the machines on the network and its
/// windows. It ends when its last window closes.
/// </summary>
public partial class App : Application
{
    private readonly UserDirectories _directories = UserDirectories.ForThisUser;
    private readonly ClientLog _log;
    private readonly DispatcherQueue _uiThread = DispatcherQueue.GetForCurrentThread();
    private readonly DnsSdBrowser _browser;
    private readonly List<DiscoveredMachine> _machines = [];
    private readonly List<MachineWindow> _machineWindows = [];
    private readonly ServerLauncher _launcher;
    private readonly LaunchOrdinals _ordinals = new();
    private readonly MappingSwitch _mappingSwitch;
    private ServerLocation? _servers;
    private HomeWindow? _home;
    private NewMachineWindow? _newMachine;
    private readonly string? _request;
    private readonly SingleInstance? _instance;
    private readonly Queue<string?> _requests = new();
    private bool _isLaunching, _isQuitting, _isServingRequests;

    /// <param name="request">What it was started with (<see cref="StartRequest"/>).</param>
    /// <param name="instance">Through which later starts hand over theirs; null when another client has the place.</param>
    public App(string? request, SingleInstance? instance)
    {
        _request = request;
        _instance = instance;
        _log = new ClientLog(_directories.LogsDirpath, TimeProvider.System);
        UnhandledException += (_, e) => Log($"UNHANDLED: {e.Exception}");
        Log($"Beebium {AppVersion.Number} ({AppVersion.BuildId}), protocol {ProtocolFingerprint.Value}, {Environment.OSVersion}, {System.Runtime.InteropServices.RuntimeInformation.ProcessArchitecture}");
        InitializeComponent();
        Settings = new SettingsStore(_directories.SettingsFilepath, Log);
        Dialogs = new DialogLocations(Settings, Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), _directories.RootDirpath);
        LoadMappings();
        _mappingSwitch = new MappingSwitch(CurrentMapping.Id);
        _browser = new DnsSdBrowser(Log);
        _launcher = new ServerLauncher(ServerProcess.Start, Log, TimeSpan.FromSeconds(30));
        Power = new SystemPower(_uiThread, Log);
        FindServers();
    }

    internal SystemPower Power { get; }

    /// <summary>The presets and saved machines, as the servers in use tell of them.</summary>
    public PresetCatalogue Presets { get; private set; }
    public SavedMachines Saved { get; private set; }

    /// <summary>The servers in use; null when there are none.</summary>
    internal ServerLocation? Servers => _servers;
    public string DraftsDirpath => _directories.DraftsDirpath;

    public static new App Current => (App)Application.Current;

    /// <summary>The machine list, the set of open windows or the recents changed.</summary>
    public event Action? MachinesChanged;

    public SettingsStore Settings { get; }
    public DialogLocations Dialogs { get; }
    public IReadOnlyList<MappingFile> Mappings { get; private set; }
    /// <summary>Why files among the user's mappings are not offered, a line for each.</summary>
    public IReadOnlyList<string> MappingProblems { get; private set; }
    public string HostFingerprint { get; } = HostIdentity.Fingerprint();
    public bool IsBrowsing { get; private set; }

    /// <summary>The machines advertised now, this host's first.</summary>
    public IReadOnlyList<DiscoveredMachine> Machines => _machines;

    public void Log(string line) => _log.Write(line);

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _browser.Resolved += machine => _uiThread.TryEnqueue(() => UpdateMachines(machine.Key, machine));
        _browser.Removed += key => _uiThread.TryEnqueue(() => UpdateMachines(key, null));
        IsBrowsing = _browser.Start();

        _ = Task.Run(Register);
        _ = Serve(_request);
        _instance?.Listen(request => _uiThread.TryEnqueue(() => _ = Serve(request)), Log);
    }

    // At every start, so that a client moved or replaced is followed.
    private void Register()
    {
        try
        {
            if (Program.SetRegistration(true))
            {
                Log("registered to open beebium:// links and saved machines");
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        {
            Log($"not registered to open links and saved machines: {e.Message}");
        }
    }

    // One at a time: Windows starts a client for each of several documents opened together.
    private async Task Serve(string? request)
    {
        _requests.Enqueue(request);
        if (_isServingRequests)
        {
            return;
        }
        _isServingRequests = true;
        try
        {
            while (_requests.TryDequeue(out var next))
            {
                while (_isLaunching)
                {
                    await Task.Delay(50);
                }
                if (next is null)
                {
                    ShowHome();
                }
                else if (ConnectLink.Parse(next) is { } link)
                {
                    Open(link);
                }
                else
                {
                    await OpenRequested(next);
                }
            }
        }
        finally
        {
            _isServingRequests = false;
        }
    }

    /// <summary>Brings the home window forward, at a page if one is named, else where it was.</summary>
    public HomeWindow ShowHome(HomePage? page = null)
    {
        if (_home is null)
        {
            // A user with machines of their own finds them first (client specification 13.4).
            _home = new HomeWindow(page ?? (Saved.HasAny ? HomePage.Saved : HomePage.Presets));
            _home.Closed += (_, _) => _home = null;
        }
        else if (page is { } asked)
        {
            _home.Show(asked);
        }
        Native.ComeForward(_home);
        return _home;
    }

    /// <summary>The window a machine is configured in before it is started (client specification 5.2), of which there is one.</summary>
    /// <param name="preset">To start from; null for the one used last.</param>
    public async Task ShowNewMachine(PresetListing? preset = null)
    {
        if (!Presets.IsLoaded)
        {
            await Presets.Load();
        }
        if (_servers is not { } servers || Presets.StartingPoint(Settings.Current.LastPresetId) is not { } start)
        {
            ShowHome().ShowFailure("There are no presets to make a machine from.", Presets.Failure);
            return;
        }
        if (_newMachine is null)
        {
            _newMachine = new NewMachineWindow(servers, preset ?? start);
            _newMachine.Closed += (_, _) => _newMachine = null;
        }
        else if (preset is not null)
        {
            _newMachine.Choose(preset);
        }
        Native.ComeForward(_newMachine);
    }

    /// <summary>The user's presets are others than they were.</summary>
    internal void ReloadPresets() => _home?.ReloadPresets();

    public void ShowSettings() => ShowHome().ShowSettings();

    [System.Diagnostics.CodeAnalysis.MemberNotNull(nameof(Presets), nameof(Saved))]
    private void FindServers()
    {
        _servers = ServerLocation.FindOnThisComputer(Settings.Current.ServersDirpath);
        Log(_servers is null ? "servers: none found" : $"servers: {_servers.BinDirpath}, from {_servers.Source}");
        Presets = new PresetCatalogue(_servers, ServerCommand.Run, _directories.ThumbnailsDirpath);
        Saved = new SavedMachines(_servers, ServerCommand.Run, Settings);
    }

    public void UseServers(string dirpath)
    {
        Settings.Update(s => s with { ServersDirpath = dirpath });
        FindServers();
        _newMachine?.Close();
        _home?.Reload();
    }

    // Started with a machine's document, its folder, or a preset's id.
    private async Task OpenRequested(string request)
    {
        if (Path.Exists(request))
        {
            await OpenSaved(request);
            return;
        }
        await Presets.Load();
        if (Presets.Presets.FirstOrDefault(p => p.Id == request) is { } preset)
        {
            await Launch(preset, null);
        }
        else
        {
            ShowHome().ShowFailure("Beebium could not open what it was given.", $"There is no machine or preset \"{request}\".");
        }
    }

    /// <summary>A new machine from a preset, in a window of its own.</summary>
    public Task Launch(PresetListing preset, HomeWindow? from) =>
        Start(preset.Model, preset.Name, () => LaunchArguments.ForPreset(preset.Id, _ordinals.Next(preset.Id)), from);

    /// <summary>A new machine from a preset as it was edited, or from the preset itself if it was not.</summary>
    /// <param name="draftFilepath">Read by the server as it starts, and deleted then.</param>
    /// <returns>Whether it started.</returns>
    public async Task<bool> LaunchDraft(PresetListing preset, string? draftFilepath, ILaunchNotices from)
    {
        var isStarted = await Start(preset.Model, preset.Name, () => LaunchArguments.ForPreset(draftFilepath ?? preset.Id, _ordinals.Next(preset.Id)), from);
        if (draftFilepath is not null)
        {
            File.Delete(draftFilepath);
        }
        return isStarted;
    }

    /// <summary>A saved machine, by its directory or its document; its window, if it has one.</summary>
    public async Task OpenSaved(string path)
    {
        var (machine, failure) = await Saved.Describe(path);
        if (machine is null)
        {
            ShowHome().ShowFailure("Beebium could not read a saved machine.", failure);
            return;
        }
        if (_machineWindows.FirstOrDefault(w => !w.IsEnded && w.Session.Identity.Uuid == machine.Uuid) is { } window)
        {
            Native.ComeForward(window);
        }
        else if (!machine.IsRunning)
        {
            await Start(machine.Model, machine.Name, () => LaunchArguments.ForMachine(machine.MachineDirpath), _home);
        }
        else if (_machines.FirstOrDefault(m => m.IsOnThisHost && m.Uuid == machine.Uuid) is { } running)
        {
            Open(running);
        }
        else
        {
            ShowHome().ShowFailure($"{machine.Name} is already running.", "It was started by another program, and is not among the running machines found.");
        }
    }

    private async Task<bool> Start(string model, string name, Func<IReadOnlyList<string>> arguments, ILaunchNotices? from)
    {
        if (_isLaunching)
        {
            return false;
        }
        _isLaunching = true;
        from?.ShowBusy($"Starting {name}.");
        try
        {
            var outcome = _servers?.ExecutableFor(model) is { } executable
                ? await _launcher.Launch(executable, arguments())
                : new LaunchOutcome(null, "The Beebium server for this machine is not installed on this computer.");
            if (outcome.Server is { } server)
            {
                Native.ComeForward(AddWindow(new MachineWindow(server.Endpoint, server)));
                from?.ShowDone();
            }
            else
            {
                // In the window that asked, if it is still there.
                var notices = _newMachine is not null && ReferenceEquals(from, _newMachine) ? from : ShowHome();
                notices.ShowFailure($"{name} could not be started.", outcome.Failure);
            }
            return outcome.Server is not null;
        }
        finally
        {
            _isLaunching = false;
        }
    }

    /// <summary>
    /// Closes every window, each asking what it must. One that stays keeps
    /// the client running.
    /// </summary>
    public async Task Quit()
    {
        if (_isQuitting)
        {
            return;
        }
        _isQuitting = true;
        foreach (var window in _machineWindows.ToList())
        {
            if (!await window.RequestClose(isQuitting: true))
            {
                _isQuitting = false;
                return;
            }
        }
        _newMachine?.Close();
        _home?.Close();
        _isQuitting = false;
    }

    /// <summary>What the home window says of a machine may have changed.</summary>
    public void NoteMachinesChanged() => MachinesChanged?.Invoke();

    public MachineWindow? WindowFor(DiscoveredMachine machine) =>
        _machineWindows.FirstOrDefault(w => machine.IsMachineOf(w.Session));

    public void Open(DiscoveredMachine machine)
    {
        if (WindowFor(machine) is { } window)
        {
            window.Reopen();
            window.Activate();
        }
        else
        {
            Open(machine.Endpoint);
        }
    }

    /// <summary>A window on the machine there; the one it has already, brought forward, if any.</summary>
    public void Open(Endpoint endpoint)
    {
        var window = _machineWindows.FirstOrDefault(w => w.Session.Endpoint is { } open && open.IsSameAs(endpoint));
        if (window is null)
        {
            window = AddWindow(new MachineWindow(endpoint, null));
            window.Session.Connected += () => Settings.Update(s => s.WithRecent(endpoint));
        }
        else
        {
            window.Reopen();
        }
        Native.ComeForward(window);
    }

    private MachineWindow AddWindow(MachineWindow window)
    {
        _machineWindows.Add(window);
        window.Closed += (_, _) =>
        {
            _machineWindows.Remove(window);
            Settings.Flush();
            MachinesChanged?.Invoke();
        };
        window.Session.Connected += () => MachinesChanged?.Invoke();
        window.Machine.Changed += () =>
        {
            if (window.Machine is { IsSaved: true, CanSave: true, MachineDirpath: var dirpath }
                && Settings.Current.RecentMachines.FirstOrDefault() != dirpath)
            {
                Settings.Update(s => s.WithMachine(dirpath));
                MachinesChanged?.Invoke();
            }
        };
        return window;
    }

    /// <summary>Looks again at the user's mapping files, which may have been added to.</summary>
    [System.Diagnostics.CodeAnalysis.MemberNotNull(nameof(Mappings), nameof(MappingProblems))]
    public void LoadMappings()
    {
        var problems = new List<string>();
        Mappings = MappingCatalogue.Load(_directories.KeyboardMappingsDirpath, problems.Add);
        foreach (var problem in problems.Except(MappingProblems ?? new List<string>()))
        {
            Log(problem);
        }
        MappingProblems = problems;
    }

    public void RevealMappings()
    {
        Directory.CreateDirectory(_directories.KeyboardMappingsDirpath);
        FileDialogs.OpenFolder(_directories.KeyboardMappingsDirpath);
    }

    public void UseMapping(MappingFile mapping)
    {
        Settings.Update(s => s with { KeyboardMappingId = mapping.Id });
        _mappingSwitch.Use(mapping.Id);
        foreach (var window in _machineWindows)
        {
            window.UseMapping(mapping);
        }
    }

    /// <summary>The mapping that Edit, Switch goes to; null when there is none.</summary>
    public MappingFile? SwitchTarget => _mappingSwitch.Target(Mappings);

    /// <returns>Whether there was one to switch to.</returns>
    public bool SwitchMapping()
    {
        // Its file may have gone since it was used.
        LoadMappings();
        if (SwitchTarget is not { } target)
        {
            return false;
        }
        UseMapping(target);
        return true;
    }

    public MappingFile CurrentMapping =>
        Mappings.FirstOrDefault(m => m.Id == Settings.Current.KeyboardMappingId) ?? BuiltInMappings.Logical;

    private void UpdateMachines(string key, DiscoveredMachine? machine)
    {
        if (machine is not null && _machines.Any(machine.IsSameAs))
        {
            return;
        }
        _machines.RemoveAll(m => m.Key == key);
        if (machine is not null)
        {
            _machines.Add(machine);
            _machines.Sort(DiscoveredMachine.Compare);
        }
        MachinesChanged?.Invoke();
    }
}
