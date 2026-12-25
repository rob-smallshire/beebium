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

using System.Runtime.InteropServices;
using Beebium.Client.Application;
using Beebium.Client.Audio;
using Beebium.Client.Connection;
using Beebium.Client.Storage;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Storage;

/// <summary>A drive's row and the deck's against an in-process server.</summary>
public sealed class RowTests : IDisposable
{
    private readonly string _dirpath = Directory.CreateTempSubdirectory("beebium-tests-").FullName;

    private readonly FakeInputs _inputs = new();

    public void Dispose() => Directory.Delete(_dirpath, recursive: true);

    /// <summary>A machine with an empty drive 1 and a deck, and what a window makes of it.</summary>
    private async Task With(Func<FakeBeebiumServer, DriveRow, DeckRow, Task> body, bool isLocal = true, DriveStatus? held = null)
    {
        await using var server = FakeBeebiumServer.Start();
        server.Info.HostFingerprint = isLocal ? FakeBeebiumServer.HostFingerprint : "another";
        server.Drives.HasDiscController = true;
        server.Drives.Drives.Add(held ?? new DriveStatus { Drive = 1 });
        server.Library.Items.Add(new LibraryItem { Id = "elite", Title = "Elite", Filename = "elite.ssd", Kind = LibraryItemKind.FloppyDisc, Usable = true, Writable = true });
        server.Library.Items.Add(new LibraryItem { Id = "frak", Title = "Frak!", Filename = "frak.csw", Kind = LibraryItemKind.Tape, Usable = true });
        server.Extensions.Extensions.Add(new ExtensionInfo { StorageDevices = { new StorageDevice { Name = "Hard Disc Drive 0" } } });
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        var discs = new SessionDiscs(session, _ => { });
        var deck = new SessionDeck(session, _ => { });
        var hardDiscs = new Beebium.Client.Peripherals.SessionPeripherals(session, _ => { });
        var settings = new SettingsStore(Path.Combine(_dirpath, "settings.json"), _ => { });
        var driveRow = new DriveRow(discs, 1, settings, () => session.IsServerLocal, TimeProvider.System);
        discs.Changed += driveRow.Refresh;
        var deckRow = new DeckRow(deck, new LiveInput(session, deck, _inputs, TimeProvider.System, _ => { }), settings, () => session.IsServerLocal, TimeProvider.System);
        await session.Connect(server.Endpoint);
        server.Push(new DeckStatus { HasCassetteInterface = true });
        await Until(() => discs.IsLoaded && deckRow.Exists && discs.Library.Count > 0 && deck.Library.Count > 0 && hardDiscs.Devices.Count > 0, "the machine's storage");
        await body(server, driveRow, deckRow);
        session.Disconnect();
    }

    private static DriveStatus Unwritable =>
        new() { Drive = 1, State = DiscDriveState.Loaded, DiscName = "a.ssd", DiscUrl = "file:///a.ssd", WriteFailure = "It cannot be written." };

    private static DiscEvent Event(DiscEventType type, string url = "", string name = "") =>
        new() { Drive = 1, Type = type, DiscUrl = url, Disc = new DiscMetadata { Name = name, WriteProtected = true } };

    private string File(string name)
    {
        var filepath = Path.Combine(_dirpath, name);
        System.IO.File.WriteAllText(filepath, "");
        return filepath;
    }

    private static DeckStatus Live() => new()
    {
        HasCassetteInterface = true, TapeInserted = true, Tape = new TapeMetadata { Format = "LIVE", Name = "Line In" },
    };

    [Fact]
    public void A_live_input_is_streamed_as_it_comes_until_Eject_ends_it() => Run(() => With(async (server, _, deck) =>
    {
        await deck.Insert(FakeInputs.LineIn);
        _inputs.Capture!.Give(0.5f, 0, 0.25f, 0);
        await Until(() => server.LiveChunks.Count == 2, "the format and the samples");
        var chunks = server.LiveChunks.ToList();
        Assert.Equal(new AudioInputFormat { SampleRate = 44100, SampleFormat = AudioSampleFormat.F32, Channels = 2, Channel = "left", DeviceName = "Line In" },
            chunks[0].Format);
        Assert.Equal([0.5f, 0, 0.25f, 0], MemoryMarshal.Cast<byte, float>(chunks[1].Samples.Span).ToArray());
        Assert.InRange(deck.Live.Level.Peak, -6.1, -6);

        server.Push(Live());
        await Until(() => !deck.IsEmpty, "the live tape");
        Assert.Equal("End the live input", DeckPanel.KeyState(DeckKey.Eject, deck.Status).Hint);
        await deck.Press(DeckKey.Eject);
        await Until(() => server.LiveEnd.Length > 0, "the stream's end");
        // In good order, so that what the server holds is played out.
        Assert.Equal("completed", server.LiveEnd);
        Assert.Empty(server.Requests);
        Assert.Null(deck.Message);
    }, isLocal: false));

