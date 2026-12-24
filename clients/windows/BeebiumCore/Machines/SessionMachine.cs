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
using Grpc.Core;
using Grpc.Net.Client;

namespace Beebium.Client.Machines;

/// <summary>
/// A window's machine as a whole: set running, saved, moved, named, and in
/// the end stopped or left to run (client specification 4.5, 5.3 to 5.5).
/// </summary>
public sealed class SessionMachine
{
    private const string AuthorityHeader = "x-beebium-instance-uuid";
    // A save copies the machine's discs.
    private static readonly TimeSpan SaveTimeout = TimeSpan.FromMinutes(2);
    private static readonly TimeSpan ShutdownTimeout = TimeSpan.FromSeconds(10);

    private readonly MachineSession _session;
    private readonly Action<string> _log;
    private LaunchedServer? _launched;
    private bool _hasRun;

    /// <param name="launched">The server, if this client started it.</param>
    public SessionMachine(MachineSession session, LaunchedServer? launched, Action<string> log)
    {
        (_session, _launched, _log) = (session, launched, log);
        session.Connected += OnConnected;
        session.UnsavedChangesReported += hasUnsaved =>
        {
            if (hasUnsaved != HasUnsavedChanges)
            {
                HasUnsavedChanges = hasUnsaved;
                Changed?.Invoke();
            }
        };
    }

    /// <summary>The machine was saved, moved or written to.</summary>
    public event Action? Changed;

    /// <summary>Whether this client started the server, and so may end it.</summary>
    public bool IsOurs => _launched is not null;
    /// <summary>Whether the machine has a directory of its own. One that has not is lost when it stops.</summary>
    public bool IsSaved { get; private set; }
    public string MachineDirpath { get; private set; } = "";
    /// <summary>Whether a machine not yet saved has written to its copies of its preset's media.</summary>
    public bool HasUnsavedChanges { get; private set; }

    /// <summary>The server writes the machine where this client says, so they must share a file system (client specification 3.2).</summary>
    public bool CanSave => _session.IsServerLocal;
    public bool CanMove => IsSaved && _session.IsServerLocal;

    /// <summary>Saves a saved machine where it is.</summary>
    /// <returns>What went wrong, or null; so for each of these.</returns>
    public Task<string?> Save() => SaveTo("", mayReplace: false);

    /// <summary>Saves the machine in a new directory; one saved already becomes a copy, which runs on.</summary>
    public async Task<string?> SaveTo(string machineDirpath, bool mayReplace)
    {
        var reply = await Ask(o => Service!.SaveMachineAsync(
            new SaveMachineRequest { DestinationDirpath = machineDirpath, ReplaceExisting = mayReplace }, o));
        if (reply.Value is not { } saved)
        {
            return Refusal(reply, machineDirpath, "save");
        }
        HasUnsavedChanges = false;
        Take(saved.MachineDirpath, isSaved: true, saved.Identity);
        return null;
    }

    public async Task<string?> MoveTo(string machineDirpath)
    {
        var reply = await Ask(o => Service!.MoveMachineAsync(new MoveMachineRequest { DestinationDirpath = machineDirpath }, o));
        if (reply.Value is not { } moved)
        {
            return Refusal(reply, machineDirpath, "move");
        }
        Take(moved.MachineDirpath, isSaved: true, moved.Identity);
        return null;
    }

    public async Task<string?> Rename(string name)
    {
        var reply = await Ask(o => Service!.SetMachineNameAsync(new SetMachineNameRequest { Name = name.Trim() }, o));
        if (reply.Value is not { } renamed)
        {
            return Refusal(reply, name.Trim(), "rename");
        }
        // The answer does not say where the directory is now.
        var info = await Ask(o => Service!.GetSystemInfoAsync(new GetSystemInfoRequest(), o));
        Take(info.Value?.MachineDirpath ?? MachineDirpath, IsSaved, renamed.Identity);
        return null;
    }

