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

namespace Beebium.Client.Storage;

/// <summary>A floppy drive in the storage sidebar.</summary>
public sealed class DriveRow : MediaRow
{
    /// <summary>How long a safe eject waits on a busy drive before forcing it is offered.</summary>
    public static readonly TimeSpan OffersForceAfter = TimeSpan.FromSeconds(3);

    private readonly SessionDiscs _discs;
    private readonly SettingsStore _settings;
    private readonly TimeProvider _time;
    private DiscDriveState _state;
    private int _ejects;

    public DriveRow(SessionDiscs discs, uint number, SettingsStore settings, Func<bool> isServerLocal, TimeProvider time)
        : base(settings, isServerLocal, time)
    {
        (_discs, Number, _settings, _time) = (discs, number, settings, time);
        Refresh();
    }

    public uint Number { get; }
    public DriveStatus Drive => _discs.Drive(Number) ?? new DriveStatus { Drive = Number };

    public override string Medium => "disc";
    public override string Title => $"Floppy Disc Drive {Number}";
    public override string Line => Drive.State switch
    {
        DiscDriveState.Loaded => Name,
        DiscDriveState.Ejecting => CanForce ? $"Ejecting {Name} - drive busy" : $"Ejecting {Name}...",
        _ => IsServerLocal ? "Empty - Drop disc image here" : "Empty - server is on another host",
    };

    public override bool IsEmpty => Drive.State == DiscDriveState.Empty;
    public override bool IsBorrowed => Drive.LibraryId.Length > 0;
    public bool IsEjecting => Drive.State == DiscDriveState.Ejecting;
    /// <summary>The eject has waited long enough to offer Force Eject. The server itself never gives up.</summary>
    public bool CanForce { get; private set; }
    public bool IsReadOnly => !IsEmpty && Drive.WriteProtected;
    /// <summary>Why the disc's changes cannot be written to its image, while they cannot; the server keeps trying.</summary>
    public string WriteFailure => Drive.WriteFailure;
    public string ActivityIndicator => $"floppy-{Number}-activity-led";

    public override IReadOnlyList<BlankImage> Blanks => _discs.Blanks;
    public override FileDialog InsertDialog => FileDialog.InsertDisc;
    public override FileDialog BlankDialog => FileDialog.NewBlankDisc;
    public override FileDialog CopyDialog => FileDialog.SaveDiscCopy;

    protected override string LibraryId => Drive.LibraryId;
    protected override string Url => Drive.DiscUrl;
    protected override IReadOnlyList<LibraryItem> AllLibrary => _discs.Library;
    protected override IReadOnlyList<string> RecentFilepaths => _settings.Current.RecentDiscs;

    private string Name => Drive.LibraryTitle.Length > 0 ? Drive.LibraryTitle : Drive.DiscName;

    public async Task Eject(bool isImmediate = false)
    {
        DismissMessage();
        ShowFailure(await _discs.Eject(Number, isImmediate));
    }

    public async Task CancelEject() => ShowFailure(await _discs.CancelEject(Number));

    /// <summary>The drives have changed; this one perhaps.</summary>
    public void Refresh()
    {
        var before = _state;
        _state = Drive.State;
        if (_state != before)
        {
            CanForce = false;
            _ejects++;
            if (_state == DiscDriveState.Ejecting)
            {
                _ = OfferForce(_ejects);
            }
            else if (_state == DiscDriveState.Empty)
            {
                ForgetFailure();
            }
        }
        if (Message is { OffersForceEject: true } && WriteFailure.Length == 0)
        {
            ForgetFailure();
        }
        NoteChanged();
    }

    protected override ClientSettings WithRecents(ClientSettings settings, IReadOnlyList<string> recents) => settings with { RecentDiscs = recents };
    protected override Task<RowMessage?> InsertUrl(string url, string name) => _discs.Insert(Number, url, name);
    protected override Task<(string Filepath, RowMessage? Failure)> CreateImage(string label, string filepath, bool mayReplace) =>
        _discs.Create(label, filepath, mayReplace);
    protected override Task<RowMessage?> SaveCopyTo(string filepath, bool mayReplace) => _discs.SaveCopy(Number, Name, filepath, mayReplace);
    protected override Task<RowMessage?> Restore() => _discs.RestoreOriginal(Number, Name);

    private async Task OfferForce(int eject)
    {
        await Task.Delay(OffersForceAfter, _time);
        if (eject == _ejects)
        {
            CanForce = true;
            NoteChanged();
        }
    }
}
