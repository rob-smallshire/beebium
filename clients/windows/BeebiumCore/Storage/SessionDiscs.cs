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

namespace Beebium.Client.Storage;

/// <summary>
/// The floppy drives of a window's machine, as the server numbers them: a
/// snapshot on connecting, then the disc event stream, never a poll.
/// </summary>
public sealed class SessionDiscs
{
    private readonly MachineSession _session;
    private readonly Action<string> _log;

    public SessionDiscs(MachineSession session, Action<string> log)
    {
        (_session, _log) = (session, log);
        session.Connected += () => _ = Start(session.Link!);
    }

    /// <summary>A drive, or the set of them, changed.</summary>
    public event Action? Changed;

    /// <summary>Whether the drives are known yet.</summary>
    public bool IsLoaded { get; private set; }
    public IReadOnlyList<DriveStatus> Drives { get; private set; } = [];
    public IReadOnlyList<BlankImage> Blanks { get; private set; } = [];
    /// <summary>All the library's discs, usable or not.</summary>
    public IReadOnlyList<LibraryItem> Library { get; private set; } = [];

    public DriveStatus? Drive(uint number) => Drives.FirstOrDefault(d => d.Drive == number);

    /// <param name="url">A file URL, or a library item's bare id.</param>
    /// <returns>What went wrong, or null.</returns>
    public Task<RowMessage?> Insert(uint drive, string url, string name) => Command(
        (service, o) => service.InsertDiscAsync(new InsertDiscRequest { Drive = drive, Url = url }, o),
        r => (r.Success, r.Kind, r.Error), "Insert failed", $"Beebium could not insert {name} in drive {drive}.");

    public async Task<RowMessage?> Eject(uint drive, bool isImmediate)
    {
        var (kind, lost) = (DiscErrorKind.Unspecified, "");
        var failure = await Command(
            (service, o) => service.EjectDiscAsync(new EjectDiscRequest { Drive = drive, Immediate = isImmediate }, o),
            r =>
            {
                (kind, lost) = (r.Kind, r.WriteFailure);
                return (r.Accepted, r.Kind, r.Error);
            }, "Eject failed", $"The disc in drive {drive} could not be ejected.");
        return failure is not null ? failure with { OffersForceEject = kind == DiscErrorKind.WriteFailed }
            : lost.Length > 0 ? new RowMessage("Changes lost", lost, OutlivesMedium: true)
            : null;
    }

    public Task<RowMessage?> CancelEject(uint drive) => Command(
        (service, o) => service.CancelEjectAsync(new CancelEjectRequest { Drive = drive }, o),
        r => (r.Cancelled, r.Kind, r.Error), "Couldn't cancel eject", $"The eject in drive {drive} could not be cancelled.");

    public Task<RowMessage?> SaveCopy(uint drive, string name, string filepath, bool mayReplace) => Command(
        (service, o) => service.SaveDiscCopyAsync(new SaveDiscCopyRequest { Drive = drive, DestinationPath = filepath, Overwrite = mayReplace }, o),
        r => (r.Success, r.Kind, r.Error), "Couldn't save copy", $"Beebium could not save a copy of {name}.");

    public Task<RowMessage?> RestoreOriginal(uint drive, string name) => Command(
        (service, o) => service.RestoreOriginalDiscAsync(new RestoreOriginalDiscRequest { Drive = drive }, o),
        r => (r.Success, r.Kind, r.Error), "Couldn't restore disc", $"Beebium could not restore {name} to its original contents.");

    /// <returns>The new image's path, or what went wrong.</returns>
    public async Task<(string Filepath, RowMessage? Failure)> Create(string label, string filepath, bool mayReplace)
    {
        if (_session.Link is not { } link)
        {
            return ("", Unreachable("The disc image could not be created."));
        }
        var service = new DiscService.DiscServiceClient(link.Channel);
        var reply = await link.Ask(o => service.CreateDiscAsync(
            new CreateDiscRequest { Label = label, DestinationPath = filepath, Overwrite = mayReplace }, o), _log);
        return reply.Value is not { } made ? ("", Unreachable("The disc image could not be created.", reply.Failure))
            : made.Success ? (made.CreatedPath, null)
            : ("", DiscFailure.FromCreate(made.Kind, made.Error));
    }

    private static RowMessage Unreachable(string sentence, string failure = "") =>
        DiscFailure.From(DiscErrorKind.Unspecified, "No answer", sentence, failure);

