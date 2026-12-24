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

using System.Collections.Concurrent;
using System.Globalization;
using System.Threading.Channels;
using Grpc.Core;

namespace Beebium.Tests.Support;

/// <summary>The machine as a whole: running, saving, naming and shutting down.</summary>
internal sealed partial class FakeBeebiumServer
{
    private int _liveStreams;

    /// <summary>The calls on the machine received, in order.</summary>
    public ConcurrentQueue<string> Machine { get; } = new();
    /// <summary>What a save, move or rename is refused with, if it is.</summary>
    public Status? MachineRefusal { get; set; }

    public Channel<PacingStats> Pacing { get; } = Channel.CreateUnbounded<PacingStats>();
    /// <summary>What Econet's status says.</summary>
    public GetEconetStatusResponse Econet { get; set; } = new();
    public Channel<GetEconetStatusResponse> EconetStatuses { get; } = Channel.CreateUnbounded<GetEconetStatusResponse>();

    private sealed partial class FakeSystem
    {
        public override Task WatchPacingStats(WatchPacingStatsRequest request, IServerStreamWriter<PacingStats> responseStream, ServerCallContext context) =>
            Relay(server.Pacing.Reader, responseStream, context);

        public override Task<SetSpeedMultiplierResponse> SetSpeedMultiplier(SetSpeedMultiplierRequest request, ServerCallContext context)
        {
            server.Machine.Enqueue(string.Create(CultureInfo.InvariantCulture, $"speed {request.SpeedMultiplier}"));
            return Task.FromResult(new SetSpeedMultiplierResponse { SpeedMultiplier = request.SpeedMultiplier });
        }

        private static string Authority(ServerCallContext context) => context.RequestHeaders.GetValue("x-beebium-instance-uuid") ?? "nobody";

        private MachineIdentity Keep(string machineDirpath, string call)
        {
            server.Machine.Enqueue(call);
            if (server.MachineRefusal is { } refusal)
            {
                throw new RpcException(refusal);
            }
            server.Info.MachineDirpath = machineDirpath;
            server.Info.Identity.Name = Path.GetFileNameWithoutExtension(machineDirpath);
            return server.Info.Identity;
        }

        public override Task<SaveMachineResponse> SaveMachine(SaveMachineRequest request, ServerCallContext context)
        {
            var identity = Keep(request.DestinationDirpath, $"save {request.DestinationDirpath}{(request.ReplaceExisting ? " replace" : "")}");
            return Task.FromResult(new SaveMachineResponse { MachineDirpath = request.DestinationDirpath, Identity = identity });
        }

        public override Task<SetMachineNameResponse> SetMachineName(SetMachineNameRequest request, ServerCallContext context) =>
            Task.FromResult(new SetMachineNameResponse { Identity = Keep(Path.Combine("machines", request.Name + ".beebium-machine"), $"name {request.Name}") });

        public override async Task<ShutdownResponse> RequestShutdown(ShutdownRequest request, ServerCallContext context)
        {
            // As the server does: its clients' streams are given time to end.
            for (var i = 0; i < 100 && server._liveStreams > 0; i++)
            {
                await Task.Delay(10);
            }
            server.Machine.Enqueue($"shut down by {Authority(context)}, streams {server._liveStreams}");
            return new ShutdownResponse { Accepted = true };
        }

        public override Task<ReleaseFromLauncherResponse> ReleaseFromLauncher(ReleaseFromLauncherRequest request, ServerCallContext context)
        {
            server.Machine.Enqueue($"released by {Authority(context)}");
            return Task.FromResult(new ReleaseFromLauncherResponse { WatchReleased = true });
        }
    }

    /// <summary>Whether a run is held until its connection ends, as one is that a drop overtakes.</summary>
    public volatile bool IsRunLost;
    public int RunsLost;

    private sealed class FakeDebugger(FakeBeebiumServer server) : DebuggerControl.DebuggerControlBase
    {
        public override async Task<RunResponse> Run(RunRequest request, ServerCallContext context)
        {
            if (server.IsRunLost)
            {
                Interlocked.Increment(ref server.RunsLost);
                await Task.Delay(Timeout.Infinite, context.CancellationToken);
            }
            server.Machine.Enqueue("run");
            return new RunResponse { Success = true };
        }
    }

    private sealed class FakeEconet(FakeBeebiumServer server) : EconetService.EconetServiceBase
    {
        public override Task<GetEconetStatusResponse> GetEconetStatus(GetEconetStatusRequest request, ServerCallContext context) => Task.FromResult(server.Econet);

        public override async Task WatchEconetStatus(WatchEconetStatusRequest request, IServerStreamWriter<GetEconetStatusResponse> responseStream, ServerCallContext context)
        {
            await responseStream.WriteAsync(server.Econet);
            await Relay(server.EconetStatuses.Reader, responseStream, context);
        }

        public override Task<SetStationIdResponse> SetStationId(SetStationIdRequest request, ServerCallContext context) =>
            server.Answer(request, request.StationId == 13 ? new SetStationIdResponse { Error = "Thirteen is unlucky." } : new SetStationIdResponse { Success = true });
    }
}
