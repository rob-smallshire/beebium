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

using System.Globalization;
using System.Text.RegularExpressions;
using Beebium.Client.Connection;

namespace Beebium.Client.Servers;

/// <summary>How a server is started for this client: paused until told to run, ending with the client.</summary>
public static class LaunchArguments
{
    private static readonly string[] Common = ["--port", "0", "--advertise", "--wait=api", "--exit-with-parent"];

    /// <param name="ordinal">Which machine of this preset it is, for its name.</param>
    public static IReadOnlyList<string> ForPreset(string presetFilepath, int ordinal) =>
        ["start", "--preset", presetFilepath, "--machine-ordinal", ordinal.ToString(CultureInfo.InvariantCulture), .. Common];

    public static IReadOnlyList<string> ForMachine(string machineDirpath) => ["start", "--machine", machineDirpath, .. Common];

    internal static IReadOnlyList<string> WithProvenance(IReadOnlyList<string> arguments, string uuid) =>
        [.. arguments, "--provenance-type", "windows-gui", "--provenance-uuid", uuid];
}

/// <summary>Numbers the machines made from each preset. A number is never used again (client specification 5.7).</summary>
public sealed class LaunchOrdinals
{
    private readonly Dictionary<string, int> _last = [];

    public int Next(string presetId) => _last[presetId] = _last.GetValueOrDefault(presetId) + 1;
}

/// <summary>A server this client started, and may therefore stop or release.</summary>
/// <param name="ProvenanceUuid">Proves to the server that this client started it.</param>
public sealed record LaunchedServer(Endpoint Endpoint, string ProvenanceUuid, IServerProcess Process);

/// <summary>The server, or why there is none.</summary>
/// <param name="ExitCode">The server's, when it ended.</param>
public sealed record LaunchOutcome(LaunchedServer? Server, string Failure, int? ExitCode = null);

/// <summary>Starts servers on this computer and waits for each to say where it listens.</summary>
public sealed partial class ServerLauncher(StartServer start, Action<string> log, TimeSpan timeout)
{
    private const int LinesKept = 20;

    public async Task<LaunchOutcome> Launch(string filepath, IReadOnlyList<string> arguments)
    {
        var uuid = Guid.NewGuid().ToString();
        var listening = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var said = new Queue<string>();
        void OnLine(string line)
        {
            log($"server {uuid[..8]}: {line}");
            if (Listening().Match(line) is { Success: true } match && int.TryParse(match.Groups[1].Value, CultureInfo.InvariantCulture, out var port))
            {
                listening.TrySetResult(port);
            }
            else if (!listening.Task.IsCompleted)
            {
                lock (said)
                {
                    said.Enqueue(line);
                    if (said.Count > LinesKept)
                    {
                        said.Dequeue();
                    }
                }
            }
        }

        IServerProcess process;
        try
        {
            process = start(filepath, LaunchArguments.WithProvenance(arguments, uuid), OnLine);
        }
        catch (System.ComponentModel.Win32Exception e)
        {
            return new(null, ServerWords.Sentence(e.Message));
        }
        var first = await Task.WhenAny(listening.Task, process.Ended, Task.Delay(timeout));
        if (listening.Task.IsCompleted)
        {
            return new(new(new Endpoint("127.0.0.1", await listening.Task), uuid, process), "");
        }
        if (first != process.Ended)
        {
            process.Kill();
            return new(null, "The server did not start in time.");
        }
        var exitCode = await process.Ended;
        string words;
        lock (said)
        {
            // Its errors, or whatever it said if it did not call any of it one.
            var errors = said.Where(l => l.StartsWith("Error: ", StringComparison.Ordinal)).ToList();
            words = string.Join('\n', (errors.Count > 0 ? errors : [.. said]).Select(ServerWords.Sentence));
        }
        return new(null, words.Length > 0 ? words : $"The server ended with code {exitCode}.", exitCode);
    }

    [GeneratedRegex(@"Listening on port (\d+)")]
    private static partial Regex Listening();
}
