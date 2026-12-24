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

using System.ComponentModel;
using System.Diagnostics;

namespace Beebium.Client.Servers;

/// <summary>What came of one of the server's commands.</summary>
/// <param name="ExitCode">Null when the executable could not be run, or did not end in time.</param>
public sealed record CommandResult(int? ExitCode, string Output, string Error)
{
    public bool IsOk => ExitCode == 0;

    /// <summary>What went wrong, as a sentence.</summary>
    public string Failure => ServerWords.Sentence(Error) is { Length: > 0 } sentence ? sentence
        : ExitCode is { } code ? $"The server's command ended with code {code}." : "The server could not be run.";
}

/// <summary>Runs one of the server's commands to its end.</summary>
public delegate Task<CommandResult> RunCommand(string filepath, IReadOnlyList<string> arguments);

public static class ServerCommand
{
    private static readonly TimeSpan Timeout = TimeSpan.FromSeconds(30);

    public static async Task<CommandResult> Run(string filepath, IReadOnlyList<string> arguments)
    {
        try
        {
            using var process = Process.Start(ServerProcess.StartInfo(filepath, arguments))!;
            var output = process.StandardOutput.ReadToEndAsync();
            var error = process.StandardError.ReadToEndAsync();
            using var late = new CancellationTokenSource(Timeout);
            try
            {
                await process.WaitForExitAsync(late.Token).ConfigureAwait(false);
            }
            catch (OperationCanceledException)
            {
                ServerProcess.Kill(process);
                return new(null, "", "The server did not answer in time.");
            }
            return new(process.ExitCode, await output.ConfigureAwait(false), await error.ConfigureAwait(false));
        }
        catch (Win32Exception e)
        {
            return new(null, "", e.Message);
        }
    }
}

internal static class ServerWords
{
    private const string Prefix = "Error: ";

    /// <summary>What a command said was wrong, as a sentence to show a user: without its prefix, begun and ended as one.</summary>
    public static string Sentence(string words)
    {
        var text = words.Trim();
        if (text.StartsWith(Prefix, StringComparison.Ordinal))
        {
            text = text[Prefix.Length..];
        }
        if (text.Length == 0)
        {
            return "";
        }
        // A file name keeps its spelling.
        var isWord = text.Split(' ')[0].All(char.IsAsciiLetterLower);
        return (isWord ? char.ToUpperInvariant(text[0]) + text[1..] : text) + (text[^1] is '.' or '!' or '?' ? "" : ".");
    }
}
