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
using Beebium.Client.Connection;
using Beebium.Client.Discovery;
using Beebium.Client.Servers;

namespace Beebium.Tests.Servers;

/// <summary>A server of another version is named, not refused: client specification 4.2a.</summary>
public class ServerVersionTests
{
    private static readonly ServerLocation Servers = new("bin", ServerSource.Settings);

    [Theory]
    [InlineData("0.28.1", "This server is Beebium 0.28.1; this app is 0.29.0.")]
    [InlineData("0.30.0", "This server is Beebium 0.30.0; this app is 0.29.0.")]
    [InlineData("0.29.0", "")]
    [InlineData("", "This server is an older version of Beebium; this app is 0.29.0.")]
    public void A_server_of_another_version_is_named(string server, string notice) =>
        Assert.Equal(notice, ServerVersion.Notice(server, "0.29.0"));

    [Fact]
    public void The_app_knows_its_own_version_and_build()
    {
        Assert.Matches(@"^\d+\.\d+\.\d+$", AppVersion.Number);
        Assert.Matches(@"^([0-9a-f]{8,}(-dirty)?|unknown), \d{4}-\d\d-\d\d$", AppVersion.BuildId);
    }

    [Theory]
    [InlineData(0, "beebium-server 0.28.1\r\n", "0.28.1")]
    [InlineData(0, "beebium-server 0.29.0 (d0f1d9bf, 2026-12-05)\n", "0.29.0")]
    // One from before the option was.
    [InlineData(2, "", "")]
    // Nothing is known of one that could not be run.
    [InlineData(null, "", null)]
    public async Task A_local_server_is_asked_by_its_command(int? exitCode, string output, string? version)
    {
        (string Filepath, IReadOnlyList<string> Arguments)? asked = null;
        var answer = await ServerVersion.Of(Servers, (filepath, arguments) =>
        {
            asked = (filepath, arguments);
            return Task.FromResult(new CommandResult(exitCode, output, ""));
        });
        Assert.Equal(version, answer);
        Assert.Equal(Path.Combine("bin", "beebium-server.exe"), asked!.Value.Filepath);
        Assert.Equal(["--version"], asked.Value.Arguments);
    }

    [Theory]
    [InlineData("0.28.1", true)]
    [InlineData(null, false)]
    public void A_machine_found_is_named_by_what_it_advertises_if_it_does(string? version, bool isNamed)
    {
        var txt = version is null ? new Dictionary<string, string>() : new() { ["version"] = version };
        var machine = new DiscoveredMachine("key", "Model B #1", new Endpoint("box.local"), IsOnThisHost: false, txt);
        Assert.Equal(isNamed ? ServerVersion.Notice(version!, AppVersion.Number) : "", machine.VersionNotice);
        Assert.Equal("", (machine with { Txt = new Dictionary<string, string> { ["version"] = AppVersion.Number } }).VersionNotice);
    }
}