    [Theory]
    [InlineData(true, "The input device changed while the live tape was playing; choose it again from Input Device.", "Line In gave 44100 Hz, stereo, and now gives 48000 Hz, mono.")]
    [InlineData(false, "The input device was disconnected while the live tape was playing.", "Line In")]
    public void A_lost_input_cancels_the_stream_and_its_failure_outlives_the_tape(bool isThere, string title, string detail) => Run(() => With(async (server, _, deck) =>
    {
        await deck.Insert(FakeInputs.LineIn);
        server.Push(Live());
        await Until(() => !deck.IsEmpty && !server.LiveChunks.IsEmpty, "the live tape");
        _inputs.Capture!.Lose(new InputLoss(isThere ? new InputFormat(48000, 1) : null));
        await Until(() => deck.Message is not null && server.LiveEnd.Length > 0, "the failure");
        Assert.Equal("cancelled", server.LiveEnd);
        Assert.True(_inputs.Capture.IsDisposed);
        server.Push(new DeckStatus { HasCassetteInterface = true });
        await Until(() => deck.IsEmpty, "the eject");
        Assert.Equal(new RowMessage(title, detail), deck.Message);
    }));

    [Fact]
    public void A_live_input_refused_by_the_server_or_by_Windows_says_why() => Run(() => With(async (server, _, deck) =>
    {
        server.LiveRefusal = new StreamAudioSummary { Error = "There is a tape in the deck.", Kind = CassetteErrorKind.DeckOccupied };
        await deck.Insert(FakeInputs.LineIn);
        await Until(() => deck.Message is not null, "the refusal");
        Assert.Equal(new RowMessage("", "There is a tape in the deck.", OffersEject: true), deck.Message);
        Assert.True(_inputs.Capture!.IsDisposed);

        _inputs.Refusal = new AudioInputException("Beebium could not open Line In.", new IOException("Gone."));
        await deck.Insert(FakeInputs.LineIn);
        Assert.Equal(new RowMessage("Beebium could not open Line In.", "Gone."), deck.Message);
    }));

    [Fact]
    public void A_file_dropped_on_the_window_goes_to_the_deck_or_the_first_empty_drive() => Run(() => With(async (server, drive, deck) =>
    {
        Assert.Same(deck, WindowDrop.Target(File("a.UEF"), deck, [drive]));
        Assert.Same(drive, WindowDrop.Target(File("a.ssd"), deck, [drive]));
        Assert.Null(WindowDrop.Target(File("a.ssd"), deck, []));

        server.Push(Event(DiscEventType.DiscEventInserted, FileUrl.FromPath(File("a.ssd")), "a.ssd"));
        await Until(() => !drive.IsEmpty, "the insert event");
        Assert.Same(drive, WindowDrop.Target(File("b.ssd"), deck, [drive]));
    }));

    [Fact]
    public void A_disc_goes_in_by_its_URL_and_is_then_recent() => Run(() => With(async (server, drive, _) =>
    {
        Assert.Equal(("Floppy Disc Drive 1", "Empty - Drop disc image here"), (drive.Title, drive.Line));
        var filepath = File("a disc.ssd");
        await drive.Drop([filepath]);
        Assert.Null(drive.Message);
        Assert.Contains("a%20disc.ssd", server.Requests.Single(), StringComparison.Ordinal);
        Assert.Equal([new RecentFile(filepath, "a disc.ssd", true)], drive.Recents);

        server.Push(Event(DiscEventType.DiscEventInserted, FileUrl.FromPath(filepath), "a disc.ssd"));
        await Until(() => !drive.IsEmpty, "the insert event");
        Assert.Equal(("a disc.ssd", filepath, RowActions.File, true), (drive.Line, drive.Filepath, drive.Actions, drive.IsReadOnly));

        await drive.Drop([filepath]);
        Assert.Equal(RowMessage.Notice("Eject disc first"), drive.Message);
        server.Push(Event(DiscEventType.DiscEventEjected));
        await Until(() => drive.IsEmpty, "the eject event");
        await drive.Drop([filepath, filepath]);
        Assert.Equal(RowMessage.Notice("Drop a single disc image"), drive.Message);
        Assert.Single(server.Requests);

        System.IO.File.Delete(filepath);
        Assert.False(drive.Recents.Single().Exists);
        drive.ClearRecents();
        Assert.Empty(drive.Recents);
    }));

