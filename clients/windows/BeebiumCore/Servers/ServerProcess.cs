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

using System.Diagnostics;
using System.Text;

namespace Beebium.Client.Servers;

/// <summary>A server this client started.</summary>
public interface IServerProcess
{
    /// <summary>The exit code, once the server has ended and all it wrote has been given.</summary>
    Task<int> Ended { get; }
    void Kill();
}

/// <summary>Starts a server.</summary>
/// <param name="onLine">Takes each line the server writes, on any thread.</param>
public delegate IServerProcess StartServer(string filepath, IReadOnlyList<string> arguments, Action<string> onLine);

/// <summary>
/// A server's process. Its input is a pipe this client holds, so the server
/// ends when the client does, however that is, unless it is released first
/// (docs/lifecycle-management.md rule 9).
/// </summary>
public sealed class ServerProcess : IServerProcess
{
    private readonly Process _process;

    private ServerProcess(Process process)
    {
        _process = process;
        Ended = WaitForEnd();
    }

    public Task<int> Ended { get; }

    public static IServerProcess Start(string filepath, IReadOnlyList<string> arguments, Action<string> onLine)
    {
        var process = new Process { StartInfo = StartInfo(filepath, arguments) };
        process.StartInfo.RedirectStandardInput = true;
        void Take(object sender, DataReceivedEventArgs e)
        {
            if (e.Data is { } line)
            {
                onLine(line);
            }
        }
        process.OutputDataReceived += Take;
        process.ErrorDataReceived += Take;
        process.Start();
        // Read for as long as it runs: a full pipe would stop the server.
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
        return new ServerProcess(process);
    }

    public void Kill() => Kill(_process);

    internal static void Kill(Process process)
    {
        try
        {
            process.Kill(entireProcessTree: true);
        }
        catch (InvalidOperationException)
        {
            // It has ended already.
        }
    }

    private async Task<int> WaitForEnd()
    {
        await _process.WaitForExitAsync().ConfigureAwait(false);
        return _process.ExitCode;
    }

    internal static ProcessStartInfo StartInfo(string filepath, IReadOnlyList<string> arguments) => new(filepath, arguments)
    {
        CreateNoWindow = true,
        UseShellExecute = false,
        RedirectStandardOutput = true,
        RedirectStandardError = true,
        StandardOutputEncoding = Encoding.UTF8,
        StandardErrorEncoding = Encoding.UTF8,
    };
}
