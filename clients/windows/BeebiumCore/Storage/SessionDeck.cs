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
using Grpc.Core;

namespace Beebium.Client.Storage;

/// <summary>
/// The cassette deck of a window's machine (client specification 9.0), as
/// its status stream reports it. A refusal is the server's own sentence.
/// </summary>
public sealed class SessionDeck
{
    private readonly MachineSession _session;
    private readonly Action<string> _log;
    private uint? _mapGeneration;

    public SessionDeck(MachineSession session, Action<string> log)
    {
        (_session, _log) = (session, log);
        session.Connected += () => _ = Start(session.Link!);
    }

    public event Action? Changed;

    public DeckStatus Status { get; private set; } = new();
    /// <summary>How much signal there is in each second of the tape, 0 to 255; empty until the server has it.</summary>
    public ReadOnlyMemory<byte> SignalMap { get; private set; }
    public IReadOnlyList<BlankImage> Blanks { get; private set; } = [];
    /// <summary>All the library's tapes, usable or not.</summary>
    public IReadOnlyList<LibraryItem> Library { get; private set; } = [];

    /// <param name="url">A file URL, or a library item's bare id.</param>
    /// <returns>What went wrong, or null.</returns>
    public Task<RowMessage?> Insert(string url, string name) => Command(
        (s, o) => s.InsertTapeAsync(new InsertTapeRequest { Url = url }, o),
        r => (r.Success, r.Kind, r.Error), $"Beebium could not reach the cassette deck to insert {name}.");

    public Task<RowMessage?> SaveCopy(string name, string filepath, bool mayReplace) => Command(
        (s, o) => s.SaveTapeCopyAsync(new SaveTapeCopyRequest { DestinationPath = filepath, Overwrite = mayReplace }, o),
        r => (r.Success, r.Kind, r.Error), $"Beebium could not reach the cassette deck to save a copy of {name}.");

    public Task<RowMessage?> RestoreOriginal(string name) => Command(
        (s, o) => s.RestoreOriginalTapeAsync(new RestoreOriginalTapeRequest(), o),
        r => (r.Success, r.Kind, r.Error), $"Beebium could not reach the cassette deck to restore {name}.");

    public Task<RowMessage?> Press(DeckKey key) => key switch
    {
        DeckKey.ToBeginning => Seek(0),
        DeckKey.Rewind => Press((s, o) => s.RewindAsync(new RewindRequest(), o)),
        DeckKey.Stop => Press((s, o) => s.StopAsync(new StopRequest(), o)),
        DeckKey.Play => Press((s, o) => s.PlayAsync(new PlayRequest(), o)),
        DeckKey.Record => Press((s, o) => s.RecordAsync(new RecordRequest(), o)),
        DeckKey.FastForward => Press((s, o) => s.FastForwardAsync(new FastForwardRequest(), o)),
        DeckKey.ToAppendPoint => Command(
            (s, o) => s.SeekToAppendPointAsync(new SeekToAppendPointRequest(), o), r => (r.Success, r.Kind, r.Error), Unreached),
        DeckKey.Eject => Press((s, o) => s.EjectTapeAsync(new EjectTapeRequest(), o)),
        _ => throw new ArgumentOutOfRangeException(nameof(key)),
    };

    public Task<RowMessage?> Seek(double seconds)
    {
        // Shown there at once; the status that follows has the last word.
        Status = Status.Clone();
        Status.PositionSeconds = seconds;
        Changed?.Invoke();
        return Press((s, o) => s.SeekAsync(new SeekRequest { PositionSeconds = seconds }, o));
    }

    /// <returns>The new tape's path, or what went wrong.</returns>
    public async Task<(string Filepath, RowMessage? Failure)> Create(string label, string filepath, bool mayReplace)
    {
        var made = "";
        var failure = await Command(
            (s, o) => s.CreateTapeAsync(new CreateTapeRequest { Label = label, DestinationPath = filepath, Overwrite = mayReplace }, o),
            r =>
            {
                made = r.Path;
                return (r.Success, CassetteErrorKind.Unspecified, r.Error);
            },
            "Beebium could not reach the cassette deck to create the tape.");
        return (made, failure);
    }

    private const string Unreached = "Beebium could not reach the cassette deck.";

    private Task<RowMessage?> Press(Func<CassetteService.CassetteServiceClient, CallOptions, AsyncUnaryCall<CassetteResponse>> call) =>
        Command(call, r => (r.Success, r.Kind, r.Error), Unreached);

    private async Task<RowMessage?> Command<T>(Func<CassetteService.CassetteServiceClient, CallOptions, AsyncUnaryCall<T>> call,
        Func<T, (bool IsDone, CassetteErrorKind Kind, string Error)> outcome, string unreached)
        where T : class
    {
        if (_session.Link is not { } link)
        {
            return new RowMessage("", unreached);
        }
        var service = new CassetteService.CassetteServiceClient(link.Channel);
        var reply = await link.Ask(o => call(service, o), _log);
        if (reply.Value is null)
        {
            return new RowMessage(unreached, reply.Failure);
        }
        var (isDone, kind, error) = outcome(reply.Value);
        // Already a sentence, naming the tape: it is shown with no frame.
        return isDone ? null : new RowMessage("", error, OffersEject: kind == CassetteErrorKind.DeckOccupied);
    }

    private async Task Start(SessionLink link)
    {
        (Status, SignalMap, _mapGeneration, Blanks, Library) = (new DeckStatus(), default, null, [], []);
        Changed?.Invoke();
        var service = new CassetteService.CassetteServiceClient(link.Channel);
        _ = LoadImages(link, service);
        await link.Follow(service.SubscribeDeckStatus(new SubscribeDeckStatusRequest(), cancellationToken: link.Ended), status =>
        {
            Status = status;
            if (!status.SignalMapReady)
            {
                (SignalMap, _mapGeneration) = (default, null);
            }
            else if (_mapGeneration != status.SignalMapGeneration)
            {
                _mapGeneration = status.SignalMapGeneration;
                _ = LoadSignalMap(link, service, status.SignalMapGeneration);
            }
            Changed?.Invoke();
            return Task.CompletedTask;
        }, _log);
    }

    private async Task LoadSignalMap(SessionLink link, CassetteService.CassetteServiceClient service, uint generation)
    {
        var map = (await link.Ask(o => service.GetTapeSignalMapAsync(new GetTapeSignalMapRequest(), o), _log)).Value;
        if (map is { Success: true, Ready: true } && _mapGeneration == generation)
        {
            SignalMap = map.Levels.Memory;
            Changed?.Invoke();
        }
    }

    private async Task LoadImages(SessionLink link, CassetteService.CassetteServiceClient service)
    {
        var blanks = (await link.Ask(o => service.ListBlankTapesAsync(new ListBlankTapesRequest(), o), _log)).Value;
        var library = await Storage.Library.List(link, LibraryItemKind.Tape, _log);
        if (!link.Ended.IsCancellationRequested)
        {
            Blanks = blanks?.Tapes.Select(t => new BlankImage(t.Label, t.Filename)).ToList() ?? [];
            Library = library;
            Changed?.Invoke();
        }
    }
}
