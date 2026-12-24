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

using Beebium.Client.Peripherals;

namespace Beebium.Tests.Peripherals;

public sealed class PeripheralTreeTests
{
    private static ExtensionInfo Info(string id, params (string Point, string Provider)[] at) =>
        new() { Id = id, Label = $"The {id}", Attachments = { at.Select(a => new Attachment { Point = a.Point, ProviderId = a.Provider }) } };

    private static AttachmentPointInfo Point(string id, string name) => new() { Id = id, DisplayName = name };

    [Fact]
    public void Each_is_under_the_provider_the_server_chose_and_the_points_are_in_its_order()
    {
        var groups = PeripheralTree.From(new()
        {
            AttachmentPoints = { Point("user-port", "User Port"), Point("bus", "1 MHz Bus"), Point("scsi", "SCSI Bus") },
            Extensions = { Info("host-a", ("bus", "")), Info("host-b", ("bus", "")), Info("disc", ("scsi", "host-b")), Info("mouse", ("user-port", ""), ("bus", "")), Info("odd", ("socket", "")) },
        });
        Assert.Equal(["User Port", "1 MHz Bus", "socket"], groups.Select(g => g.Name));
        Assert.Equal(["1 MHz Bus"], groups[0].Nodes[0].AlsoAt);
        Assert.Empty(groups[1].Nodes[0].Children);
        Assert.Equal("The disc", Assert.Single(groups[1].Nodes[1].Children).Name);
    }

    [Fact]
    public void Every_one_listed_is_shown_somewhere_and_once()
    {
        var listing = new ListExtensionsResponse
        {
            Extensions = { Info("alone"), Info("orphan", ("scsi", "gone")), Info("child", ("lun", "orphan")), Info("a", ("x", "b")), Info("b", ("x", "a")), Info("self", ("x", "self")) },
        };
        var group = Assert.Single(PeripheralTree.From(listing));
        Assert.Null(group.Point);
        static IEnumerable<string> All(PeripheralNode n) => n.Children.SelectMany(All).Prepend(n.Id);
        Assert.Equal(listing.Extensions.Select(e => e.Id).Order(), group.Nodes.SelectMany(All).Order());
        Assert.Equal(["child"], group.Nodes.Single(n => n.Id == "orphan").Children.Select(c => c.Id));
    }

    [Theory]
    [InlineData("Hard Disc (SCSI ID 0)", "SCSI Hard Disc", "Hard Disc (SCSI ID 0)")]
    [InlineData("", "SCSI Hard Disc", "SCSI Hard Disc")]
    [InlineData("", "", "id-1")]
    public void An_extension_goes_by_the_servers_name_for_it(string label, string displayName, string name) =>
        Assert.Equal(name, PeripheralTree.From(new() { Extensions = { new ExtensionInfo { Id = "id-1", Label = label, DisplayName = displayName } } })[0].Nodes[0].Name);

    [Fact]
    public void The_serial_ports_rates_are_given_while_they_are_its_own()
    {
        var status = new SerialStatus { HasSerialSocket = true, Rs423Selected = true, TxBaud = 9600, RxBaud = 1200 };
        Assert.Equal("RS423, sending at 9600 baud and receiving at 1200 baud", SerialLine.For(status));
        status.Rs423Selected = false;
        Assert.Equal("RS423", SerialLine.For(status));
        status.HasSerialSocket = false;
        Assert.Equal("", SerialLine.For(status));
    }
}
