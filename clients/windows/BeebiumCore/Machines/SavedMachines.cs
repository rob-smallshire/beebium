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

using Beebium.Client.Application;
using Beebium.Client.Servers;

namespace Beebium.Client.Machines;

/// <summary>The saved machines this client has opened or saved, the latest first (client specification 5.3, 13.4). On the UI thread.</summary>
public sealed class SavedMachines(ServerLocation? servers, RunCommand run, SettingsStore settings)
{
    private const string DescribingModel = "model-b";

    public IReadOnlyList<SavedMachine> Machines { get; private set; } = [];
    public bool HasAny => settings.Current.RecentMachines.Count > 0;

    /// <summary>
    /// Asks the server about each. One it cannot describe is left out but
    /// stays in the list: its drive may only be away.
    /// </summary>
    public async Task Load()
    {
        var described = await Task.WhenAll(settings.Current.RecentMachines.Select(async d => (await Describe(d)).Machine));
        Machines = described.OfType<SavedMachine>().ToList();
    }

    /// <summary>The machine in a directory, or named by its document file; or why there is none.</summary>
    public async Task<(SavedMachine? Machine, string Failure)> Describe(string path)
    {
        if (servers?.ExecutableFor(DescribingModel) is not { } executable)
        {
            return (null, "The Beebium server is not installed on this computer, or could not be found.");
        }
        var result = await run(executable, ["--format", "jsonl", "describe-machine", path]);
        return result.IsOk && SavedMachine.Parse(result.Output) is { } machine ? (machine, "") : (null, result.Failure);
    }

    public void Forget(string machineDirpath)
    {
        bool IsIt(string dirpath) => dirpath.Equals(machineDirpath, StringComparison.OrdinalIgnoreCase);
        settings.Update(s => s with { RecentMachines = s.RecentMachines.Where(d => !IsIt(d)).ToList() });
        Machines = Machines.Where(m => !IsIt(m.MachineDirpath)).ToList();
    }

    /// <summary>The folder a machine is in when another has its name, else nothing.</summary>
    public static string TellingFolder(SavedMachine machine, IEnumerable<SavedMachine> all) =>
        all.Count(m => m.Name.Equals(machine.Name, StringComparison.OrdinalIgnoreCase)) > 1 ? Path.GetDirectoryName(machine.MachineDirpath) ?? "" : "";
}
