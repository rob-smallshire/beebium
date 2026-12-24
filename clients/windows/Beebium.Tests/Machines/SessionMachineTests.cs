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
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Beebium.Tests.Support;
using Grpc.Core;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Machines;

/// <summary>What a window does with its machine as a whole, against a server over real gRPC.</summary>
public sealed class SessionMachineTests
{
    private const string Uuid = "started-here";

    private sealed class EndedProcess : IServerProcess
    {
        public Task<int> Ended => Task.FromResult(0);
        public void Kill() => throw new InvalidOperationException("never killed");
    }

    private static async Task<(FakeBeebiumServer, MachineSession, SessionMachine)> Connect(bool isOurs = false, bool isSaved = false, bool isLocal = true)
    {
        var server = FakeBeebiumServer.Start();
        server.Info.MachineSaved = isSaved;
        server.Info.MachineDirpath = Path.Combine("machines", "one");
        server.Info.HostFingerprint = isLocal ? FakeBeebiumServer.HostFingerprint : "another";
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var machine = new SessionMachine(session, isOurs ? new LaunchedServer(server.Endpoint, Uuid, new EndedProcess()) : null, _ => { });
        await session.Connect(server.Endpoint);
        return (server, session, machine);
    }

    [Theory]
    [InlineData(true, 1)]
    [InlineData(false, 0)]
    public void Only_a_machine_started_here_is_set_running_and_once(bool isOurs, int runs) => Run(async () =>
    {
        var (server, session, machine) = await Connect(isOurs);
        await using var stopped = server;
        await Until(() => server.Machine.Count == runs, "the run");
        await machine.CountClients();  // the run has been answered by then
        await session.Reconnect();
        await machine.CountClients();
        await Task.Delay(50);
        Assert.Equal(runs, server.Machine.Count);
        Assert.All(server.Machine, call => Assert.Equal("run", call));
        session.Disconnect();
    });

    [Fact]
    public void A_run_lost_with_the_connection_is_asked_for_again() => Run(async () =>
    {
        var server = FakeBeebiumServer.Start();
        await using var stopped = server;
        server.IsRunLost = true;
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        _ = new SessionMachine(session, new LaunchedServer(server.Endpoint, Uuid, new EndedProcess()), _ => { });
        await session.Connect(server.Endpoint);
        await Until(() => Volatile.Read(ref server.RunsLost) == 1, "the run to be asked for");
        server.IsRunLost = false;
        await session.Reconnect();
        await Until(() => server.Machine.Contains("run"), "the run");
        session.Disconnect();
    });

    [Theory]
    [InlineData(false, true, true, false)]
    [InlineData(true, true, true, true)]
    [InlineData(true, false, false, false)]  // on another host
    public void A_machine_moves_only_once_saved_and_is_saved_only_from_its_own_host(bool isSaved, bool isLocal, bool canSave, bool canMove) => Run(async () =>
    {
        var (server, session, machine) = await Connect(isSaved: isSaved, isLocal: isLocal);
        await using var stopped = server;
        Assert.Equal((canSave, canMove), (machine.CanSave, machine.CanMove));
        session.Disconnect();
        Assert.False(machine.CanSave);
    });

    [Fact]
    public void Writing_to_a_presets_media_is_an_unsaved_change_until_a_save() => Run(async () =>
    {
        var (server, session, machine) = await Connect();
        await using var stopped = server;
        var changes = 0;
        machine.Changed += () => changes++;
        server.Push(new ServerStatusEvent { Status = ServerStatusType.ServerStatusHeartbeat, TemplateMediaWritten = true });
        server.Push(new ServerStatusEvent { Status = ServerStatusType.ServerStatusHeartbeat, TemplateMediaWritten = true });
        await Until(() => machine.HasUnsavedChanges, "the change");
        Assert.Equal(1, changes);

        Assert.Null(await machine.SaveTo(Path.Combine("documents", "Elite.beebium-machine"), mayReplace: true));
        Assert.True(machine.IsSaved);
        Assert.False(machine.HasUnsavedChanges);
        Assert.Equal(Path.Combine("documents", "Elite.beebium-machine"), machine.MachineDirpath);
        Assert.Contains($"save {Path.Combine("documents", "Elite.beebium-machine")} replace", server.Machine);
        session.Disconnect();
    });