    [Fact]
    public void A_refused_disc_says_why_until_dismissed_and_is_not_recent() => Run(() => With(async (server, drive, _) =>
    {
        server.InsertDisc = new InsertDiscResponse { Kind = DiscErrorKind.Empty, Error = "file is empty: x.ssd" };
        await drive.Insert(File("x.ssd"));
        Assert.Equal("Empty disc image\nBeebium could not insert x.ssd in drive 1.\nfile is empty: x.ssd", drive.Message!.Text);
        drive.ShowNotice("Something passing");
        Assert.True(drive.Message.IsFailure);
        Assert.Empty(drive.Recents);

        server.InsertDisc = new InsertDiscResponse { Kind = (DiscErrorKind)99, Error = "of a kind yet unknown" };
        await drive.Insert(File("x.ssd"));
        Assert.Equal("Insert failed", drive.Message.Title);
        Assert.EndsWith("of a kind yet unknown", drive.Message.Detail, StringComparison.Ordinal);
        drive.DismissMessage();
        Assert.Null(drive.Message);
    }));

    [Fact]
    public void A_library_disc_is_lent_by_id_from_any_server_and_has_no_path() => Run(() => With(async (server, drive, _) =>
    {
        Assert.Equal("Empty - server is on another host", drive.Line);
        Assert.Equal("Server is on another host", drive.DropRefusal);
        await drive.Borrow(drive.OfferedLibrary.Single());
        Assert.Contains("\"url\": \"elite\"", server.Requests.Single(), StringComparison.Ordinal);
        Assert.Empty(drive.Recents);

        server.Drives = new GetDriveStatusResponse
        {
            Drives = { new DriveStatus { Drive = 1, State = DiscDriveState.Loaded, DiscName = "elite.ssd", DiscUrl = "elite", LibraryId = "elite", LibraryTitle = "Elite" } },
        };
        server.Push(Event(DiscEventType.DiscEventInserted, "elite", "elite.ssd"));
        await Until(() => drive.IsBorrowed, "the library's title");
        Assert.Equal(("Elite", "", RowActions.Borrowed, "elite.ssd"), (drive.Line, drive.Filepath, drive.Actions, drive.CopyFilename));
        await drive.SaveCopy(Path.Combine(_dirpath, "mine"));
        Assert.Contains("mine.ssd", server.Requests.Last(), StringComparison.Ordinal);
        Assert.DoesNotContain("overwrite", server.Requests.Last(), StringComparison.Ordinal);
        Assert.Equal(RowMessage.Notice("Saved a copy as mine.ssd"), drive.Message);
    }, isLocal: false));

    [Fact]
    public void An_eject_waits_can_be_cancelled_and_after_a_while_forced() => Run(() => With(async (server, drive, _) =>
    {
        server.Push(Event(DiscEventType.DiscEventInserted, "/a.ssd", "a.ssd"));
        await Until(() => !drive.IsEmpty, "the disc");
        await drive.Eject();
        server.Push(Event(DiscEventType.DiscEventEjectRequested));
        await Until(() => drive.IsEjecting, "the eject to begin");
        Assert.Equal(("Ejecting a.ssd...", false), (drive.Line, drive.CanForce));
        await Until(() => drive.CanForce, "force to be offered");
        await drive.CancelEject();
        server.Push(Event(DiscEventType.DiscEventEjectCancelled));
        await Until(() => !drive.IsEjecting, "the cancel");
        Assert.Equal(("a.ssd", false), (drive.Line, drive.CanForce));
        await drive.Eject(isImmediate: true);
        Assert.Equal(["EjectDiscRequest", "CancelEjectRequest", "EjectDiscRequest"], server.Requests.Select(r => r.Split(' ')[0]));
        Assert.Contains("immediate", server.Requests.Last(), StringComparison.Ordinal);
    }));

    [Fact]
    public void A_disc_that_cannot_be_written_is_warned_of_until_it_can() => Run(() => With(async (server, drive, _) =>
    {
        Assert.Equal("It cannot be written.", drive.WriteFailure);  // as it was on connecting
        server.Push(new DiscEvent { Drive = 1, Type = DiscEventType.DiscEventWriteFailureChanged });
        await Until(() => drive.WriteFailure.Length == 0, "the failure to clear");
        server.Push(new DiscEvent { Drive = 1, Type = DiscEventType.DiscEventWriteFailureChanged, WriteFailure = "It is gone." });
        await Until(() => drive.WriteFailure == "It is gone.", "the new failure");
        Assert.Null(drive.Message);

        server.Push(Event(DiscEventType.DiscEventEjectRequested));
        await Until(() => drive.IsEjecting, "the eject to begin");
        server.Push(new DiscEvent { Drive = 1, Type = DiscEventType.DiscEventEjectCancelled, WriteFailure = "It is still gone." });
        await Until(() => !drive.IsEjecting, "the eject to be given up");
        Assert.Equal("It is still gone.", drive.WriteFailure);
        server.Push(Event(DiscEventType.DiscEventForceEjected));
        await Until(() => drive.IsEmpty, "the forced eject");
        Assert.Equal("", drive.WriteFailure);
    }, held: Unwritable));

