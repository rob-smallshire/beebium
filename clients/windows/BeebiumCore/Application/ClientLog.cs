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

namespace Beebium.Client.Application;

/// <summary>
/// The client's log: a file for each run, the oldest pruned, since a
/// windowed application has nowhere else to say anything.
/// </summary>
public sealed class ClientLog : IDisposable
{
    private const string Pattern = "beebium-*.log";
    private readonly Lock _gate = new();
    private readonly StreamWriter _writer;

    /// <param name="dirpath">Created if need be.</param>
    /// <param name="keep">How many runs' files stay, this one's included.</param>
    public ClientLog(string dirpath, TimeProvider time, int keep = 10)
    {
        Directory.CreateDirectory(dirpath);
        var started = time.GetLocalNow().ToString("yyyyMMdd-HHmmss-fff", CultureInfo.InvariantCulture);
        Filepath = Path.Combine(dirpath, $"beebium-{started}-{Environment.ProcessId}.log");
        _writer = new StreamWriter(new FileStream(Filepath, FileMode.Append, FileAccess.Write, FileShare.ReadWrite)) { AutoFlush = true };
        foreach (var old in Directory.GetFiles(dirpath, Pattern).OrderDescending(StringComparer.Ordinal).Skip(keep))
        {
            try
            {
                File.Delete(old);
            }
            catch (IOException)
            {
                // Another running client's: it goes next time.
            }
        }
    }

    public string Filepath { get; }

    public void Write(string line)
    {
        lock (_gate)
        {
            _writer.WriteLine($"{DateTime.Now:HH:mm:ss.fff} {line}");
        }
    }

    public void Dispose()
    {
        lock (_gate)
        {
            _writer.Dispose();
        }
    }
}