    [Theory]
    [InlineData(StatusCode.AlreadyExists, "There is already something named \"Elite\" there.")]
    [InlineData(StatusCode.NotFound, "The folder could not be found.")]
    [InlineData(StatusCode.InvalidArgument, "A machine cannot be kept there.")]
    [InlineData(StatusCode.FailedPrecondition, "Beebium could not save the machine. It is running.")]
    public void A_refused_save_is_a_sentence_and_the_machine_stays_as_it_was(StatusCode code, string sentence) => Run(async () =>
    {
        var (server, session, machine) = await Connect();
        await using var stopped = server;
        server.MachineRefusal = new Status(code, "it is running");
        Assert.Equal(sentence, await machine.SaveTo(Path.Combine("documents", "Elite.beebium-machine"), mayReplace: false));
        Assert.False(machine.IsSaved);
        session.Disconnect();
    });

    [Fact]
    public void Renaming_learns_the_new_directory() => Run(async () =>
    {
        var (server, session, machine) = await Connect(isSaved: true);
        await using var stopped = server;
        Assert.Null(await machine.Rename("Elite"));
        Assert.Equal("Elite", session.Identity.Name);
        Assert.Equal("Elite.beebium-machine", Path.GetFileName(machine.MachineDirpath));
        session.Disconnect();
    });

    [Fact]
    public void Shutting_down_ends_the_streams_first_and_proves_who_started_the_server() => Run(async () =>
    {
        var (server, session, machine) = await Connect(isOurs: true);
        await using var stopped = server;
        await Until(() => server.StatusSubscribers == 1, "the status stream");
        await machine.ShutDown();
        Assert.False(session.IsConnected);
        Assert.Contains($"shut down by {Uuid}, streams 0", server.Machine);
    });

    [Fact]
    public void Leaving_a_machine_running_releases_it_and_gives_up_its_ownership() => Run(async () =>
    {
        var (server, session, machine) = await Connect(isOurs: true);
        await using var stopped = server;
        Assert.True(machine.IsOurs);
        Assert.Null(await machine.Release());
        Assert.False(machine.IsOurs);
        Assert.Contains($"released by {Uuid}", server.Machine);
        session.Disconnect();
    });

    [Theory]
    [InlineData("Elite", true)]
    [InlineData("  Elite  ", true)]
    [InlineData("", false)]
    [InlineData(" . ", false)]
    [InlineData("a/b", false)]
    [InlineData("a:b", false)]
    [InlineData("CON", false)]
    public void A_name_must_be_one_Windows_can_give_a_folder(string name, bool isGood) =>
        Assert.Equal(isGood, MachineNames.Problem(name) is null);

    [Theory]
    [InlineData("Elite", "Elite")]
    [InlineData("Model B with ROM/RAM Board (Disc) #1", "Model B with ROM-RAM Board (Disc) #1")]
    [InlineData("a:b?", "a-b-")]
    [InlineData("CON", "Machine CON")]
    [InlineData("con.txt", "Machine con.txt")]
    [InlineData("", "Machine")]
    public void A_name_suggested_for_a_folder_is_one_Windows_can_give(string name, string suggested)
    {
        Assert.Equal(suggested, MachineNames.ForFolder(name));
        Assert.Null(MachineNames.Problem(suggested));
    }

    [Fact]
    public void A_machines_directory_has_its_name_and_the_suffix_once()
    {
        Assert.Equal(Path.Combine("d", "Elite.beebium-machine"), MachineNames.DirpathFor("d", " Elite "));
        Assert.Equal(Path.Combine("d", "Elite.beebium-machine"), MachineNames.DirpathFor("d", "Elite.beebium-machine"));
        Assert.Equal("Elite", MachineNames.NameOf(Path.Combine("d", "Elite.beebium-machine")));
    }
}
