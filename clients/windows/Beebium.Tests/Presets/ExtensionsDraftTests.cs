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

/// <summary>The draft's extensions as the points they attach to: client specification 5.2 and 12.3.</summary>
public class ExtensionsDraftTests
{
    private static (MachineDraft Draft, ExtensionsDraft Extensions) ModelB(string extensions)
    {
        var draft = Schemas.WithExtensions(extensions);
        return (draft, new ExtensionsDraft(draft, Schemas.ModelB));
    }

    private static SchemaAttachmentPoint Point(ExtensionsDraft extensions, string id) => extensions.ModelPoints.Single(p => p.Id == id);

    [Fact]
    public void Instances_take_the_ids_the_server_assigns()
    {
        var (_, extensions) = ModelB("""[{"name": "acorn-scsi"}, {"name": "acorn-scsi", "config": {"id": "acorn-scsi-1"}}, {"name": "acorn-scsi"}]""");
        Assert.Equal(["acorn-scsi", "acorn-scsi-1", "acorn-scsi-2"], extensions.Instances.Select(i => i.Id));
    }

    [Fact]
    public void Adding_writes_the_name_and_an_id_only_for_a_second_of_the_kind()
    {
        var (draft, extensions) = ModelB("[]");
        var bus = Point(extensions, "1mhz-bus");
        extensions.Add("hybrid-music-5000", bus);
        extensions.Add("hybrid-music-5000", bus);
        Schemas.AssertJson("""[{"name": "hybrid-music-5000"}, {"name": "hybrid-music-5000", "config": {"id": "hybrid-music-5000-1"}}]""",
            draft.Get("/extensions"));
        Assert.Equal(2, extensions.Attached(bus).Count);
    }

    [Fact]
    public void A_full_point_takes_no_more_but_what_is_there_can_be_changed_or_removed()
    {
        var (draft, extensions) = ModelB("""[{"name": "acorn-rtc", "config": {"time": "x"}}, {"name": "file-printer"}]""");
        var printer = Point(extensions, "printer-port");
        Assert.Empty(extensions.Addable(printer));
        var fitted = Assert.Single(extensions.Attached(printer));
        Assert.DoesNotContain("file-printer", extensions.Alternatives(printer, fitted).Select(e => e.Name));
        extensions.Change(fitted, "tcp-printer");
        extensions.Remove(extensions.Attached(Point(extensions, "user-port"))[0]);
        Schemas.AssertJson("""[{"name": "tcp-printer"}]""", draft.Get("/extensions"));
        var names = extensions.Addable(Point(extensions, "serial-port")).Select(e => e.DisplayName).ToList();
        Assert.Equal(names.Order(StringComparer.OrdinalIgnoreCase), names);
    }

    [Fact]
    public void Discs_sit_beneath_the_adapter_they_name_or_the_last_and_never_another()
    {
        var (draft, extensions) = ModelB("""
            [{"name": "acorn-scsi", "config": {"id": "a"}}, {"name": "acorn-scsi", "config": {"id": "b"}},
             {"name": "scsi-hard-disc", "config": {"adapter-id": "a"}}, {"name": "scsi-hard-disc"},
             {"name": "scsi-hard-disc", "config": {"adapter-id": "gone"}}, {"name": "no-such-extension"}]
            """);
        var adapters = extensions.Attached(Point(extensions, "1mhz-bus"));
        var scsi = Assert.Single(extensions.ProvidedPoints(adapters[0]));
        Assert.Equal([2], extensions.Attached(scsi, adapters[0]).Select(i => i.Index));
        Assert.Equal([3], extensions.Attached(scsi, adapters[1]).Select(i => i.Index));
        Assert.Equal([4, 5], extensions.Unattached.Select(i => i.Index));
        Assert.Equal("no-such-extension", extensions.DisplayName("no-such-extension"));
        extensions.Add("scsi-hard-disc", scsi, adapters[0]);
        Assert.Equal("a", draft.Text("/extensions/6/config/adapter-id"));
    }

    [Fact]
    public void Of_alternative_points_only_one_after_the_first_is_named()
    {
        var draft = Schemas.WithExtensions("[]", "master-128");
        var extensions = new ExtensionsDraft(draft, Schemas.Master128);
        extensions.Add("acorn-rom-cartridge", Point(extensions, "cartridge-rear"));
        extensions.Add("acorn-rom-cartridge", Point(extensions, "cartridge-front"));
        Schemas.AssertJson("""[{"name": "acorn-rom-cartridge"}, {"name": "acorn-rom-cartridge", "config": {"id": "acorn-rom-cartridge-1", "at": "cartridge-front"}}]""",
            draft.Get("/extensions"));
        Assert.Equal([0], extensions.Attached(Point(extensions, "cartridge-rear")).Select(i => i.Index));
        Assert.Equal([1], extensions.Attached(Point(extensions, "cartridge-front")).Select(i => i.Index));
    }
}
