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
using Beebium.Client.Audio;

namespace Beebium.Client.Storage;

/// <summary>The cassette deck in the storage sidebar. A machine has one, so it has no number.</summary>
public sealed class DeckRow : MediaRow
{
    private readonly SessionDeck _deck;
    private readonly SettingsStore _settings;
    private bool _wasEmpty = true;
    private RowMessage? _loss;

    public DeckRow(SessionDeck deck, LiveInput live, SettingsStore settings, Func<bool> isServerLocal, TimeProvider time)
        : base(settings, isServerLocal, time)
    {
        (_deck, Live, _settings) = (deck, live, settings);
        deck.Changed += Refresh;
        live.Changed += Refresh;
        live.Starved += message => ShowFailure(message);
        live.Lost += message => ShowFailure(_loss = message);
    }

    /// <summary>A model without a cassette interface has no deck: absent, not disabled.</summary>
    public bool Exists => _deck.Status.HasCassetteInterface;
    public DeckStatus Status => _deck.Status;
    public LiveInput Live { get; }
    public ReadOnlySpan<byte> SignalMap => _deck.SignalMap.Span;

    public override string Medium => "tape";
    public override string Title => "Cassette";
    public override string Line => IsEmpty
        ? IsServerLocal ? "Empty - Drop tape image here" : "Empty - server is on another host"
        : Name;
    public override bool IsEmpty => !Status.TapeInserted;
    public override bool IsBorrowed => Status.LibraryId.Length > 0;

    public override IReadOnlyList<BlankImage> Blanks => _deck.Blanks;
    public override FileDialog InsertDialog => FileDialog.InsertTape;
    public override FileDialog BlankDialog => FileDialog.NewBlankTape;
    public override FileDialog CopyDialog => FileDialog.SaveTapeCopy;

    protected override string LibraryId => Status.LibraryId;
    // A live input's is no file's.
    protected override string Url => DeckPanel.IsLive(Status) ? "" : Status.Tape?.Url ?? "";
    protected override IReadOnlyList<LibraryItem> AllLibrary => _deck.Library;
    protected override IReadOnlyList<string> RecentFilepaths => _settings.Current.RecentTapes;

    private string Name => Status.LibraryTitle.Length > 0 ? Status.LibraryTitle : Status.Tape?.Name ?? "";

    public async Task Press(DeckKey key)
    {
        DismissMessage();
        if (key == DeckKey.Eject && Live.IsCapturing)
        {
            // The deck plays out what it holds, then lets the tape go. Pressed again, it is made to.
            Live.End();
            return;
        }
        ShowFailure(await _deck.Press(key));
    }

    public async Task Insert(AudioInput input)
    {
        DismissMessage();
        ShowFailure(await Live.Start(input));
    }

    public async Task Seek(double seconds)
    {
        DismissMessage();
        ShowFailure(await _deck.Seek(seconds));
    }

    private void Refresh()
    {
        // Why a live input went outlives it.
        if (IsEmpty && !_wasEmpty && Message != _loss)
        {
            ForgetFailure();
        }
        _wasEmpty = IsEmpty;
        NoteChanged();
    }

    protected override ClientSettings WithRecents(ClientSettings settings, IReadOnlyList<string> recents) => settings with { RecentTapes = recents };
    protected override Task<RowMessage?> InsertUrl(string url, string name) => _deck.Insert(url, name);
    protected override Task<(string Filepath, RowMessage? Failure)> CreateImage(string label, string filepath, bool mayReplace) =>
        _deck.Create(label, filepath, mayReplace);
    protected override Task<RowMessage?> SaveCopyTo(string filepath, bool mayReplace) => _deck.SaveCopy(Name, filepath, mayReplace);
    protected override Task<RowMessage?> Restore() => _deck.RestoreOriginal(Name);
}
