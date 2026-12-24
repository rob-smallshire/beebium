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

using System.Text.Json.Nodes;
using Beebium.Client.Presets;

namespace Beebium.Tests.Presets;

/// <summary>The draft's sideways slots by socket: client specification 5.2, 5.8, 5.9 and 11.</summary>
public class SidewaysDraftTests
{
    private const string Banks = "/sideways_bank/slots";

    private static MachineDraft ModelB() => Schemas.Draft("""
        {"model": "model-b", "sideways_bank": {"slots": [
         {"slot": 14, "type": "rom", "image_uri": "acorn-dfs_2_26.rom"},
         {"slot": 15, "type": "rom", "image_uri": "bbc-basic_2.rom"}]}}
        """);

    private static string Master(string bank14, string bank15, string source15 = ", \"source\": \"mos\"") => $$$"""
        {"model": "master-128", "sideways_bank": {"slots": [
         {"slot": 14, "type": "rom", "image_uri": "{{{bank14}}}", "source": "mos"},
         {"slot": 15, "type": "rom", "image_uri": "{{{bank15}}}"{{{source15}}} }]}}
        """;

    private static DraftSocket At(SidewaysDraft sideways, int slot) => sideways.Sockets.Single(s => s.Slots.Contains(slot));

    [Fact]
    public void Sockets_come_highest_priority_first_and_are_read_at_any_of_their_slots()
    {
        var sideways = new SidewaysDraft(ModelB(), Schemas.ModelB);
        Assert.Equal([15, 14, 13, 12], sideways.Sockets.Select(s => s.Priority));
        Assert.Equal(new SocketContent("rom", "bbc-basic_2.rom"), sideways.Content(At(sideways, 3)));
        Assert.Equal(new SocketContent("rom", "acorn-dfs_2_26.rom"), sideways.Content(At(sideways, 14)));
        Assert.Equal(SocketContent.Empty, sideways.Content(At(sideways, 13)));
    }

    [Fact]
    public void A_socket_not_named_holds_what_it_can()
    {
        var sideways = new SidewaysDraft(Schemas.Draft("""{"model": "master-128"}"""), Schemas.Master128);
        Assert.Equal("ram", sideways.Content(At(sideways, 4)).Type);
        Assert.Equal("rom", sideways.Content(At(sideways, 9)).Type);
        Assert.Equal("empty", sideways.Content(At(sideways, 8)).Type);
        Assert.False(sideways.IsChanged(At(sideways, 4)));
    }

    [Fact]
    public void New_content_is_written_explicitly_emptiness_too()
    {
        var draft = ModelB();
        var sideways = new SidewaysDraft(draft, Schemas.ModelB);
        sideways.Set(At(sideways, 13), new SocketContent("ram", IsWriteProtected: true));
        Schemas.AssertJson("""{"slot": 13, "type": "ram", "image_uri": null, "write_protected": true}""", draft.Get(Banks)![2]);
        Assert.Equal(2, sideways.EntryIndex(At(sideways, 13)));
        Assert.Null(sideways.EntryIndex(At(sideways, 12)));
        sideways.Set(At(sideways, 15), SocketContent.Empty);
        Schemas.AssertJson("""{"slot": 15, "type": "empty"}""", draft.Get(Banks)![1]);
        Assert.True(sideways.IsChanged(At(sideways, 15)));
        sideways.Set(At(sideways, 15), sideways.Resolved(At(sideways, 15)));
        Assert.False(sideways.IsChanged(At(sideways, 15)));
    }

    [Fact]
    public void Two_sockets_exchange_contents_and_what_moves_is_the_users_own()
    {
        var draft = Schemas.Draft(Master("dfs.rom", "terminal.rom"));
        var sideways = new SidewaysDraft(draft, Schemas.Master128);
        sideways.Swap(At(sideways, 15), At(sideways, 14));
        Assert.Equal(new SocketContent("rom", "dfs.rom"), sideways.Content(At(sideways, 15)));
        Assert.Equal(new SocketContent("rom", "terminal.rom"), sideways.Content(At(sideways, 14)));
    }

    [Fact]
    public void Banks_from_the_MOS_follow_what_the_server_resolves_and_the_users_stay()
    {
        var draft = Schemas.Draft(Master("dfs_3_20.rom", "/roms/mine.rom", ""));
        var answer = JsonNode.Parse(Master("dfs_3_50.rom", "terminal_3_50.rom"))!.AsObject();
        Assert.True(SidewaysDraft.FollowMos(draft, answer));
        Assert.Equal(["dfs_3_50.rom", "/roms/mine.rom"], draft.Get(Banks)!.AsArray().Select(s => s!["image_uri"]!.GetValue<string>()));
        Assert.False(SidewaysDraft.FollowMos(draft, answer));
        Assert.False(SidewaysDraft.FollowMos(draft, JsonNode.Parse("""{"model": "master-128"}""")!.AsObject()));
    }

    [Fact]
    public void A_cartridge_brings_the_sockets_of_its_slot()
    {
        var sideways = new SidewaysDraft(Schemas.Draft("""
            {"model": "master-128", "extensions": [{"name": "acorn-rom-cartridge", "config": {"at": "cartridge-front"}}]}
            """), Schemas.Master128);
        var (rear, front) = (At(sideways, 0), At(sideways, 2));
        Assert.True(rear.IsUnfitted);
        Assert.Equal(("cartridge-rear", "Rear Cartridge Slot", ""), (rear.PointId, rear.PointName, rear.Provider));
        Assert.False(front.IsUnfitted);
        Assert.Equal("Acorn ROM Cartridge", front.Provider);
        Assert.True(front.Can("rom"));
        Assert.False(At(sideways, 4).IsUnfitted);
    }
}