    private async Task<RowMessage?> Command<T>(Func<DiscService.DiscServiceClient, Grpc.Core.CallOptions, Grpc.Core.AsyncUnaryCall<T>> call,
        Func<T, (bool IsDone, DiscErrorKind Kind, string Error)> outcome, string otherwise, string sentence)
        where T : class
    {
        if (_session.Link is not { } link)
        {
            return Unreachable(sentence);
        }
        var service = new DiscService.DiscServiceClient(link.Channel);
        var reply = await link.Ask(o => call(service, o), _log);
        if (reply.Value is null)
        {
            return Unreachable(sentence, reply.Failure);
        }
        var (isDone, kind, error) = outcome(reply.Value);
        return isDone ? null : DiscFailure.From(kind, otherwise, sentence, error);
    }

    private async Task Start(SessionLink link)
    {
        (IsLoaded, Drives, Blanks, Library) = (false, [], [], []);
        Changed?.Invoke();
        var service = new DiscService.DiscServiceClient(link.Channel);
        // Subscribed before the snapshot, so that nothing falls between them.
        var events = service.SubscribeDiscEvents(new SubscribeDiscEventsRequest(), cancellationToken: link.Ended);
        _ = LoadImages(link, service);
        if (await Status(link, service) is { } status)
        {
            Drives = status.Drives;
            IsLoaded = true;
            Changed?.Invoke();
        }
        await link.Follow(events, e => Take(link, service, e), _log);
    }

    private async Task LoadImages(SessionLink link, DiscService.DiscServiceClient service)
    {
        // Once: neither can change on a running machine. None is no fault.
        var blanks = (await link.Ask(o => service.ListBlankDiscsAsync(new ListBlankDiscsRequest(), o), _log)).Value;
        var library = await Storage.Library.List(link, LibraryItemKind.FloppyDisc, _log);
        if (!link.Ended.IsCancellationRequested)
        {
            Blanks = blanks?.Discs.Where(d => d.Kind is "" or "floppy").Select(d => new BlankImage(d.Label, d.Filename)).ToList() ?? [];
            Library = library;
            Changed?.Invoke();
        }
    }

    private async Task<GetDriveStatusResponse?> Status(SessionLink link, DiscService.DiscServiceClient service) =>
        (await link.Ask(o => service.GetDriveStatusAsync(new GetDriveStatusRequest(), o), _log)).Value;

    private async Task Take(SessionLink link, DiscService.DiscServiceClient service, DiscEvent e)
    {
        if (Drive(e.Drive) is not { } drive)
        {
            return;
        }
        if (e.Type is not (DiscEventType.DiscEventMotorOn or DiscEventType.DiscEventMotorOff))
        {
            _log($"drive {e.Drive}: {e.Type} {e.Disc?.Name}");
        }
        Replace(After(drive, e));
        if (e.Type == DiscEventType.DiscEventInserted
            && (await Status(link, service))?.Drives.FirstOrDefault(d => d.Drive == e.Drive) is { } whole
            && whole.DiscUrl == e.DiscUrl)
        {
            // An event does not say whether the disc is borrowed.
            Replace(whole);
        }
    }

    private void Replace(DriveStatus drive)
    {
        Drives = Drives.Select(d => d.Drive == drive.Drive ? drive : d).ToList();
        Changed?.Invoke();
    }

    private static DriveStatus After(DriveStatus drive, DiscEvent e)
    {
        switch (e.Type)
        {
            case DiscEventType.DiscEventInserted:
                return new DriveStatus
                {
                    Drive = drive.Drive,
                    State = DiscDriveState.Loaded,
                    MotorOn = drive.MotorOn,
                    DiscName = e.Disc?.Name ?? "",
                    DiscUrl = e.DiscUrl,
                    WriteProtected = e.Disc?.WriteProtected ?? false,
                    Disc = e.Disc,
                };
            case DiscEventType.DiscEventEjected or DiscEventType.DiscEventForceEjected:
                return new DriveStatus { Drive = drive.Drive, MotorOn = drive.MotorOn };
        }
        var after = drive.Clone();
        switch (e.Type)
        {
            case DiscEventType.DiscEventEjectRequested:
                after.State = DiscDriveState.Ejecting;
                break;
            case DiscEventType.DiscEventEjectCancelled:
                after.State = DiscDriveState.Loaded;
                after.WriteFailure = e.WriteFailure;
                break;
            case DiscEventType.DiscEventWriteFailureChanged:
                after.WriteFailure = e.WriteFailure;
                break;
            case DiscEventType.DiscEventMotorOn:
                after.MotorOn = true;
                break;
            case DiscEventType.DiscEventMotorOff:
                after.MotorOn = false;
                break;
        }
        return after;
    }
}
