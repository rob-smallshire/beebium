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

using Beebium.Client.Memory;

namespace Beebium.Tests.Memory;

public sealed class SocketRowTests
{
    private static readonly SidewaysProtectionGroup Board = new() { Id = "board", Slots = { Enumerable.Range(0, 16).Select(n => (uint)n) }, SupportsWriteProtect = true, WriteProtected = true };
    private static readonly SidewaysProtectionGroup Fourteen = new() { Id = "socket-14", Slots = { 14 }, SupportsHide = true };

    [Fact]
    public void A_socket_that_answers_several_slots_ranks_by_the_highest()
    {
        var row = SocketRow.For(new SocketStatus
        {
            SocketIndex = 3, AliasedSlots = { 3, 15, 7, 11 }, Type = SidewaysSlotType.Rom, Populated = true, SocketLabel = "IC101", ImageName = "/roms/b.rom",
            RomHeader = new RomHeader { Recognised = true, Title = "BASIC", Version = "2", Kinds = { "language", "romfs" } },
        }, []);
        Assert.Equal(15u, row.Priority);
        Assert.Equal("BASIC 2", row.Name);
        Assert.Equal("ROM", row.Status);
        Assert.Equal("IC101\nSlots 3, 7, 11, 15 (priority 15)\nLanguage / ROMFS", row.Details);
        Assert.True(row.HasActions);
        Assert.False(row.HasPadlock);
    }

    [Theory]
    [InlineData("/roms/odd.rom", "odd.rom")]
    [InlineData("C:\\roms\\odd.rom", "odd.rom")]
    [InlineData("", "")]
    public void An_image_with_no_header_goes_by_its_filename(string image, string name) =>
        Assert.Equal(name, SocketRow.For(new SocketStatus { SocketIndex = 4, Type = SidewaysSlotType.Rom, Populated = true, ImageName = image }, []).Name);

    [Fact]
    public void A_switch_goes_with_the_sockets_it_covers()
    {
        var ram = SocketRow.For(new SocketStatus { SocketIndex = 14, Type = SidewaysSlotType.Ram }, [Board, Fourteen]);
        Assert.Equal(("board", "socket-14"), (ram.WriteProtect!.Id, ram.Hide!.Id));
        Assert.True(ram.HasPadlock);
        var rom = SocketRow.For(new SocketStatus { SocketIndex = 2, Type = SidewaysSlotType.Rom }, [Board, Fourteen]);
        Assert.Null(rom.Hide);
        Assert.False(rom.HasPadlock);
        Assert.False(SocketRow.For(new SocketStatus { SocketIndex = 1 }, []).HasActions);
    }

    [Fact]
    public void The_OS_ROM_is_a_row_with_no_slot()
    {
        var row = SocketRow.For(new GetOsRomResponse { Title = "Acorn MOS 3.20", RomName = "acorn-mos_3_20", ImageUri = "/roms/m.rom" });
        Assert.Equal((null, "Acorn MOS 3.20", "ROM", ""), (row.Priority, row.Name, row.Status, row.Details));
    }
}
