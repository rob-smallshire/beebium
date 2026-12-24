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

using Beebium.Client.Connection;
using Beebium.Client.Servers;

namespace Beebium.Tests.Servers;

public class ServerLauncherTests
{
    private sealed class FakeProcess : IServerProcess
    {
        public Action<string> Say { get; set; } = _ => { };
        public TaskCompletionSource<int> Ending { get; } = new();
        public Task<int> Ended => Ending.Task;
        public bool IsKilled { get; private set; }
        public void Kill() => IsKilled = true;
    }

    private readonly FakeProcess _process = new();
    private IReadOnlyList<string> _arguments = [];

    private Task<LaunchOutcome> Launch(TimeSpan? timeout = null) =>
        new ServerLauncher((_, arguments, onLine) =>
        {
            _process.Say = onLine;
            _arguments = arguments;
            return _process;
        }, _ => { }, timeout ?? TimeSpan.FromSeconds(30)).Launch("server.exe", LaunchArguments.ForPreset("p.json", 2));

    [Fact]
    public async Task A_launch_is_done_when_the_server_says_its_port()
    {
        var launching = Launch();
        _process.Say("Loading");
        Assert.False(launching.IsCompleted);
        _process.Say("Listening on port 50123");
        var server = (await launching).Server!;
        Assert.Equal(new Endpoint("127.0.0.1", 50123), server.Endpoint);
        Assert.Contains(server.ProvenanceUuid, _arguments);
    }

    [Fact]
    public async Task A_server_that_ends_first_is_reported_in_its_own_words()
    {
        var launching = Launch();
        _process.Say("Error: the ROM cannot be found");
        _process.Ending.SetResult(66);
        var outcome = await launching;
        Assert.Null(outcome.Server);
        Assert.Equal("The ROM cannot be found.", outcome.Failure);
        Assert.Equal(66, outcome.ExitCode);
    }

    [Fact]
    public async Task A_server_that_never_answers_is_stopped()
    {
        var outcome = await Launch(TimeSpan.FromMilliseconds(20));
        Assert.True(_process.IsKilled);
        Assert.Equal("The server did not start in time.", outcome.Failure);
    }

    [Fact]
    public async Task An_executable_that_will_not_run_is_a_failure_not_a_crash()
    {
        var launcher = new ServerLauncher((_, _, _) => throw new System.ComponentModel.Win32Exception("Access is denied."), _ => { }, TimeSpan.FromSeconds(1));
        Assert.Equal("Access is denied.", (await launcher.Launch("server.exe", LaunchArguments.ForMachine("d"))).Failure);
    }

    [Fact]
    public void A_launch_waits_for_the_client_and_ends_with_it()
    {
        var preset = LaunchArguments.ForPreset("p.json", 3);
        Assert.Equal(["start", "--preset", "p.json", "--machine-ordinal", "3"], preset.Take(5));
        foreach (var arguments in new[] { preset, LaunchArguments.ForMachine("d") })
        {
            Assert.Contains("--wait=api", arguments);
            Assert.Contains("--exit-with-parent", arguments);
            Assert.Contains("--advertise", arguments);
            Assert.Equal("0", arguments[arguments.ToList().IndexOf("--port") + 1]);
        }
        Assert.DoesNotContain("--machine-ordinal", LaunchArguments.ForMachine("d"));
    }

    [Fact]
    public void Ordinals_are_counted_by_preset_and_never_used_again()
    {
        var ordinals = new LaunchOrdinals();
        Assert.Equal([1, 2, 1, 3], new[] { "a", "a", "b", "a" }.Select(ordinals.Next));
    }

    [Theory]
    [InlineData(false, 1, CloseAction.Disconnect, CloseAction.Disconnect)]
    [InlineData(false, 3, CloseAction.Disconnect, CloseAction.Disconnect)]
    [InlineData(true, 1, CloseAction.ShutDown, CloseAction.ShutDown)]
    [InlineData(true, 2, CloseAction.Ask, CloseAction.Disconnect)]
    public void Closing_ends_only_a_server_of_our_own_that_nobody_shares(bool isOurs, int clients, CloseAction onClose, CloseAction onQuit)
    {
        Assert.Equal(onClose, CloseDecision.OnClose(isOurs, clients));
        Assert.Equal(onQuit, CloseDecision.OnQuit(isOurs, clients));
    }

    [Theory]
    [InlineData(true, 1)]
    [InlineData(true, 2)]
    [InlineData(false, 1)]
    public void An_unlinked_machine_runs_on_and_nothing_is_asked(bool isOurs, int clients)
    {
        Assert.Equal(CloseAction.Disconnect, CloseDecision.OnClose(isOurs, clients, isUnlinked: true));
        Assert.Equal(CloseAction.Disconnect, CloseDecision.OnQuit(isOurs, clients, isUnlinked: true));
    }
}