    [Fact]
    public void An_eject_refused_for_unwritten_changes_offers_to_force_it_and_tells_of_the_loss() => Run(() => With(async (server, drive, _) =>
    {
        server.EjectDisc = new EjectDiscResponse { Kind = DiscErrorKind.WriteFailed, Error = "It cannot be written." };
        await drive.Eject();
        Assert.EndsWith("It cannot be written.", drive.Message!.Text, StringComparison.Ordinal);
        Assert.True(drive.Message.OffersForceEject);
        server.Push(new DiscEvent { Drive = 1, Type = DiscEventType.DiscEventWriteFailureChanged });
        await Until(() => drive.Message is null, "the refusal to go with its reason");

        server.EjectDisc = new EjectDiscResponse { Accepted = true, WriteFailure = "Changes were lost." };
        await drive.Eject(isImmediate: true);
        server.Push(Event(DiscEventType.DiscEventForceEjected));
        await Until(() => drive.IsEmpty, "the forced eject");
        Assert.EndsWith("Changes were lost.", drive.Message!.Text, StringComparison.Ordinal);  // though the disc is gone
        Assert.False(drive.Message.OffersForceEject);
    }, held: Unwritable));

    [Fact]
    public void A_blank_disc_is_made_with_its_extension_and_put_in() => Run(() => With(async (server, drive, _) =>
    {
        var blank = drive.Blanks.Single();
        Assert.Equal(("DFS 200K", ".ssd"), (blank.Label, blank.Extension));
        await drive.InsertNewBlank(blank, Path.Combine(_dirpath, "new.SSD"));
        await drive.InsertNewBlank(blank, Path.Combine(_dirpath, "bare"));
        var requests = server.Requests.ToArray();
        Assert.Contains("\"overwrite\": true", requests[0], StringComparison.Ordinal);   // the dialog asked
        Assert.Contains("bare.ssd", requests[2], StringComparison.Ordinal);              // of this name it did not
        Assert.DoesNotContain("overwrite", requests[2], StringComparison.Ordinal);
        Assert.StartsWith("InsertDiscRequest", requests[3], StringComparison.Ordinal);
        Assert.Equal(["bare.ssd", "new.SSD"], drive.Recents.Select(r => r.Label));
    }));

    [Fact]
    public void The_deck_follows_its_status_and_fetches_each_signal_map_once() => Run(() => With(async (server, _, deck) =>
    {
        Assert.True(deck.IsEmpty);
        server.SignalMap = new TapeSignalMap { Success = true, Ready = true, Levels = Google.Protobuf.ByteString.CopyFrom(1, 2) };
        var status = new DeckStatus
        {
            HasCassetteInterface = true,
            TapeInserted = true,
            Tape = new TapeMetadata { Name = "a.uef", Url = "file:///a.uef" },
            SignalMapReady = true,
            SignalMapGeneration = 4,
        };
        server.Push(status);
        server.Push(status);
        await Until(() => deck.SignalMap.Length == 2, "the map");
        Assert.Equal(("a.uef", RowActions.File), (deck.Line, deck.Actions));
        server.Push(new DeckStatus(status) { SignalMapGeneration = 5, PositionSeconds = 9 });
        await Until(() => server.Requests.Count == 2, "the new map");
        Assert.All(server.Requests, r => Assert.StartsWith("GetTapeSignalMapRequest", r, StringComparison.Ordinal));
        await deck.Seek(30);
        Assert.Equal(30, deck.Status.PositionSeconds);
        server.Push(new DeckStatus { HasCassetteInterface = true });
        await Until(() => deck.IsEmpty, "the eject");
        Assert.Equal(0, deck.SignalMap.Length);
    }));

    [Fact]
    public void A_refusal_of_the_decks_is_the_servers_sentence_alone() => Run(() => With(async (server, _, deck) =>
    {
        server.InsertTape = new InsertTapeResponse { Kind = CassetteErrorKind.DeckOccupied, Error = "There is a tape in the deck." };
        await deck.Insert(File("b.uef"));
        Assert.Equal(new RowMessage("", "There is a tape in the deck.", OffersEject: true), deck.Message);
        Assert.Empty(deck.Recents);
        server.DeckAnswer = new CassetteResponse { Error = "The deck is empty." };
        await deck.Press(DeckKey.Play);
        Assert.Equal("The deck is empty.", deck.Message!.Text);
        await deck.Borrow(deck.OfferedLibrary.Single());
        Assert.Contains("\"url\": \"frak\"", server.Requests.Last(), StringComparison.Ordinal);
    }));
}