    /// <summary>How many are connected to the machine, this window included.</summary>
    public async Task<int> CountClients()
    {
        var info = await Ask(o => Service!.GetSystemInfoAsync(new GetSystemInfoRequest(), o));
        return info.Value?.Connections?.ClientCount ?? 1;
    }

    /// <summary>
    /// Stops the server. This window's streams end first, because the server
    /// waits for its clients to go. Done when its process has ended.
    /// </summary>
    public async Task ShutDown()
    {
        if (_launched is not { } server)
        {
            return;
        }
        _session.Disconnect();
        using (var channel = GrpcChannel.ForAddress($"http://{server.Endpoint}"))
        {
            try
            {
                var answer = await new SystemService.SystemServiceClient(channel).RequestShutdownAsync(
                    new ShutdownRequest { Mode = ShutdownMode.ShutdownGraceful }, Authority(server).WithDeadline(DateTime.UtcNow + ShutdownTimeout));
                _log($"shutdown of {server.Endpoint}: {answer.Message}");
            }
            catch (RpcException e)
            {
                _log($"shutdown of {server.Endpoint} not answered: {e.Status}");
            }
        }
        if (await Task.WhenAny(server.Process.Ended, Task.Delay(ShutdownTimeout)) != server.Process.Ended)
        {
            // Not killed: it may be writing. It ends with this client if not before.
            _log($"the server at {server.Endpoint} is still stopping");
        }
    }

    /// <summary>Lets the server run on without this client, which gives up its say over it.</summary>
    public async Task<string?> Release()
    {
        if (_launched is not { } server)
        {
            return null;
        }
        var reply = await Ask(o => Service!.ReleaseFromLauncherAsync(new ReleaseFromLauncherRequest(), o.WithHeaders(Authority(server).Headers!)));
        if (reply.Value is null)
        {
            return $"The machine could not be left running. {ServerWords.Sentence(reply.Failure)}".Trim();
        }
        _launched = null;
        return null;
    }

    private SystemService.SystemServiceClient? Service => _session.Link is { } link ? new(link.Channel) : null;

    private static CallOptions Authority(LaunchedServer server) => new(new Metadata { { AuthorityHeader, server.ProvenanceUuid } });

    private Task<Reply<T>> Ask<T>(Func<CallOptions, AsyncUnaryCall<T>> call) where T : class =>
        _session.Link is { } link ? link.Ask(call, _log, SaveTimeout) : Task.FromResult(new Reply<T>(null, "The machine is not connected."));

    private void OnConnected()
    {
        Take(_session.Info.MachineDirpath, _session.Info.MachineSaved, null);
        _ = StartRunning();
    }

    // A server started for this client waits to be told. A connection lost
    // before the answer may have taken the request with it, so the next asks again.
    private async Task StartRunning()
    {
        if (!IsOurs || _hasRun || _session.Link is not { } link)
        {
            return;
        }
        var reply = await link.Ask(o => new DebuggerControl.DebuggerControlClient(link.Channel).RunAsync(new RunRequest(), o), _log);
        _hasRun |= reply.Value is not null;
        if (reply.Value is { Success: false } refused)
        {
            _log($"the machine did not run: {refused.Error}");
        }
    }

    private void Take(string machineDirpath, bool isSaved, MachineIdentity? identity)
    {
        (MachineDirpath, IsSaved) = (machineDirpath, isSaved);
        if (identity is not null)
        {
            _session.TakeIdentity(identity);
        }
        Changed?.Invoke();
    }

    private static string Refusal<T>(Reply<T> reply, string destination, string verb) where T : class => reply.Code switch
    {
        StatusCode.AlreadyExists => $"There is already something named \"{MachineNames.NameOf(destination)}\" there.",
        StatusCode.NotFound => "The folder could not be found.",
        StatusCode.InvalidArgument when destination.Length > 0 => "A machine cannot be kept there.",
        _ => $"Beebium could not {verb} the machine. {ServerWords.Sentence(reply.Failure)}".Trim(),
    };
}
