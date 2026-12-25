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

namespace Beebium.Client.Servers;

/// <summary>How the servers were found.</summary>
public enum ServerSource
{
    Settings,
    /// <summary>Installed with the client, in its own folder.</summary>
    Bundled,
    Path,
}

/// <summary>The servers installed on this computer.</summary>
/// <param name="BinDirpath">The installation's bin, which holds beebium-server.exe and a launcher for each model.</param>
public sealed record ServerLocation(string BinDirpath, ServerSource Source)
{
    private const string Server = "beebium-server";

    /// <summary>
    /// The installation chosen in the settings, else the one installed with
    /// the client, in the folder "server" beside it, else the first on the path.
    /// A choice that holds no servers finds none: it is never passed over in
    /// silence.
    /// </summary>
    public static ServerLocation? Find(string? chosenDirpath, IEnumerable<string> pathDirpaths, string? clientDirpath = null)
    {
        if (!string.IsNullOrEmpty(chosenDirpath))
        {
            return (BinOf(chosenDirpath) ?? BinOf(Path.Combine(chosenDirpath, "bin"))) is { } chosen ? new(chosen, ServerSource.Settings) : null;
        }
        if (clientDirpath is not null && BinOf(Path.Combine(clientDirpath, "server", "bin")) is { } bundled)
        {
            return new(bundled, ServerSource.Bundled);
        }
        return pathDirpaths.Where(d => d.Length > 0).Select(BinOf).FirstOrDefault(d => d is not null) is { } bin ? new(bin, ServerSource.Path) : null;
    }

    public static ServerLocation? FindOnThisComputer(string? chosenDirpath) =>
        Find(chosenDirpath, (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator, StringSplitOptions.TrimEntries), AppContext.BaseDirectory);

    /// <summary>The executable that is every model's.</summary>
    public string ServerFilepath => Path.Combine(BinDirpath, Server + ".exe");

    /// <summary>The executable for a model by its id, or null when it is not installed.</summary>
    public string? ExecutableFor(string model)
    {
        var filepath = Path.Combine(BinDirpath, $"beebium-{model}.exe");
        return Path.GetFileName(model) == model && File.Exists(filepath) ? filepath : null;
    }

    /// <summary>
    /// The directory of the servers a directory leads to. Scoop puts a shim on
    /// the path, with a file beside it naming the executable it runs.
    /// </summary>
    private static string? BinOf(string dirpath)
    {
        if (!File.Exists(Path.Combine(dirpath, Server + ".exe")))
        {
            return null;
        }
        var shimFilepath = Path.Combine(dirpath, Server + ".shim");
        if (!File.Exists(shimFilepath))
        {
            return dirpath;
        }
        var target = File.ReadLines(shimFilepath).Select(line => line.Split('=', 2, StringSplitOptions.TrimEntries))
            .FirstOrDefault(pair => pair is ["path", _])?[1].Trim('"');
        return File.Exists(target) ? Path.GetDirectoryName(target) : null;
    }
}
