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

/// <summary>What the menu on a loaded row holds.</summary>
public enum RowActions
{
    None,
    /// <summary>A file of the user's: Copy Path and Show in Folder.</summary>
    File,
    /// <summary>A library item with a working copy: Save a Copy and Restore Original.</summary>
    Borrowed,
}

/// <summary>A recent file as a menu lists it.</summary>
/// <param name="Exists">False disables it: it has been moved or deleted.</param>
public sealed record RecentFile(string Filepath, string Label, bool Exists);

/// <summary>
/// A place for a disc or a tape in the storage sidebar, and how one gets in
/// and out of it: what a floppy drive and the cassette deck have in common.
/// </summary>
public abstract class MediaRow(SettingsStore settings, Func<bool> isServerLocal, TimeProvider time)
{
    public static readonly TimeSpan NoticeLasts = TimeSpan.FromSeconds(4);
    private int _notices;

    /// <summary>What the row shows may have changed.</summary>
    public event Action? Changed;

    /// <summary>"disc" or "tape".</summary>
    public abstract string Medium { get; }
    public abstract string Title { get; }
    /// <summary>The line beneath the title: what is loaded, or how to load something.</summary>
    public abstract string Line { get; }
    public abstract bool IsEmpty { get; }
    public abstract bool IsBorrowed { get; }
    public abstract IReadOnlyList<BlankImage> Blanks { get; }
    public abstract FileDialog InsertDialog { get; }
    public abstract FileDialog BlankDialog { get; }
    public abstract FileDialog CopyDialog { get; }

    protected abstract string LibraryId { get; }
    protected abstract string Url { get; }
    protected abstract IReadOnlyList<LibraryItem> AllLibrary { get; }
    protected abstract IReadOnlyList<string> RecentFilepaths { get; }
    protected abstract ClientSettings WithRecents(ClientSettings settings, IReadOnlyList<string> recents);
    protected abstract Task<RowMessage?> InsertUrl(string url, string name);
    protected abstract Task<(string Filepath, RowMessage? Failure)> CreateImage(string label, string filepath, bool mayReplace);
    protected abstract Task<RowMessage?> SaveCopyTo(string filepath, bool mayReplace);
    protected abstract Task<RowMessage?> Restore();

    /// <summary>
    /// Whether paths can be exchanged with the server (client specification
    /// 3.2): Browse, Recent, New Blank, drops, Save a Copy and Show in Folder.
    /// </summary>
    public bool IsServerLocal => isServerLocal();
    public const string RemoteReason = "The server is on another host, so it cannot use files here.";

    public RowMessage? Message { get; private set; }

    /// <summary>The loaded file's path on the server's host; empty for none, or for a library item, whose id is no path.</summary>
    public string Filepath => IsEmpty || IsBorrowed ? "" : FileUrl.ToPath(Url);

    public IReadOnlyList<LibraryItem> OfferedLibrary => Library.Offered(AllLibrary);

    public RowActions Actions =>
        IsEmpty ? RowActions.None
        : !IsBorrowed ? Filepath.Length > 0 ? RowActions.File : RowActions.None
        : BorrowedItem is { Writable: true } ? RowActions.Borrowed : RowActions.None;

    /// <summary>The name to offer for a copy of the borrowed item.</summary>
    public string CopyFilename => BorrowedItem is { Filename.Length: > 0 } item ? item.Filename : LibraryId;

    private LibraryItem? BorrowedItem => AllLibrary.FirstOrDefault(i => i.Id == LibraryId);

    public IReadOnlyList<RecentFile> Recents
    {
        get
        {
            var names = RecentFilepaths.Select(Path.GetFileName).ToList();
            // Two of one name are told apart by their folders.
            return RecentFilepaths.Select((filepath, i) => new RecentFile(
                filepath,
                names.Count(n => n == names[i]) > 1 ? $"{names[i]} ({Path.GetFileName(Path.GetDirectoryName(filepath))})" : names[i]!,
                File.Exists(filepath))).ToList();
        }
    }

    public void ClearRecents() => settings.Update(s => WithRecents(s, []));

    public async Task Insert(string filepath)
    {
        DismissMessage();
        if (!ShowFailure(await InsertUrl(FileUrl.FromPath(filepath), Path.GetFileName(filepath))))
        {
            // Only what the user put in, and the server took.
            settings.Update(s => WithRecents(s, ClientSettings.UpdatedRecents(RecentFilepaths, filepath)));
        }
    }

    /// <summary>Lends a library item by its id: no path crosses, so any server will do. Not a recent file.</summary>
    public async Task Borrow(LibraryItem item)
    {
        DismissMessage();
        ShowFailure(await InsertUrl(item.Id, item.Title));
    }

    /// <summary>Makes a new image from a template, then, a step of its own, inserts it.</summary>
    /// <param name="chosen">What the save dialog gave: the user has agreed to replace that file, and no other.</param>
    public async Task InsertNewBlank(BlankImage blank, string chosen)
    {
        DismissMessage();
        var isWhole = chosen.EndsWith(blank.Extension, StringComparison.OrdinalIgnoreCase);
        var (filepath, failure) = await CreateImage(blank.Label, isWhole ? chosen : chosen + blank.Extension, mayReplace: isWhole);
        if (!ShowFailure(failure))
        {
            await Insert(filepath);
        }
    }

    public async Task SaveCopy(string chosen)
    {
        DismissMessage();
        var extension = Path.GetExtension(CopyFilename);
        var isWhole = chosen.EndsWith(extension, StringComparison.OrdinalIgnoreCase);
        var filepath = isWhole ? chosen : chosen + extension;
        if (!ShowFailure(await SaveCopyTo(filepath, mayReplace: isWhole)))
        {
            ShowNotice($"Saved a copy as {Path.GetFileName(filepath)}");
        }
    }

    public async Task RestoreOriginal()
    {
        DismissMessage();
        ShowFailure(await Restore());
    }

    /// <summary>
    /// Why a file cannot be dropped here, or null. The file itself is not
    /// judged: that is for the server.
    /// </summary>
    public string? DropRefusal =>
        !IsServerLocal ? "Server is on another host"
        : !IsEmpty ? $"Eject {Medium} first"
        : null;

    public async Task Drop(IReadOnlyList<string> filepaths)
    {
        // The state may have changed while the drag was in the air.
        if (DropRefusal is { } refusal)
        {
            ShowNotice(refusal);
        }
        else if (filepaths.Count != 1)
        {
            ShowNotice($"Drop a single {Medium} image");
        }
        else
        {
            await Insert(filepaths[0]);
        }
    }

    /// <summary>Says something for a few seconds. A failure still standing is not hidden by it.</summary>
    public void ShowNotice(string text)
    {
        if (Message is not { IsFailure: true })
        {
            Say(RowMessage.Notice(text));
            _ = Expire(++_notices);
        }
    }

    public void DismissMessage() => Say(null);

    protected bool ShowFailure(RowMessage? failure)
    {
        if (failure is not null)
        {
            Say(failure);
        }
        return failure is not null;
    }

    /// <summary>What was said of a disc or tape goes with it.</summary>
    protected void ForgetFailure()
    {
        if (Message is { IsFailure: true, OutlivesMedium: false })
        {
            Message = null;
        }
    }

    protected void NoteChanged() => Changed?.Invoke();

    private void Say(RowMessage? message)
    {
        if (Message != message)
        {
            Message = message;
            NoteChanged();
        }
    }

    private async Task Expire(int notice)
    {
        await Task.Delay(NoticeLasts, time);
        if (notice == _notices && Message is { IsFailure: false })
        {
            DismissMessage();
        }
    }
}
