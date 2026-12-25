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

namespace Beebium.Client.Storage;

/// <summary>
/// What a drive or the deck has to say. A failure stays, whole, until it is
/// dismissed or overtaken; a notice, of something plain to see, goes by itself.
/// </summary>
/// <param name="Title">A few words; empty for a server's sentence, which needs none.</param>
/// <param name="Detail">The server's own words with their sentence.</param>
/// <param name="OffersEject">Ejecting what is there is the way out.</param>
/// <param name="OffersForceEject">Ejecting it at the cost of its unwritten changes is.</param>
/// <param name="OutlivesMedium">It is of a loss, so it stays when the disc has gone.</param>
public sealed record RowMessage(
    string Title, string Detail, bool IsFailure = true, bool OffersEject = false, bool OffersForceEject = false, bool OutlivesMedium = false)
{
    public static RowMessage Notice(string text) => new(text, "", IsFailure: false);

    /// <summary>All of it, for copying.</summary>
    public string Text => string.Join('\n', new[] { Title, Detail }.Where(t => t.Length > 0));
}

/// <summary>
/// A refused disc operation in the client's words: the kind picks the title,
/// and the server's text is always shown as it came.
/// </summary>
public static class DiscFailure
{
    public static RowMessage From(DiscErrorKind kind, string otherwise, string sentence, string error) =>
        new(Title(kind) ?? otherwise, Join(sentence, error), OffersEject: kind == DiscErrorKind.DriveOccupied);

    public static RowMessage FromCreate(CreateDiscErrorKind kind, string error) => kind switch
    {
        CreateDiscErrorKind.UnknownLabel => new("Unknown template", Join("That blank disc template is not available.", error)),
        CreateDiscErrorKind.DestinationExists => new("File exists", Join("A file already exists there.", error)),
        CreateDiscErrorKind.WriteFailed => new("Couldn't write disc", Join("The disc image could not be written.", error)),
        CreateDiscErrorKind.WrongExtension => new("Wrong extension", Join("That name has the wrong file extension for this disc.", error)),
        _ => new("Couldn't create disc", Join("The disc image could not be created.", error)),
    };

    private static string Join(string sentence, string error) => error.Length > 0 ? $"{sentence}\n{error}" : sentence;

    private static string? Title(DiscErrorKind kind) => kind switch
    {
        DiscErrorKind.CannotOpen => "Cannot open",
        DiscErrorKind.Empty => "Empty disc image",
        DiscErrorKind.ReadError => "Read error",
        DiscErrorKind.Unrecognised => "Unrecognised format",
        DiscErrorKind.LoadFailed => "Couldn't load disc",
        DiscErrorKind.NoController => "No disc controller",
        DiscErrorKind.InvalidDrive => "Invalid drive",
        DiscErrorKind.DriveOccupied => "Drive occupied",
        DiscErrorKind.UnknownLibraryDisc => "Not in library",
        DiscErrorKind.LibraryDiscInOtherDrive => "Already in other drive",
        DiscErrorKind.NoDisc => "No disc",
        DiscErrorKind.NotBorrowed => "Not a library disc",
        DiscErrorKind.ReadOnlyItem => "Read-only",
        DiscErrorKind.DestinationExists => "File exists",
        DiscErrorKind.WrongExtension => "Wrong extension",
        DiscErrorKind.WriteFailed => "Couldn't write disc",
        _ => null,
    };
}
