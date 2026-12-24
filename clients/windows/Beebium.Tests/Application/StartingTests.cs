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

using System.Runtime.Versioning;
using Beebium.Client.Application;
using Beebium.Tests.Keyboard;
using Microsoft.Win32;

namespace Beebium.Tests.Application;

public sealed class SingleInstanceTests
{
    private static readonly TimeSpan Patience = TimeSpan.FromSeconds(20);
    private readonly string _name = $"beebium-test-{Guid.NewGuid():N}"[..24];

    [Fact]
    public async Task A_second_start_hands_its_request_to_the_first()
    {
        using var first = SingleInstance.Claim(_name);
        Assert.NotNull(first);
        Assert.Null(SingleInstance.Claim(_name));

        var requests = System.Threading.Channels.Channel.CreateUnbounded<string?>();
        first.Listen(r => requests.Writer.TryWrite(r), _ => { });
        foreach (var request in new[] { null, @"C:\My Machines\Caf" + (char)0xE9 + ".beebium-machine", "beebium://connect?host=127.0.0.1&port=1" })
        {
            Assert.True(await SingleInstance.Send(_name, request, Patience));
            Assert.Equal(request, await requests.Reader.ReadAsync().AsTask().WaitAsync(Patience));
        }
    }

    [Fact]
    public async Task A_request_waits_for_a_first_still_starting()
    {
        using var first = SingleInstance.Claim(_name);
        var sent = SingleInstance.Send(_name, "model-b", Patience);
        var heard = new TaskCompletionSource<string?>();
        first!.Listen(heard.SetResult, _ => { });
        Assert.Equal("model-b", await heard.Task.WaitAsync(Patience));
        Assert.True(await sent);
    }

    [Fact]
    public async Task A_request_nobody_hears_is_told_to_its_sender() =>
        Assert.False(await SingleInstance.Send(_name, "model-b", TimeSpan.FromMilliseconds(200)));

    [Fact]
    public void The_place_is_free_again_when_the_first_ends()
    {
        SingleInstance.Claim(_name)!.Dispose();
        using var next = SingleInstance.Claim(_name);
        Assert.NotNull(next);
    }

    [Fact]
    public void Clients_with_files_of_their_own_run_side_by_side()
    {
        Assert.Equal(SingleInstance.NameFor("/a"), SingleInstance.NameFor("/a"));
        Assert.NotEqual(SingleInstance.NameFor("/a"), SingleInstance.NameFor("/b"));
    }
}

public sealed class StartRequestTests
{
    [Fact]
    public void A_path_is_made_whole_since_another_process_may_open_it()
    {
        var dirpath = Directory.CreateTempSubdirectory("beebium-request-").FullName;
        try
        {
            File.WriteAllText(Path.Combine(dirpath, "Mine.beebium-machine"), "{}");
            Assert.Equal(Path.Combine(dirpath, "Mine.beebium-machine"), StartRequest.From(["Mine.beebium-machine"], dirpath).Request);
            Assert.Equal("model-b-disc", StartRequest.From(["model-b-disc"], dirpath).Request);
            Assert.Equal("beebium://connect?host=h", StartRequest.From(["beebium://connect?host=h"], dirpath).Request);
            Assert.Null(StartRequest.From([], dirpath).Request);
        }
        finally
        {
            Directory.Delete(dirpath, recursive: true);
        }
    }

    [Fact]
    public void Registration_is_asked_for_by_a_switch_alone()
    {
        Assert.Equal(StartAction.Register, StartRequest.From(["--register"], "/").Action);
        Assert.Equal(StartAction.Unregister, StartRequest.From(["--unregister"], "/").Action);
        Assert.Equal(StartAction.Open, StartRequest.From(["model-b", "--register"], "/").Action);
        Assert.Equal(StartAction.Open, StartRequest.From([], "/").Action);
    }
}

/// <summary>Against a key of the test's own, never the user's classes.</summary>
[SupportedOSPlatform("windows")]
public sealed class ShellRegistrationTests
{
    private const string Exe = @"C:\Program Files\Beebium\Beebium.exe";

    private static void WithClasses(Action<RegistryKey> test)
    {
        var name = $@"Software\Beebium-Tests-{Guid.NewGuid():N}";
        using var classes = Registry.CurrentUser.CreateSubKey(name);
        try
        {
            test(classes);
        }
        finally
        {
            Registry.CurrentUser.DeleteSubKeyTree(name);
        }
    }

    private static string? Value(RegistryKey classes, string key, string name = "")
    {
        using var opened = classes.OpenSubKey(key);
        return opened?.GetValue(name) as string;
    }

    [WindowsFact]
    public void Links_and_machine_documents_open_this_client() => WithClasses(classes =>
    {
        Assert.True(ShellRegistration.Register(classes, Exe));
        Assert.Equal($"\"{Exe}\" \"%1\"", Value(classes, @"beebium\shell\open\command"));
        Assert.Equal("", Value(classes, "beebium", "URL Protocol"));
        var type = Value(classes, ".beebium-machine");
        Assert.Equal($"\"{Exe}\" \"%1\"", Value(classes, $@"{type}\shell\open\command"));
        Assert.Equal($"\"{Exe}\",0", Value(classes, $@"{type}\DefaultIcon"));
    });

    [WindowsFact]
    public void Nothing_is_written_when_it_is_so_already_and_a_moved_client_is_followed() => WithClasses(classes =>
    {
        ShellRegistration.Register(classes, @"C:\Old\Beebium.exe");
        Assert.True(ShellRegistration.Register(classes, Exe));
        Assert.Equal($"\"{Exe}\" \"%1\"", Value(classes, @"beebium\shell\open\command"));
        Assert.False(ShellRegistration.Register(classes, Exe));
    });

    [WindowsFact]
    public void Removal_leaves_nothing_and_touches_no_other() => WithClasses(classes =>
    {
        classes.CreateSubKey(".ssd").Dispose();
        ShellRegistration.Register(classes, Exe);
        ShellRegistration.Unregister(classes);
        Assert.Equal([".ssd"], classes.GetSubKeyNames());
        ShellRegistration.Unregister(classes);
    });
}
