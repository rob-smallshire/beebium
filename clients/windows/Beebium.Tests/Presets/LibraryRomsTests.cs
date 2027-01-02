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

using Beebium.Client.Presets;
using Beebium.Client.Servers;

namespace Beebium.Tests.Presets;

/// <summary>Library ROMs in the draft's sockets, a set across several: client specification 5.10.</summary>
public class LibraryRomsTests
{
    private static readonly LibraryRom Logo = new() { Id = "logo", Kind = "rom", Title = "Logo 1.0e", Socket = "sideways", Parts = 2 };
    private static readonly LibraryRom View = new() { Id = "view", Kind = "rom", Title = "View", Socket = "sideways" };
    private readonly SidewaysDraft _sideways;
    private readonly FittedRoms _roms;

    public LibraryRomsTests()
    {
        _sideways = new(Schemas.Draft("""
            {"model": "model-b", "sideways_bank": {"slots": [{"slot": 15, "type": "rom", "image_uri": "bbc-basic_2.rom"}]}}
            """), Schemas.ModelB);
        _roms = new(_sideways, [Logo, View]);
    }

    private string[] Images => _sideways.Sockets.Select(s => _sideways.Content(s).Image).ToArray();

    [Fact]
    public void A_set_fills_the_nearest_free_sockets_below_first()
    {
        _roms.Fit(_sideways.Sockets[2], Logo);                   // slot 13
        Assert.Equal(["bbc-basic_2.rom", "", "logo.1.rom", "logo.2.rom"], Images);
        Assert.Equal((Logo, 2), _roms.PartAt(_sideways.Sockets[3]));
        Assert.Equal("Logo 1.0e", _roms.TitleAt(_sideways.Sockets[2]));
        Assert.Equal("Logo 1.0e part 2", _roms.TitleAt(_sideways.Sockets[3]));

        _roms.Clear(_sideways.Sockets[2]);
        _roms.Fit(_sideways.Sockets[3], Logo);                   // the last: the rest above it
        Assert.Equal(["bbc-basic_2.rom", "", "logo.2.rom", "logo.1.rom"], Images);
    }

    [Fact]
    public void A_cartridge_sockets_slot_is_named_by_its_rom_or_as_a_cartridge()
    {
        const string Fitted = """, "extensions": [{"name": "acorn-rom-cartridge", "config": {"at": "cartridge-front"}}], "sideways_bank": {"slots": [{"slot": 2, "type": "rom", "image_uri": "view"}]}""";
        string[] Names(string more)
        {
            var roms = new FittedRoms(new(Schemas.Draft($$"""{"model": "master-128"{{more}}}"""), Schemas.Master128), [View]);
            return [.. Enumerable.Range(0, 5).Select(slot => roms.NameOf(slot, image => image))];
        }
        Assert.Equal(["Cartridge", "Cartridge", "Cartridge", "Cartridge", "Sideways RAM"], Names(""));
        Assert.Equal(["Cartridge", "Cartridge", "View", "Cartridge", "Sideways RAM"], Names(Fitted));
    }

    [Fact]
    public void Replacing_or_clearing_one_part_empties_the_others()
    {
        _roms.Fit(_sideways.Sockets[1], Logo);
        _roms.Fit(_sideways.Sockets[1], View);
        Assert.Equal(["bbc-basic_2.rom", "view", "", ""], Images);
        Assert.Equal("View", _roms.TitleAt(_sideways.Sockets[1]));
        _roms.Fit(_sideways.Sockets[1], Logo);
        _roms.Set(_sideways.Sockets[2], new("rom", "mine.rom"));
        Assert.Equal(["bbc-basic_2.rom", "", "mine.rom", ""], Images);
        Assert.Equal("", _roms.TitleAt(_sideways.Sockets[2]));   // not the library's to name
    }
}
