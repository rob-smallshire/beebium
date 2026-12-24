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
using Beebium.Client.Storage;

namespace Beebium.Tests.Storage;

public sealed class FilesTests : IDisposable
{
    private readonly string _dirpath = Directory.CreateTempSubdirectory("beebium-tests-").FullName;

    public void Dispose() => Directory.Delete(_dirpath, recursive: true);

    private SettingsStore Settings() => new(Path.Combine(_dirpath, "user", "settings.json"), _ => { });

    private string Folder(params string[] parts) => Directory.CreateDirectory(Path.Combine([_dirpath, .. parts])).FullName;

    [Theory]
    [InlineData("plain.ssd", "plain.ssd")]
    [InlineData("100% #1 disc?.ssd", "100%25%20%231%20disc%3F.ssd")]
    [InlineData("caf\u00e9.ssd", "caf%C3%A9.ssd")]
    public void A_path_goes_as_an_encoded_URL_and_comes_back(string filename, string encoded)
    {
        var filepath = Path.Combine(_dirpath, filename);
        var url = FileUrl.FromPath(filepath);
        Assert.StartsWith("file:///", url, StringComparison.Ordinal);
        Assert.EndsWith("/" + encoded, url, StringComparison.Ordinal);
        Assert.Equal(filepath, FileUrl.ToPath(url));
        Assert.Equal("/a bare/path.ssd", FileUrl.ToPath("/a bare/path.ssd"));
    }

    [Fact]
    public void Each_dialog_starts_where_it_was_last_used_else_in_Documents()
    {
        var (documents, tapes, discs) = (Folder("Documents"), Folder("my tapes"), Folder("my discs"));
        var settings = Settings();
        var locations = new DialogLocations(settings, documents, Folder("user"));
        Assert.Equal(documents, locations.StartDirpath(FileDialog.InsertTape));
        locations.Remember(FileDialog.InsertTape, Path.Combine(tapes, "a.uef"));
        locations.Remember(FileDialog.NewBlankTape, Path.Combine(discs, "b.uef"));
        Assert.Equal(tapes, locations.StartDirpath(FileDialog.InsertTape));
        Assert.Equal(discs, locations.StartDirpath(FileDialog.NewBlankTape));
        Assert.Equal(documents, locations.StartDirpath(FileDialog.InsertDisc));
        Assert.Empty(Directory.GetFiles(discs));      // the probe for writing leaves nothing

        Directory.Delete(tapes);
        Assert.Equal(documents, locations.StartDirpath(FileDialog.InsertTape));
        Assert.Equal(discs, new DialogLocations(Settings(), documents, Folder("user")).StartDirpath(FileDialog.NewBlankTape));
    }

    [Fact]
    public void No_dialog_remembers_the_templates_or_the_per_user_files()
    {
        var (documents, tapes) = (Folder("Documents"), Folder("my tapes"));
        var locations = new DialogLocations(Settings(), documents, Folder("user"));
        locations.Remember(FileDialog.InsertTape, Path.Combine(tapes, "a.uef"));
        foreach (var folder in new[] { Folder("share", "Blank-Tapes"), Folder("tapes", "blank"), Folder("user"), Folder("user", "library") })
        {
            locations.Remember(FileDialog.InsertTape, Path.Combine(folder, "C15.uef"));
            Assert.Equal(tapes, locations.StartDirpath(FileDialog.InsertTape));
        }
        locations.Remember(FileDialog.InsertTape, Path.Combine(Folder("blank"), "a.uef"));   // a folder of the user's
        Assert.Equal(Path.Combine(_dirpath, "blank"), locations.StartDirpath(FileDialog.InsertTape));
    }

    [Fact]
    public void Recent_files_are_newest_first_once_each_and_not_without_end()
    {
        IReadOnlyList<string> recents = [];
        foreach (var name in Enumerable.Range(0, 12).Select(i => $"{i}.ssd").Append("5.SSD"))
        {
            recents = ClientSettings.UpdatedRecents(recents, name);
        }
        Assert.Equal(["5.SSD", "11.ssd", "10.ssd", "9.ssd", "8.ssd", "7.ssd", "6.ssd", "4.ssd", "3.ssd", "2.ssd"], recents);
    }

    [Fact]
    public async Task The_volumes_and_the_sidebar_are_remembered()
    {
        var settings = Settings();
        settings.Update(s => s with { SidebarMode = SidebarMode.Sound });
        settings.UpdateOften(s => s.WithMixer("master", new MixerSetting(0.25, true)));
        Assert.Empty(Settings().Current.Mixer);
        // Another reader sees it once it is saved, which is soon.
        var until = DateTime.UtcNow.AddSeconds(10);
        while (Settings().Current.Mixer.Count == 0 && DateTime.UtcNow < until)
        {
            await Task.Delay(50);
        }
        var current = Settings().Current;
        Assert.Equal(new MixerSetting(0.25, true), current.Mixer["master"]);
        Assert.Equal(SidebarMode.Sound, current.SidebarMode);
        Assert.True(current.IsSidebarShown);
    }

    [Fact]
    public void The_library_offers_what_is_usable_the_presets_own_first()
    {
        static LibraryItem Item(string title, LibraryItemOrigin origin, bool isUsable = true) =>
            new() { Id = title, Title = title, Origin = origin, Usable = isUsable };
        Assert.Equal(["Zebra", "alpha", "Beta"], Library.Offered(
        [
            Item("Beta", LibraryItemOrigin.Builtin), Item("alpha", LibraryItemOrigin.Builtin),
            Item("Not for this machine", LibraryItemOrigin.Builtin, false), Item("Zebra", LibraryItemOrigin.Preset),
        ]).Select(i => i.Title));
    }
}
