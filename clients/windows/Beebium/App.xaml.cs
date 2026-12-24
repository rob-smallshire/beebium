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
    private HomeWindow? _home;

    public App()
    {
        _log = new ClientLog(_directories.LogsDirpath, TimeProvider.System);
        UnhandledException += (_, e) => Log($"UNHANDLED: {e.Exception}");
        Log($"Beebium {AboutDialog.Version}, protocol {ProtocolFingerprint.Value}, {Environment.OSVersion}, {System.Runtime.InteropServices.RuntimeInformation.ProcessArchitecture}");
        InitializeComponent();
        Settings = ClientSettings.Load(_directories.SettingsFilepath, Log);
        Mappings = MappingCatalogue.Load(_directories.KeyboardMappingsDirpath, Log);
        _browser = new DnsSdBrowser(Log);
    }

    public static new App Current => (App)Application.Current;

    /// <summary>The machine list, the set of open windows or the recents changed.</summary>
    public event Action? MachinesChanged;

    public ClientSettings Settings { get; private set; }
    public IReadOnlyList<MappingFile> Mappings { get; }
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

        var link = Environment.GetCommandLineArgs().Skip(1).Select(ConnectLink.Parse).FirstOrDefault(e => e is not null);
        if (link is not null)
        {
            Open(link);
        }
        else
        {
            ShowHome();
        }
    }

    public void ShowHome()
    {
        if (_home is null)
        {
            _home = new HomeWindow();
            _home.Closed += (_, _) => _home = null;
        }
        _home.Activate();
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
            window = new MachineWindow(endpoint);
            _machineWindows.Add(window);
            window.Closed += (_, _) =>
            {
                _machineWindows.Remove(window);
                MachinesChanged?.Invoke();
            };
            window.Session.Connected += () =>
            {
                Save(Settings.WithRecent(endpoint));
                MachinesChanged?.Invoke();
            };
        }
        else
        {
            window.Reopen();
        }
        window.Activate();
    }

    public void UseMapping(MappingFile mapping)
    {
        Save(Settings with { KeyboardMappingId = mapping.Id });
        foreach (var window in _machineWindows)
        {
            window.UseMapping(mapping);
        }
    }

    public MappingFile CurrentMapping =>
        Mappings.FirstOrDefault(m => m.Id == Settings.KeyboardMappingId) ?? BuiltInMappings.Logical;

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

    private void Save(ClientSettings settings)
    {
        Settings = settings;
        try
        {
            settings.Save(_directories.SettingsFilepath);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            Log($"settings not saved: {e.Message}");
        }
    }
}
