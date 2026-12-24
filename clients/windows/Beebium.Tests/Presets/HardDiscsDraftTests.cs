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

namespace Beebium.Tests.Presets;

/// <summary>The draft's hard discs as one list, their adapter unseen: client specification 5.2.</summary>
public class HardDiscsDraftTests
{
    private static (MachineDraft Draft, HardDiscsDraft Discs) Make(string extensions)
    {
        var draft = Schemas.WithExtensions(extensions);
        return (draft, HardDiscsDraft.For(draft, Schemas.ModelB)!);
    }

    [Fact]
    public void The_schema_says_what_a_disc_is_and_how_it_is_addressed()
    {
        var kind = Make("[]").Discs.Kind;
        Assert.Equal(("scsi-hard-disc", "acorn-scsi", "scsi", "image", "adapter-id"),
            (kind.Disc, kind.Adapter, kind.Point, kind.ImageKey, kind.AdapterKey));
        Assert.Equal(("scsi-id", 0L, 7L), (kind.Id.Key, kind.Id.Min, kind.Id.Max));
        Assert.Equal(("lun", "Logical unit"), (kind.Unit!.Key, kind.Unit.Label));
    }

    [Fact]
    public void The_first_disc_fits_the_adapter_and_the_last_takes_it_out()
    {
        var (draft, discs) = Make("""[{"name": "acorn-rtc"}]""");
        discs.Add();
        discs.Add();
        Schemas.AssertJson("""
            [{"name": "acorn-rtc"}, {"name": "acorn-scsi"}, {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 0}},
             {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 1}}]
            """, draft.Get("/extensions"));
        discs.SetImage(discs.All[0], "a.dat");
        Assert.Equal("a.dat", discs.All[0].Image);
        discs.Remove(discs.All[0]);
        discs.Remove(discs.All[0]);
        Schemas.AssertJson("""[{"name": "acorn-rtc"}]""", draft.Get("/extensions"));
    }

    [Fact]
    public void A_new_disc_takes_the_lowest_free_unit_of_ID_0_while_there_is_room()
    {
        var (_, discs) = Make("""
            [{"name": "acorn-scsi"}, {"name": "scsi-hard-disc"}, {"name": "scsi-hard-disc", "config": {"scsi-id": 0, "lun": 2}},
             {"name": "scsi-hard-disc", "config": {"scsi-id": 1, "lun": 1}}]
            """);
        discs.Add();
        Assert.Equal((0, 1), (discs.All[^1].Id, discs.All[^1].Unit));
        while (discs.CanAdd)
        {
            discs.Add();
        }
        Assert.Equal(7, discs.All.Count);
    }

    [Fact]
    public void A_duplicate_is_the_same_ID_and_unit_on_one_adapter()
    {
        var (_, discs) = Make("""
            [{"name": "acorn-scsi", "config": {"id": "a"}}, {"name": "acorn-scsi", "config": {"id": "b"}},
             {"name": "scsi-hard-disc", "config": {"adapter-id": "a"}}, {"name": "scsi-hard-disc"}, {"name": "scsi-hard-disc", "config": {"lun": 1}}]
            """);
        Assert.DoesNotContain(discs.All, discs.IsDuplicate);
        discs.SetUnit(discs.All[2], 0);
        Assert.Equal([false, true, true], discs.All.Select(discs.IsDuplicate));
        discs.SetId(discs.All[2], 3);
        Assert.DoesNotContain(discs.All, discs.IsDuplicate);
    }
}
